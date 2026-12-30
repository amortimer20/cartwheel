/* Cartwheel's public C API.
 *
 * The core is plain C11 and knows nothing about windows, consoles or scripting
 * languages. It never calls scripts: script adapters call it, and platforms
 * read its draw list. */
#ifndef CARTWHEEL_H
#define CARTWHEEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

typedef enum CwDrawKind { CW_DRAW_CLEAR, CW_DRAW_RECT } CwDrawKind;

typedef struct CwDrawCommand {
    CwDrawKind kind;
    CwColor color;
    int x, y, w, h;             /* CW_DRAW_RECT only, in virtual pixels */
} CwDrawCommand;

/* ---- Engine state ---- */

typedef struct CwCore {
    const CwProfile *profile;
    int width, height;          /* virtual screen size */
    bool held[CW_BUTTON_COUNT];
    bool drawing;               /* true between cw_begin_draw and cw_end_draw */
    int draw_count;
    CwDrawCommand draws[CW_DRAW_CAPACITY];
    char error[512];            /* why the last call returned false */
} CwCore;

/* Return everything to a fresh state. Used at startup and on hot reload. */
void cw_reset(CwCore *core, const CwProfile *profile, int width, int height);

/* Frame sequence, called by player/. Input is a snapshot, so a button cannot
 * change halfway through a step. */
void cw_begin_step(CwCore *core, const bool held[CW_BUTTON_COUNT]);
void cw_begin_draw(CwCore *core);
void cw_end_draw(CwCore *core);

/* Calls exposed to scripts. On failure these return false and leave a
 * developer-friendly explanation in core->error. */
bool cw_button(CwCore *core, const char *name, bool *held);
bool cw_find_color(CwCore *core, const char *name, CwColor *color);
bool cw_clear(CwCore *core, const char *color);
bool cw_rect(CwCore *core, double x, double y, double w, double h,
             const char *color);

#endif
