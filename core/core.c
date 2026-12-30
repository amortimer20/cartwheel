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
        .max_draw_commands = CW_DRAW_CAPACITY,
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
