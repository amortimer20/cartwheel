/* Cartwheel's public C API.
 *
 * The core is plain C11 and knows nothing about windows, consoles or scripting
 * languages. It never calls scripts: script adapters call it, and platforms
 * read its draw list and audio queue. */
#ifndef CARTWHEEL_H
#define CARTWHEEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CW_OBJECT_CAPACITY 512
#define CW_SPRITE_CAPACITY 128
#define CW_SOUND_CAPACITY 64
#define CW_MUSIC_CAPACITY 16
#define CW_VOICE_CAPACITY 16
#define CW_AUDIO_CAPACITY 256
#define CW_PATH_MAX 512
#define CW_DRAW_CAPACITY 2048

/* ---- Errors ---- */

/* An error to show the developer. `file` is empty and `line` is 0 if unknown. */
typedef struct CwError {
    char file[128];
    int line;
    char message[512];
} CwError;

/* ---- Target profiles: the console limits a game is held to ---- */

typedef struct CwProfile {
    const char *name;
    int default_width, default_height;
    int max_width, max_height;
    size_t script_memory;       /* bytes available to the scripting language */
    int script_instructions;    /* per script call, before it counts as stuck */
    int max_draw_commands;      /* per frame, at most CW_DRAW_CAPACITY */
    int max_objects, max_sprites, max_texture_size;
    size_t max_texture_bytes;
    int max_sounds, max_music;  /* distinct files per load */
    size_t max_sound_bytes;     /* all loaded sounds, as 16-bit samples */
    int max_voices;             /* sound effects heard at once, music not included */
} CwProfile;

const CwProfile *cw_default_profile(void);           /* the Wii */
const CwProfile *cw_find_profile(const char *name);  /* NULL if unknown */

/* ---- Virtual gamepad ---- */

typedef enum CwButton {
    CW_LEFT, CW_RIGHT, CW_UP, CW_DOWN, CW_A, CW_B, CW_START,
    CW_BUTTON_COUNT
} CwButton;

/* ---- Drawing ---- */

typedef struct CwColor { uint8_t r, g, b; } CwColor;

typedef enum CwDrawKind { CW_DRAW_CLEAR, CW_DRAW_RECT, CW_DRAW_SPRITE } CwDrawKind;

typedef struct CwDrawCommand {
    CwDrawKind kind;
    CwColor color;
    int x, y, w, h;             /* top-left, in virtual pixels */
    int sprite_id;
} CwDrawCommand;

/* ---- Audio ---- */

typedef enum CwAudioKind {
    CW_AUDIO_PLAY_SOUND, CW_AUDIO_PLAY_MUSIC, CW_AUDIO_STOP_MUSIC
} CwAudioKind;

typedef struct CwAudioCommand {
    CwAudioKind kind;
    int asset_id;               /* index into core->sounds or core->music */
    bool loop;                  /* music only */
} CwAudioCommand;

/* ---- Engine state ---- */

typedef uint32_t CwId;   /* zero means no object */
typedef struct CwObject {
    CwId id;
    double x, y;
    int layer;
    bool active, destroyed;
    int sprite_id;       /* -1 means no sprite */
    bool visible;
    double ox, oy, w, h; /* zero width means no collider */
} CwObject;

typedef struct CwCore {
    const CwProfile *profile;
    int width, height;          /* virtual screen size */
    bool held[CW_BUTTON_COUNT];
    bool prev_buttons[CW_BUTTON_COUNT];
    bool drawing;               /* true between cw_begin_draw and cw_end_draw */
    bool has_background;
    CwColor background;
    int draw_count;
    CwDrawCommand draws[CW_DRAW_CAPACITY];
    CwObject objects[CW_OBJECT_CAPACITY];
    int order[CW_OBJECT_CAPACITY], object_count; /* slots in creation order */
    char sprites[CW_SPRITE_CAPACITY][CW_PATH_MAX];
    int sprite_count;
    char sounds[CW_SOUND_CAPACITY][CW_PATH_MAX];
    char music[CW_MUSIC_CAPACITY][CW_PATH_MAX];
    int sound_count, music_count;
    /* Waiting for the platform, in call order. */
    CwAudioCommand audio[CW_AUDIO_CAPACITY];
    int audio_count;
    /* One bit per pair, valid until the end of the step. */
    uint8_t overlaps[CW_OBJECT_CAPACITY][CW_OBJECT_CAPACITY / 8];
    int event_a, event_b, event_limit;
    char error[512];            /* why the last call returned false */
} CwCore;

/* Return everything to a fresh state. Used at startup and on hot reload. */
void cw_reset(CwCore *core, const CwProfile *profile, int width, int height);

/* Frame sequence, called by player/. Input is a snapshot, so a button cannot
 * change halfway through a step. */
void cw_begin_step(CwCore *core, const bool held[CW_BUTTON_COUNT]);
void cw_begin_draw(CwCore *core);
void cw_end_draw(CwCore *core);
void cw_clear_audio(CwCore *core);   /* the platform has handled the queue */

/* Calls exposed to scripts. On failure these return false and leave a
 * developer-friendly explanation in core->error. */
bool cw_button(CwCore *core, const char *name, bool *held);
bool cw_core_button_pressed(const CwCore *core, CwButton btn);
bool cw_button_pressed(CwCore *core, const char *name, bool *pressed);
bool cw_find_color(CwCore *core, const char *name, CwColor *color);
bool cw_background(CwCore *core, const char *color);
bool cw_draw_background(CwCore *core);
bool cw_clear(CwCore *core, const char *color);
bool cw_rect(CwCore *core, double x, double y, double w, double h,
             const char *color);

/* These only queue a command, so they work anywhere in a script. Paths are
 * relative to the game folder: WAV for sounds, OGG or WAV for music. */
bool cw_play_sound(CwCore *core, const char *path);
bool cw_play_music(CwCore *core, const char *path, bool loop);
bool cw_stop_music(CwCore *core);

/* IDs expire on destruction. Slots remain reserved until flush. */
CwId cw_object_create(CwCore *core, double x, double y);
const CwObject *cw_object_read(CwCore *core, CwId id); /* includes dying objects until flush */
CwObject *cw_object_get(CwCore *core, CwId id);
bool cw_object_destroy(CwCore *core, CwId id);
int cw_sprite_register(CwCore *core, const char *path); /* -1 on error */
void cw_test_overlaps(CwCore *core);
bool cw_next_collision(CwCore *core, CwId *a, CwId *b);
void cw_core_flush_destroyed(CwCore *core);
bool cw_draw_objects(CwCore *core);

#endif
