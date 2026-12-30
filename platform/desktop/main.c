/* The desktop development player: a raylib window around player/. */
#include <stdio.h>
#include <string.h>

#include "raylib.h"

#include "../../player/player.h"
#include "../platform.h"
#include "file_watch.h"

#define WATCH_SECONDS 0.1
#define MUSIC_BUFFER_FRAMES 4096   /* raylib queues two of these per track */

static RenderTexture2D screen;   /* the game's picture at its own resolution */

/* ---- platform.h ---- */

static size_t texture_bytes;
static Texture2D textures[CW_SPRITE_CAPACITY];

void platform_unload_sprites(void)
{
    texture_bytes = 0;
    for (int i = 0; i < CW_SPRITE_CAPACITY; i++) {
        if (textures[i].id) UnloadTexture(textures[i]);
        textures[i] = (Texture2D){0};
    }
}

bool platform_prepare_sprites(const CwCore *core, const char *dir, CwError *error)
{
    int limit = core->profile->max_texture_size;
    for (int i = 0; i < core->draw_count; i++) {
        const CwDrawCommand *d = &core->draws[i];
        if (d->kind != CW_DRAW_SPRITE || textures[d->sprite_id].id) continue;
        int id = d->sprite_id;
        char path[CW_PATH_MAX * 2];
        snprintf(path, sizeof path, "%s/%s", dir, core->sprites[id]);
        Image image = LoadImage(path);
        if (image.data) {
            if (image.width <= limit && image.height <= limit) {
                /* Charge every PNG as RGBA8, independent of desktop storage. */
                size_t bytes = (size_t)image.width * image.height * 4;
                size_t budget = core->profile->max_texture_bytes;
                if (bytes > budget - texture_bytes) {
                    UnloadImage(image);
                    snprintf(error->message, sizeof error->message,
                             "Cannot load %.350s. Total texture memory exceeds %zu bytes.",
                             core->sprites[id], budget);
                    return false;
                }
                textures[id] = LoadTextureFromImage(image);
                if (textures[id].id) texture_bytes += bytes;
            }
            UnloadImage(image);
        }
        if (!textures[id].id) {
            snprintf(error->message, sizeof error->message,
                     "Cannot load %.380s. Use a PNG up to %dx%d pixels.",
                     core->sprites[id], limit, limit);
            return false;
        }
    }
    return true;
}

/* Each voice plays one sound. It holds a raylib "alias", which shares the loaded
 * samples but has its own position, so a sound can overlap itself. */
typedef struct Voice {
    Sound alias;
    int sound_id;
    unsigned started;           /* a lower number began playing earlier */
} Voice;

static Sound sounds[CW_SOUND_CAPACITY];
static size_t sound_bytes;      /* decoded size of all loaded sounds */
static Voice voices[CW_VOICE_CAPACITY];
static unsigned sounds_started;
static Music music;             /* only the current track is kept open */
static int music_id;
static bool music_playing, music_loops;
static float music_position;    /* seconds, as of the last update */
static double music_started;    /* GetTime() when the track was first queued */

static void unload_music(void)
{
    if (IsMusicValid(music)) UnloadMusicStream(music);
    music = (Music){0};
    music_playing = false;
}

void platform_audio_reset(void)
{
    unload_music();
    for (int i = 0; i < CW_VOICE_CAPACITY; i++)       /* before what they share */
        if (IsSoundValid(voices[i].alias)) UnloadSoundAlias(voices[i].alias);
    for (int i = 0; i < CW_SOUND_CAPACITY; i++)
        if (IsSoundValid(sounds[i])) UnloadSound(sounds[i]);
    memset(voices, 0, sizeof voices);
    memset(sounds, 0, sizeof sounds);
    sound_bytes = 0;
    sounds_started = 0;
}

void platform_audio_pause(void)
{
    for (int i = 0; i < CW_VOICE_CAPACITY; i++)
        if (IsSoundValid(voices[i].alias)) PauseSound(voices[i].alias);
    if (music_playing) PauseMusicStream(music);
}

/* A free voice, or the one that has been playing longest if all are busy. */
static Voice *choose_voice(int count)
{
    Voice *oldest = &voices[0];
    for (int i = 0; i < count; i++) {
        Voice *voice = &voices[i];
        if (!IsSoundValid(voice->alias) || !IsSoundPlaying(voice->alias)) return voice;
        if (voice->started < oldest->started) oldest = voice;
    }
    return oldest;
}

static bool play_sound(const CwCore *core, int id, const char *dir, CwError *error)
{
    if (!IsSoundValid(sounds[id])) {
        char path[CW_PATH_MAX * 2];
        snprintf(path, sizeof path, "%s/%s", dir, core->sounds[id]);
        Wave wave = LoadWave(path);
        /* Charge 16-bit samples, as the console stores them. Dividing avoids
         * overflow. A file that failed to load has no channels. */
        size_t frame_bytes = (size_t)wave.channels * 2;
        size_t budget = core->profile->max_sound_bytes;
        if (frame_bytes > 0 && wave.frameCount > (budget - sound_bytes) / frame_bytes) {
            UnloadWave(wave);
            snprintf(error->message, sizeof error->message,
                     "Cannot load %.350s. Total sound memory exceeds %zu bytes.",
                     core->sounds[id], budget);
            return false;
        }
        if (IsWaveValid(wave)) sounds[id] = LoadSoundFromWave(wave);
        UnloadWave(wave);
        if (!IsSoundValid(sounds[id])) {
            snprintf(error->message, sizeof error->message,
                     "Cannot play %.380s. Check that the file exists and is a WAV sound.",
                     core->sounds[id]);
            return false;
        }
        sound_bytes += wave.frameCount * frame_bytes;
    }

    int voice_count = core->profile->max_voices;
    if (voice_count > CW_VOICE_CAPACITY) voice_count = CW_VOICE_CAPACITY;
    Voice *voice = choose_voice(voice_count);
    if (!IsSoundValid(voice->alias) || voice->sound_id != id) {
        if (IsSoundValid(voice->alias)) UnloadSoundAlias(voice->alias);
        voice->alias = LoadSoundAlias(sounds[id]);
        voice->sound_id = id;
        if (!IsSoundValid(voice->alias)) {
            snprintf(error->message, sizeof error->message,
                     "Cannot play %.380s. There was not enough memory for another "
                     "copy of the sound.", core->sounds[id]);
            return false;
        }
    }
    voice->started = sounds_started++;
    PlaySound(voice->alias);
    return true;
}

/* Always starts from the beginning, even if this track is already playing. */
static bool play_music(const CwCore *core, int id, bool loop, const char *dir,
                       CwError *error)
{
    if (IsMusicValid(music) && music_id == id) {
        StopMusicStream(music);
    } else {
        unload_music();
        char path[CW_PATH_MAX * 2];
        snprintf(path, sizeof path, "%s/%s", dir, core->music[id]);
        music = LoadMusicStream(path);
        music_id = id;
        /* raylib opens 8-bit WAV music but cannot stream it. */
        if (!IsMusicValid(music) || music.stream.sampleSize == 8) {
            unload_music();
            snprintf(error->message, sizeof error->message,
                     "Cannot play %.350s. Check that the file exists and is OGG "
                     "or 16-bit WAV music.", core->music[id]);
            return false;
        }
    }
    music_loops = loop;
    music_position = 0;
    music_playing = true;
    PlayMusicStream(music);
    UpdateMusicStream(music);   /* queue the start now, so the clock below is right */
    music_started = GetTime();
    return true;
}

/* raylib's own music.looping = false stops as soon as the last piece is loaded,
 * before it is heard, which silences short jingles. So every track loops as far
 * as raylib knows, and play-once tracks are stopped here, on the first update
 * after their end. The start can be heard again until then, but the end is never
 * cut off, however slow a frame is. */
static void update_music(void)
{
    if (!music_playing) return;
    UpdateMusicStream(music);
    if (music_loops) return;

    /* The position returns to the start when the track ends. */
    float position = GetMusicTimePlayed(music);
    bool ended = position < music_position;
    music_position = position;

    /* A jingle can play right through between two updates, so its position may
     * not show that. But it was queued whole, so nothing could interrupt it, and
     * the clock can tell. The extra time is for the audio device to start. */
    if (music.frameCount <= 2 * MUSIC_BUFFER_FRAMES
        && GetTime() - music_started >= GetMusicTimeLength(music) + 0.05)
        ended = true;

    if (ended) {
        StopMusicStream(music);
        music_playing = false;
    }
}

bool platform_audio_update(const CwCore *core, const char *dir, CwError *error)
{
    if (!IsAudioDeviceReady()) return true;    /* no speakers: play silently */
    for (int i = 0; i < core->audio_count; i++) {
        const CwAudioCommand *command = &core->audio[i];
        if (command->kind == CW_AUDIO_PLAY_SOUND) {
            if (!play_sound(core, command->asset_id, dir, error)) return false;
        } else if (command->kind == CW_AUDIO_PLAY_MUSIC) {
            if (!play_music(core, command->asset_id, command->loop, dir, error)) return false;
        } else {
            unload_music();
        }
    }
    update_music();
    return true;
}

void platform_poll_input(bool held[CW_BUTTON_COUNT])
{
    held[CW_LEFT] = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A);
    held[CW_RIGHT] = IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D);
    held[CW_UP] = IsKeyDown(KEY_UP) || IsKeyDown(KEY_W);
    held[CW_DOWN] = IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S);
    held[CW_A] = IsKeyDown(KEY_Z);
    held[CW_B] = IsKeyDown(KEY_X);
    held[CW_START] = IsKeyDown(KEY_ENTER);
}

/* Draw text wrapped to `width`, and return the y position below it. Nothing is
 * drawn past `bottom`: text that does not fit ends in "...". */
static int draw_wrapped(const char *text, int x, int y, int width, int bottom,
                        int size, Color color)
{
    int line_height = size + size / 4;
    while (*text && y + size <= bottom) {
        char line[256 + 3];          /* room to add "..." */
        int length = 0, last_space = 0;
        while (text[length] && text[length] != '\n' && length < 255) {
            line[length] = text[length];
            line[length + 1] = '\0';
            if (length > 0 && MeasureText(line, size) > width) break;
            if (text[length] == ' ') last_space = length;
            length++;
        }
        /* Stopped partway through a word? Go back to the space before it. */
        bool line_ended = text[length] == '\0' || text[length] == '\n' || text[length] == ' ';
        if (!line_ended && last_space > 0) length = last_space;

        text += length;
        if (*text == ' ' || *text == '\n') text++;

        line[length] = '\0';
        if (*text && y + line_height + size > bottom) {   /* no room for the rest */
            strcpy(line + length, "...");
            while (length > 0 && MeasureText(line, size) > width)
                strcpy(line + --length, "...");
        }
        DrawText(line, x, y, size, color);
        y += line_height;
    }
    return y;
}

/* Drawn at window resolution rather than the game's, so it stays readable. */
static void draw_error(const CwError *error)
{
    int width = GetScreenWidth(), height = GetScreenHeight();
    int size = height >= 600 ? 30 : 20, margin = size, text_width = width - margin * 2;

    DrawRectangle(0, 0, width, height, (Color){30, 8, 16, 230});
    DrawRectangle(0, 0, width, size / 4, (Color){230, 60, 70, 255});

    /* The footer has a fixed place, and everything else must end above it. */
    const char *footer = "Save a file or press R / F5 to reload";
    int footer_size = MeasureText(footer, 20) <= text_width ? 20 : 10;
    int footer_y = height - margin - footer_size;
    int bottom = footer_y - size / 2;
    DrawText(footer, margin, footer_y, footer_size, GRAY);

    int y = draw_wrapped("Script error - game paused", margin, margin, text_width,
                         bottom, size, (Color){255, 110, 110, 255});
    y += size / 2;
    if (error->file[0]) {
        const char *where = error->line > 0
            ? TextFormat("%s, line %d", error->file, error->line) : error->file;
        /* Leave room for at least one line of the message. */
        y = draw_wrapped(where, margin, y, text_width, bottom - size - size / 2, size,
                         (Color){255, 210, 90, 255});
        y += size / 2;
    }
    draw_wrapped(error->message, margin, y, text_width, bottom, size, RAYWHITE);
}

void platform_present(const CwCore *core, const CwError *error)
{
    if (screen.texture.width != core->width || screen.texture.height != core->height) {
        if (screen.id) UnloadRenderTexture(screen);
        screen = LoadRenderTexture(core->width, core->height);
        SetTextureFilter(screen.texture, TEXTURE_FILTER_POINT);
        SetWindowMinSize(core->width, core->height);
    }

    BeginTextureMode(screen);
    ClearBackground(BLACK);
    for (int i = 0; i < core->draw_count; i++) {
        const CwDrawCommand *d = &core->draws[i];
        Color color = {d->color.r, d->color.g, d->color.b, 255};
        /* Clear with a rectangle, because raylib queues rectangles but runs
         * ClearBackground() at once, which would put it under earlier ones. */
        if (d->kind == CW_DRAW_CLEAR)
            DrawRectangle(0, 0, core->width, core->height, color);
        else if (d->kind == CW_DRAW_SPRITE) {
            Texture2D texture = textures[d->sprite_id];
            if (texture.id) DrawTexture(texture, d->x, d->y, WHITE);
        } else if (d->w > 0 && d->h > 0)
            DrawRectangle(d->x, d->y, d->w, d->h, color);
    }
    EndTextureMode();

    /* The largest whole-number scale that fits, centered. */
    int scale_x = GetScreenWidth() / core->width;
    int scale_y = GetScreenHeight() / core->height;
    int scale = scale_x < scale_y ? scale_x : scale_y;
    if (scale < 1) scale = 1;
    int width = core->width * scale, height = core->height * scale;

    /* Render textures are stored upside down, hence the negative height. */
    Rectangle source = {0, 0, (float)core->width, (float)-core->height};
    Rectangle target = {(float)((GetScreenWidth() - width) / 2),
                        (float)((GetScreenHeight() - height) / 2),
                        (float)width, (float)height};
    BeginDrawing();
    ClearBackground(BLACK);
    DrawTexturePro(screen.texture, source, target, (Vector2){0, 0}, 0, WHITE);
    if (error) draw_error(error);
    EndDrawing();
}

/* ---- Hot reload ---- */

/* True once per batch of saves. Waits until two checks in a row agree, so a
 * file is not loaded while the editor is still writing it. */
static bool files_changed(const char *dir, uint64_t *loaded, uint64_t *previous)
{
    static double next_check;
    if (GetTime() < next_check) return false;
    next_check = GetTime() + WATCH_SECONDS;

    uint64_t now = file_watch_signature(dir);
    bool settled = now == *previous;
    *previous = now;
    if (!settled || now == *loaded) return false;
    *loaded = now;
    return true;
}

static void update_title(const Player *player)
{
    SetWindowTitle(TextFormat("%s - Cartwheel", player->title));
}

int main(int argc, char **argv)
{
    if (argc > 2 || (argc == 2 && argv[1][0] == '-')) {
        fprintf(stderr, "usage: cartwheel [path/to/game]\n");
        return 2;
    }
    const char *game_dir = argc == 2 ? argv[1] : "games/starter";
    if (strlen(game_dir) >= CW_PATH_MAX) {
        fprintf(stderr, "cartwheel: the game path is too long\n");
        return 2;
    }

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(960, 720, "Cartwheel");
    if (!IsWindowReady()) {
        fprintf(stderr, "cartwheel: could not open a window\n");
        return 1;
    }
    InitAudioDevice();           /* without one, the game runs silently */
    SetAudioStreamBufferSizeDefault(MUSIC_BUFFER_FRAMES);   /* so a slow frame does not cut music */
    SetTargetFPS(240);           /* only matters if vsync is unavailable */

    static Player player;        /* static because it is large for the stack */
    /* Look at the files before loading them, so a save in between is noticed. */
    uint64_t loaded = file_watch_signature(game_dir), previous = loaded;
    player_init(&player, game_dir);
    update_title(&player);

    while (!WindowShouldClose()) {
        if (files_changed(game_dir, &loaded, &previous)
            || IsKeyPressed(KEY_F5) || IsKeyPressed(KEY_R)) {
            player_reload(&player);
            update_title(&player);
        }
        player_frame(&player, GetFrameTime());
    }

    player_shutdown(&player);
    if (IsAudioDeviceReady()) CloseAudioDevice();
    UnloadRenderTexture(screen);
    CloseWindow();
    return 0;
}
