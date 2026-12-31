#include "cartwheel.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---- Profiles ---- */

static const CwProfile profiles[] = {
    {
        .name = "wii",
        .default_width = 320, .default_height = 240,
        .max_width = 640, .max_height = 480,
        .script_memory = 8 * 1024 * 1024,
        .script_instructions = 10 * 1000 * 1000,
        .max_objects = CW_OBJECT_CAPACITY, .max_sprites = CW_SPRITE_CAPACITY,
        .max_texture_size = 1024, .max_texture_bytes = 16 * 1024 * 1024,
        .max_draw_commands = CW_DRAW_CAPACITY,
        .max_sounds = CW_SOUND_CAPACITY, .max_music = CW_MUSIC_CAPACITY,
        .max_sound_bytes = 16 * 1024 * 1024,
        .max_voices = CW_VOICE_CAPACITY,
    },
};

const CwProfile *cw_default_profile(void) { return &profiles[0]; }

const CwProfile *cw_find_profile(const char *name)
{
    for (size_t i = 0; i < sizeof profiles / sizeof profiles[0]; i++)
        if (strcmp(profiles[i].name, name) == 0) return &profiles[i];
    return NULL;
}

/* ---- Name tables ---- */

static const char *const button_names[CW_BUTTON_COUNT] = {
    [CW_LEFT] = "left", [CW_RIGHT] = "right", [CW_UP] = "up",
    [CW_DOWN] = "down", [CW_A] = "a", [CW_B] = "b", [CW_START] = "start",
};

static const char *const color_names[] = {
    "black", "white", "gray", "darkgray", "lightgray", "navy", "blue",
    "skyblue", "cyan", "green", "darkgreen", "lime", "red", "maroon",
    "orange", "gold", "yellow", "brown", "pink", "purple",
};

#define COLOR_COUNT (sizeof color_names / sizeof color_names[0])

/* Same order as color_names. */
static const CwColor color_values[COLOR_COUNT] = {
    {0, 0, 0}, {255, 255, 255}, {128, 128, 128}, {64, 64, 64}, {200, 200, 200},
    {16, 24, 72}, {40, 90, 220}, {110, 190, 250}, {0, 220, 220},
    {40, 170, 70}, {16, 90, 40}, {150, 230, 40}, {220, 50, 50}, {120, 24, 40},
    {250, 140, 30}, {250, 200, 50}, {250, 240, 80}, {130, 85, 50},
    {250, 140, 180}, {140, 70, 190},
};

/* Index of `name`, or -1 after writing an error that lists the valid names. */
static int find_name(CwCore *core, const char *kind, const char *name,
                     const char *const *names, int count)
{
    for (int i = 0; i < count; i++)
        if (strcmp(names[i], name) == 0) return i;

    size_t size = sizeof core->error;
    size_t used = (size_t)snprintf(core->error, size,
                                   "unknown %s \"%.32s\". Try one of: ", kind, name);
    for (int i = 0; i < count && used < size; i++)
        used += (size_t)snprintf(core->error + used, size - used, "%s%s",
                                 i ? ", " : "", names[i]);
    return -1;
}

/* ---- Frame sequence ---- */

void cw_reset(CwCore *core, const CwProfile *profile, int width, int height)
{
    memset(core, 0, sizeof *core);
    core->profile = profile;
    core->width = width;
    core->height = height;
}

void cw_begin_step(CwCore *core, const bool held[CW_BUTTON_COUNT])
{
    memcpy(core->prev_buttons, core->held, sizeof core->held);
    memcpy(core->held, held, sizeof core->held);
}

void cw_begin_draw(CwCore *core)
{
    core->draw_count = 0;
    core->drawing = true;
}

void cw_end_draw(CwCore *core) { core->drawing = false; }

/* ---- Input ---- */

bool cw_button(CwCore *core, const char *name, bool *held)
{
    int i = find_name(core, "button", name, button_names, CW_BUTTON_COUNT);
    if (i < 0) return false;
    *held = core->held[i];
    return true;
}

bool cw_core_button_pressed(const CwCore *core, CwButton btn)
{
    return (unsigned)btn < CW_BUTTON_COUNT && core->held[btn] && !core->prev_buttons[btn];
}

bool cw_button_pressed(CwCore *core, const char *name, bool *pressed)
{
    int i = find_name(core, "button", name, button_names, CW_BUTTON_COUNT);
    if (i < 0) return false;
    *pressed = cw_core_button_pressed(core, (CwButton)i);
    return true;
}

/* ---- Drawing ---- */

bool cw_find_color(CwCore *core, const char *name, CwColor *color)
{
    int i = find_name(core, "color", name, color_names, (int)COLOR_COUNT);
    if (i < 0) return false;
    *color = color_values[i];
    return true;
}

static bool push_draw(CwCore *core, const char *function, CwDrawCommand command)
{
    if (!core->drawing) {
        snprintf(core->error, sizeof core->error,
                 "%s() only works inside draw()", function);
        return false;
    }
    if (core->draw_count >= core->profile->max_draw_commands) {
        snprintf(core->error, sizeof core->error,
                 "too many things drawn in one frame (the limit is %d)",
                 core->profile->max_draw_commands);
        return false;
    }
    core->draws[core->draw_count++] = command;
    return true;
}

bool cw_background(CwCore *core, const char *color)
{
    if (!cw_find_color(core, color, &core->background)) return false;
    core->has_background = true;
    return true;
}

bool cw_draw_background(CwCore *core)
{
    CwDrawCommand command = {.kind = CW_DRAW_CLEAR, .color = core->background};
    return !core->has_background || push_draw(core, "background", command);
}

bool cw_clear(CwCore *core, const char *color)
{
    CwDrawCommand command = {.kind = CW_DRAW_CLEAR};
    return cw_find_color(core, color, &command.color)
        && push_draw(core, "clear", command);
}

/* Round down to a whole pixel here so every console agrees. The clamp keeps
 * the conversion to int defined, and is far outside any screen. */
static int to_pixel(double value)
{
    if (value < -32768) return -32768;
    if (value > 32767) return 32767;
    return (int)floor(value);
}

bool cw_rect(CwCore *core, double x, double y, double w, double h,
             const char *color)
{
    if (!isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h)) {
        snprintf(core->error, sizeof core->error,
                 "rect() was given a position or size that is not a normal "
                 "number (was something divided by zero?)");
        return false;
    }
    CwDrawCommand command = {
        .kind = CW_DRAW_RECT,
        .x = to_pixel(x), .y = to_pixel(y), .w = to_pixel(w), .h = to_pixel(h),
    };
    return cw_find_color(core, color, &command.color)
        && push_draw(core, "rect", command);
}


/* Low ten bits hold slot + 1, or zero for a free slot. */
#define SLOT_MASK 1023u

CwId cw_object_create(CwCore *c, double x, double y)
{
    if (!isfinite(x) || !isfinite(y)) {
        snprintf(c->error, sizeof c->error, "object coordinates must be finite");
        return 0;
    }
    for (int i = 0; i < c->profile->max_objects && i < CW_OBJECT_CAPACITY; i++) {
        CwObject *o = &c->objects[i];
        if (o->id & SLOT_MASK) continue;
        CwId id = o->id | (CwId)(i + 1);
        *o = (CwObject){.id = id, .x = x, .y = y, .active = true, .sprite_id = -1};
        c->order[c->object_count++] = i;
        return id;
    }
    snprintf(c->error, sizeof c->error, "too many objects (limit %d)", c->profile->max_objects);
    return 0;
}

static CwObject *lookup(CwCore *c, CwId id)
{
    unsigned slot = (id & SLOT_MASK) - 1;
    if (slot >= CW_OBJECT_CAPACITY) return NULL;
    CwObject *o = &c->objects[slot];
    return o->id == id ? o : NULL;
}

const CwObject *cw_object_read(CwCore *c, CwId id)
{
    return lookup(c, id);
}

CwObject *cw_object_get(CwCore *c, CwId id)
{
    CwObject *o = lookup(c, id);
    return o && !o->destroyed ? o : NULL;
}

bool cw_object_destroy(CwCore *c, CwId id)
{
    CwObject *o = cw_object_get(c, id);
    if (!o) return false;
    o->destroyed = true;
    return true;
}

void cw_core_flush_destroyed(CwCore *c)
{
    int kept = 0;
    for (int i = 0; i < c->object_count; i++) {
        int slot = c->order[i];
        CwObject *o = &c->objects[slot];
        if (o->destroyed)
            o->id = (o->id | SLOT_MASK) + 1u;
        else
            c->order[kept++] = slot;
    }
    c->object_count = kept;
    c->event_limit = 0;
}

/* ---- Asset paths ---- */

/* Assets stay inside the game folder. `extension` is four characters long. */
static bool is_asset_path(const char *path, const char *extension)
{
    size_t n = strlen(path);
    return n >= 5 && n < CW_PATH_MAX && !strcmp(path + n - 4, extension)
        && path[0] != '/' && !strpbrk(path, ":\\") && !strstr(path, "..")
        && !strstr(path, "//");
}

/* The index of `path`, added if it is new, or -1 if there is no room. */
static int register_path(char paths[][CW_PATH_MAX], int *count, int limit,
                         const char *path)
{
    for (int i = 0; i < *count; i++)
        if (!strcmp(path, paths[i])) return i;
    if (*count >= limit) return -1;
    strcpy(paths[*count], path);
    return (*count)++;
}

static int smaller(int a, int b) { return a < b ? a : b; }

int cw_sprite_register(CwCore *c, const char *path)
{
    if (!is_asset_path(path, ".png")) {
        snprintf(c->error, sizeof c->error, "Sprite.image expected a relative PNG path like assets/player.png");
        return -1;
    }
    int limit = smaller(c->profile->max_sprites, CW_SPRITE_CAPACITY);
    int id = register_path(c->sprites, &c->sprite_count, limit, path);
    if (id < 0) snprintf(c->error, sizeof c->error, "too many sprites (limit %d)", limit);
    return id;
}

/* ---- Audio ---- */

/* Checked before registering a path, so a rejected call uses up no file slot. */
static bool audio_has_room(CwCore *c)
{
    if (c->audio_count < CW_AUDIO_CAPACITY) return true;
    snprintf(c->error, sizeof c->error,
             "too many sound and music calls in one frame (the limit is %d)",
             CW_AUDIO_CAPACITY);
    return false;
}

/* Only call this after audio_has_room(). */
static void push_audio(CwCore *c, CwAudioCommand command)
{
    c->audio[c->audio_count++] = command;
}

bool cw_play_sound(CwCore *c, const char *path)
{
    if (!is_asset_path(path, ".wav")) {
        snprintf(c->error, sizeof c->error,
                 "play_sound() expected a relative WAV path like assets/coin.wav, "
                 "but got \"%.64s\"", path);
        return false;
    }
    if (!audio_has_room(c)) return false;
    int limit = smaller(c->profile->max_sounds, CW_SOUND_CAPACITY);
    int id = register_path(c->sounds, &c->sound_count, limit, path);
    if (id < 0) {
        snprintf(c->error, sizeof c->error,
                 "too many different sound files (limit %d)", limit);
        return false;
    }
    push_audio(c, (CwAudioCommand){.kind = CW_AUDIO_PLAY_SOUND, .asset_id = id});
    return true;
}

bool cw_play_music(CwCore *c, const char *path, bool loop)
{
    if (!is_asset_path(path, ".ogg") && !is_asset_path(path, ".wav")) {
        snprintf(c->error, sizeof c->error,
                 "play_music() expected a relative OGG or WAV path like "
                 "assets/theme.ogg, but got \"%.64s\"", path);
        return false;
    }
    if (!audio_has_room(c)) return false;
    int limit = smaller(c->profile->max_music, CW_MUSIC_CAPACITY);
    int id = register_path(c->music, &c->music_count, limit, path);
    if (id < 0) {
        snprintf(c->error, sizeof c->error,
                 "too many different music files (limit %d)", limit);
        return false;
    }
    push_audio(c, (CwAudioCommand){.kind = CW_AUDIO_PLAY_MUSIC,
                                   .asset_id = id, .loop = loop});
    return true;
}

bool cw_stop_music(CwCore *c)
{
    if (!audio_has_room(c)) return false;
    push_audio(c, (CwAudioCommand){.kind = CW_AUDIO_STOP_MUSIC});
    return true;
}

void cw_clear_audio(CwCore *c) { c->audio_count = 0; }

/* ---- Collisions and drawing objects ---- */

static CwObject *ordered(CwCore *c, int index)
{
    return &c->objects[c->order[index]];
}

static bool collidable(const CwObject *o)
{
    return o->active && !o->destroyed && o->w > 0 && o->h > 0;
}

void cw_test_overlaps(CwCore *c)
{
    c->event_a = 0;
    c->event_b = 1;
    c->event_limit = c->object_count;
    for (int i = 0; i < c->event_limit; i++) {
        CwObject *a = ordered(c, i);
        memset(c->overlaps[i], 0, sizeof c->overlaps[i]);
        if (!collidable(a)) continue;
        for (int j = i + 1; j < c->event_limit; j++) {
            CwObject *b = ordered(c, j);
            if (!collidable(b)) continue;
            double dx = (b->x + b->ox) - (a->x + a->ox);
            double dy = (b->y + b->oy) - (a->y + a->oy);
            if (dx < a->w && dx > -b->w && dy < a->h && dy > -b->h)
                c->overlaps[i][j / 8] |= (uint8_t)(1u << (j % 8));
        }
    }
}

bool cw_next_collision(CwCore *c, CwId *a, CwId *b)
{
    while (c->event_a < c->event_limit) {
        int i = c->event_a;
        while (c->event_b < c->event_limit) {
            int j = c->event_b++;
            if (!(c->overlaps[i][j / 8] & (1u << (j % 8)))) continue;
            if (!collidable(ordered(c, i)) || !collidable(ordered(c, j))) continue;
            *a = ordered(c, i)->id;
            *b = ordered(c, j)->id;
            return true;
        }
        c->event_b = ++c->event_a + 1;
    }
    return false;
}

bool cw_draw_objects(CwCore *c)
{
    /* Stable insertion sort keeps equal layers in creation order. */
    CwObject *sorted[CW_OBJECT_CAPACITY];
    int count = 0;
    for (int i = 0; i < c->object_count; i++) {
        CwObject *o = ordered(c, i);
        if (!o->active || o->destroyed || !o->visible || o->sprite_id < 0) continue;
        int j = count++;
        while (j && sorted[j - 1]->layer > o->layer) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = o;
    }
    for (int i = 0; i < count; i++) {
        CwObject *o = sorted[i];
        CwDrawCommand d = {.kind = CW_DRAW_SPRITE, .sprite_id = o->sprite_id,
                           .x = to_pixel(o->x), .y = to_pixel(o->y)};
        if (!push_draw(c, "Sprite", d)) return false;
    }
    return true;
}
