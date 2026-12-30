/* Wii audio through AESND, libogc's mixer. It runs on the audio chip (DSP), and
 * every 2 ms an interrupt calls the voice callbacks below.
 *
 * AESND works on a private copy of a playing voice and writes it back later, so
 * changes made from the main program can be lost. Hence two rules here:
 *   - a playing voice is stopped or refilled only by its callback, using the
 *     callback's own `pb` argument
 *   - AESND_PlayVoice is called only on a voice that has fully stopped */
#include <aesndlib.h>
#include <gccore.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "dr_wav.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include "../platform.h"
#include "wii.h"

#define MAX_SAMPLE_RATE 144000      /* AESND's limit */

/* AESND copies this much ahead of what is heard, and calls a voice finished once
 * the copy is made. Ending in this much silence lets the real ending play. */
#define SILENCE_BYTES (2 * DSP_STREAMBUFFER_SIZE)

/* AESND copies blocks of 1152 bytes, padding a short block with silence. Music
 * buffers must be whole blocks, or there would be a gap after each one: 4608
 * frames is 8 blocks in mono and 16 in stereo (4096 would not divide evenly). */
#define MUSIC_BUFFERS 4
#define MUSIC_FRAMES 4608
#define MUSIC_FILLS_PER_UPDATE 2    /* spreads out the decoding work */
_Static_assert(MUSIC_FRAMES * sizeof(s16) % DSP_STREAMBUFFER_SIZE == 0,
               "music buffers must be whole AESND blocks");

typedef struct Voice {
    AESNDPB *pb;
    volatile bool idle;             /* fully stopped, so free to play again */
    volatile bool stop;             /* asks the callback to stop it */
    unsigned started;               /* a lower number began playing earlier */
} Voice;

typedef struct Sound {
    s16 *samples;                   /* NULL until first played */
    u32 bytes;                      /* including the silence at the end */
    u32 rate, format;
} Sound;

/* One AESND voice is for music. The rest play sounds: more than are ever heard
 * at once, so a sound that replaces another need not wait for it to stop. */
static Voice voices[MAX_VOICES - 1], music_voice;
static unsigned sounds_started;
static Sound sounds[CW_SOUND_CAPACITY];
static size_t sound_bytes;          /* decoded size of all sounds, without padding */

static u8 silence[SILENCE_BYTES] ATTRIBUTE_ALIGN(32);

/* The open track. Only the main program touches these. */
static int music_id = -1;           /* -1 means none */
static bool music_is_wav, music_loops;
static drwav music_wav;
static stb_vorbis *music_ogg;
static u32 music_channels, music_rate;

/* Decoded music on its way to AESND. The main program fills buffers and the
 * callback plays them. Each counter only goes up and has a single writer. */
static s16 ring[MUSIC_BUFFERS][MUSIC_FRAMES * 2] ATTRIBUTE_ALIGN(32);
static volatile u32 ring_bytes;     /* per buffer */
static volatile u32 ring_filled;    /* by the main program */
static volatile u32 ring_played;    /* by the callback */
static volatile bool ring_ending;   /* no more buffers will be filled */
static volatile bool ring_silent;   /* the callback is playing silence instead */

/* ---- Interrupt callbacks: no files, decoding or memory allocation here ---- */

static void sound_callback(AESNDPB *pb, u32 state, void *arg)
{
    Voice *voice = arg;
    if (state == VOICE_STATE_STOPPED) voice->idle = true;
    else if (voice->stop) AESND_SetVoiceStop(pb, true);
}

static void music_callback(AESNDPB *pb, u32 state, void *arg)
{
    sound_callback(pb, state, arg);
    /* STREAM means the current buffer has been copied and another is needed. */
    if (state != VOICE_STATE_STREAM || music_voice.stop) return;

    bool was_silent = ring_silent;
    if (!was_silent) ring_played++;
    ring_silent = ring_played == ring_filled;
    if (!ring_silent)
        AESND_SetVoiceBuffer(pb, ring[ring_played % MUSIC_BUFFERS], ring_bytes);
    else if (ring_ending && was_silent)
        AESND_SetVoiceStop(pb, true);       /* the silence pushed the ending out */
    else
        AESND_SetVoiceBuffer(pb, silence, sizeof silence);
}

/* ---- Stopping ---- */

/* Wait for a voice that was asked to stop, normally 2 to 4 ms. AESND must not be
 * paused. Once idle, AESND no longer reads the voice's samples. False means it
 * has not stopped after 100 ms, so its samples must be left alone. */
static bool wait_until_idle(const Voice *voice)
{
    for (int tries = 0; !voice->idle && tries < 200; tries++) usleep(500);
    return voice->idle;
}

/* ---- Decoding ---- */

static bool fail(CwError *error, const char *name, const char *reason)
{
    snprintf(error->message, sizeof error->message, "Cannot play %.350s. %s", name, reason);
    return false;
}

/* Why AESND cannot play this, or NULL if it can. */
static const char *format_problem(u32 channels, u32 rate)
{
    if (channels < 1 || channels > 2) return "Use mono or stereo audio.";
    if (rate < 1 || rate > MAX_SAMPLE_RATE) return "Use a sample rate up to 144000 Hz.";
    return NULL;
}

/* Returns the number of frames read, which is lower at the end of the file. */
static u32 read_wav(drwav *wav, u32 frames, s16 *out)
{
    if (wav->translatedFormatTag != DR_WAVE_FORMAT_PCM || wav->bitsPerSample != 24)
        return drwav_read_pcm_frames_s16(wav, frames, out);

    /* dr_wav's own 24-bit conversion gives noise on big-endian CPUs like the
     * Wii's. Its plain read is right, so keep the top two bytes of each sample. */
    u8 raw[3 * 1024];
    u32 done = 0, most = sizeof raw / (3 * wav->channels);
    while (done < frames) {
        u32 wanted = frames - done < most ? frames - done : most;
        u32 got = drwav_read_pcm_frames(wav, wanted, raw);
        for (u32 i = 0; i < got * wav->channels; i++)
            *out++ = (s16)(raw[i * 3] << 8 | raw[i * 3 + 1]);
        done += got;
        if (got < wanted) break;
    }
    return done;
}

/* ---- Sounds ---- */

static bool load_sound(const CwCore *core, int id, const char *dir, CwError *error)
{
    const char *name = core->sounds[id];
    char path[CW_PATH_MAX * 2];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    drwav wav;
    if (!drwav_init_file(&wav, path, NULL))
        return fail(error, name, "Check that the file exists and is a WAV sound.");

    size_t budget = core->profile->max_sound_bytes;
    u32 frame_bytes = wav.channels * sizeof(s16);
    const char *problem = format_problem(wav.channels, wav.sampleRate);
    s16 *samples = NULL;
    if (problem) {
        fail(error, name, problem);
    } else if (wav.totalPCMFrameCount == 0) {
        fail(error, name, "The sound is empty.");
    } else if (wav.totalPCMFrameCount > (budget - sound_bytes) / frame_bytes) {
        snprintf(error->message, sizeof error->message,
                 "Cannot load %.350s. Total sound memory exceeds %zu bytes.", name, budget);
    } else {
        u32 frames = wav.totalPCMFrameCount, bytes = frames * frame_bytes;
        u32 padded = (bytes + SILENCE_BYTES + 31) & ~31u;
        samples = memalign(32, padded);
        if (samples) {
            u32 got = read_wav(&wav, frames, samples) * frame_bytes;
            memset((u8 *)samples + got, 0, padded - got);
            DCFlushRange(samples, padded);
            sounds[id] = (Sound){samples, padded, wav.sampleRate,
                                 wav.channels == 2 ? VOICE_STEREO16 : VOICE_MONO16};
            sound_bytes += bytes;
        } else {
            fail(error, name, "There was not enough memory.");
        }
    }
    drwav_uninit(&wav);
    return samples != NULL;
}

static Voice *find_idle_voice(void)
{
    for (size_t i = 0; i < sizeof voices / sizeof voices[0]; i++)
        if (voices[i].pb && voices[i].idle) return &voices[i];
    return NULL;
}

static bool play_sound(const CwCore *core, int id, const char *dir, CwError *error)
{
    if (!sounds[id].samples && !load_sound(core, id, dir, error)) return false;

    /* At the limit, stop the sound that has been playing longest. */
    int playing = 0;
    Voice *oldest = NULL;
    for (size_t i = 0; i < sizeof voices / sizeof voices[0]; i++) {
        Voice *voice = &voices[i];
        if (voice->idle || voice->stop) continue;
        playing++;
        if (!oldest || voice->started < oldest->started) oldest = voice;
    }
    if (oldest && playing >= core->profile->max_voices) oldest->stop = true;

    /* Only a burst of new sounds can use up the spare voices. Stopped ones come
     * back within a few milliseconds. */
    Voice *voice = find_idle_voice();
    for (int tries = 0; !voice && tries < 20; tries++) {
        usleep(500);
        voice = find_idle_voice();
    }
    if (!voice) return true;

    const Sound *sound = &sounds[id];
    voice->started = sounds_started++;
    voice->stop = false;
    voice->idle = false;
    AESND_PlayVoice(voice->pb, sound->format, sound->samples, sound->bytes,
                    sound->rate, 0, false);
    return true;
}

/* ---- Music ---- */

static void close_music(void)
{
    if (music_id < 0) return;
    if (music_is_wav) drwav_uninit(&music_wav);
    else stb_vorbis_close(music_ogg);
    music_id = -1;
}

static bool open_music(const CwCore *core, int id, const char *dir, CwError *error)
{
    const char *name = core->music[id], *extension = strrchr(name, '.');
    const char *problem = "Check that the file exists and is OGG or 16-bit WAV music.";
    char path[CW_PATH_MAX * 2];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (extension && !strcasecmp(extension, ".wav")) {
        if (!drwav_init_file(&music_wav, path, NULL)) return fail(error, name, problem);
        music_is_wav = true;
        music_channels = music_wav.channels;
        music_rate = music_wav.sampleRate;
    } else if (extension && !strcasecmp(extension, ".ogg")) {
        music_ogg = stb_vorbis_open_filename(path, NULL, NULL);
        if (!music_ogg) return fail(error, name, problem);
        music_is_wav = false;
        stb_vorbis_info info = stb_vorbis_get_info(music_ogg);
        music_channels = info.channels;
        music_rate = info.sample_rate;
    } else {
        return fail(error, name, problem);
    }
    music_id = id;

    /* The desktop player cannot stream 8-bit WAV music, so refuse it here too. */
    if (!music_is_wav || music_wav.bitsPerSample != 8)
        problem = format_problem(music_channels, music_rate);
    if (!problem) return true;
    close_music();
    return fail(error, name, problem);
}

static void rewind_music(void)
{
    if (music_is_wav) drwav_seek_to_pcm_frame(&music_wav, 0);
    else stb_vorbis_seek_start(music_ogg);
}

/* Decode the next piece of the track into the ring, if there is room. */
static void fill_music(void)
{
    if (ring_ending || ring_filled - ring_played >= MUSIC_BUFFERS) return;
    s16 *out = ring[ring_filled % MUSIC_BUFFERS];
    u32 frames = 0;
    bool rewound = false;
    while (frames < MUSIC_FRAMES) {
        s16 *next = out + frames * music_channels;
        u32 wanted = MUSIC_FRAMES - frames;
        u32 got = music_is_wav ? read_wav(&music_wav, wanted, next)
            : (u32)stb_vorbis_get_samples_short_interleaved(
                  music_ogg, music_channels, next, wanted * music_channels);
        frames += got;
        if (got > 0) {
            rewound = false;
        } else {
            if (!music_loops || rewound) break;     /* the end, or an empty track */
            rewind_music();
            rewound = true;
        }
    }
    if (frames > 0) {
        memset(out + frames * music_channels, 0,
               (MUSIC_FRAMES - frames) * music_channels * sizeof(s16));
        DCFlushRange(out, ring_bytes);
        ring_filled++;
    }
    if (frames < MUSIC_FRAMES) ring_ending = true;  /* after ring_filled */
}

/* Always starts from the beginning, even if this track is already playing. */
static bool play_music(const CwCore *core, int id, bool loop, const char *dir,
                       CwError *error)
{
    if (!music_voice.pb) return true;
    music_voice.stop = true;
    if (!wait_until_idle(&music_voice))     /* it may still be using the ring */
        return fail(error, core->music[id], "The previous music did not stop.");

    if (music_id == id) {
        rewind_music();
    } else {
        close_music();
        if (!open_music(core, id, dir, error)) return false;
    }
    music_loops = loop;
    ring_bytes = MUSIC_FRAMES * music_channels * sizeof(s16);
    ring_filled = ring_played = 0;
    ring_ending = ring_silent = false;
    fill_music();
    if (ring_filled == 0) {
        close_music();
        return fail(error, core->music[id], "The music is empty.");
    }

    music_voice.stop = false;
    music_voice.idle = false;
    AESND_PlayVoice(music_voice.pb, music_channels == 2 ? VOICE_STEREO16 : VOICE_MONO16,
                    ring[0], ring_bytes, music_rate, 0, true);
    return true;
}

static void stop_music(void)
{
    music_voice.stop = true;
    close_music();
}

/* ---- platform.h ---- */

bool platform_audio_update(const CwCore *core, const char *dir, CwError *error)
{
    for (int i = 0; i < core->audio_count; i++) {
        const CwAudioCommand *command = &core->audio[i];
        if (command->kind == CW_AUDIO_PLAY_SOUND) {
            if (!play_sound(core, command->asset_id, dir, error)) return false;
        } else if (command->kind == CW_AUDIO_PLAY_MUSIC) {
            if (!play_music(core, command->asset_id, command->loop, dir, error)) return false;
        } else {
            stop_music();
        }
    }
    if (music_id >= 0 && music_voice.idle) close_music();   /* played to its end */
    if (music_id >= 0)
        for (int i = 0; i < MUSIC_FILLS_PER_UPDATE; i++) fill_music();
    return true;
}

void platform_audio_pause(void)
{
    AESND_Pause(true);
}

void platform_audio_reset(void)
{
    /* Voices stop only while AESND runs, and an error may have paused it. Ask
     * them all to stop first, so that none carries on playing when it resumes. */
    const size_t count = sizeof voices / sizeof voices[0];
    for (size_t i = 0; i < count; i++) voices[i].stop = true;
    music_voice.stop = true;
    AESND_Pause(false);
    bool all_idle = wait_until_idle(&music_voice);
    for (size_t i = 0; all_idle && i < count; i++) all_idle = wait_until_idle(&voices[i]);

    close_music();
    for (int i = 0; i < CW_SOUND_CAPACITY; i++) {
        /* If AESND is stuck, losing this memory is safer than freeing it in use. */
        if (all_idle) free(sounds[i].samples);
        sounds[i] = (Sound){0};
    }
    sound_bytes = 0;
    sounds_started = 0;
}

/* ---- Startup and exit ---- */

static void create_voice(Voice *voice, AESNDVoiceCallbackArg callback)
{
    voice->pb = AESND_AllocateVoiceWithArg(callback, voice);
    voice->idle = true;
}

void audio_init(void)
{
    AESND_Init();
    DCFlushRange(silence, sizeof silence);
    create_voice(&music_voice, music_callback);
    if (music_voice.pb) AESND_SetVoiceStream(music_voice.pb, true);
    for (size_t i = 0; i < sizeof voices / sizeof voices[0]; i++)
        create_voice(&voices[i], sound_callback);
}

void audio_shutdown(void)
{
    AESND_Reset();
}
