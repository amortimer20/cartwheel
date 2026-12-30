#include "player.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../platform/platform.h"

#define STEP_SECONDS (1.0 / 60.0)
#define MAX_STEPS_PER_FRAME 5   /* after a long stall, slow down, don't race */

static void pause_on_error(Player *p)
{
    p->paused = true;
    platform_audio_pause();
    if (p->error.line > 0)
        fprintf(stderr, "%s:%d: %s\n", p->error.file, p->error.line, p->error.message);
    else
        fprintf(stderr, "%s\n", p->error.message);
}

/* ---- game.ini ---- */

typedef struct Settings {
    const CwProfile *profile;
    int width, height;          /* 0 means the profile's default */
} Settings;

static char *trim(char *text)
{
    while (isspace((unsigned char)*text)) text++;
    char *end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) end--;
    *end = '\0';
    return text;
}

static bool parse_size(const char *value, int *size)
{
    char *end;
    long number = strtol(value, &end, 10);
    if (end == value || *end || number < 1 || number > 10000) return false;
    *size = (int)number;
    return true;
}

/* Apply one "key = value" line. On failure, writes why into `message`. */
static bool apply_setting(Player *p, Settings *settings, char *line,
                          char *message, size_t size)
{
    char *equals = strchr(line, '=');
    if (!equals) {
        snprintf(message, size, "expected a line like: title = My Game");
        return false;
    }
    *equals = '\0';
    const char *key = trim(line), *value = trim(equals + 1);

    if (strcmp(key, "title") == 0) {
        snprintf(p->title, sizeof p->title, "%s", value);
    } else if (strcmp(key, "profile") == 0) {
        settings->profile = cw_find_profile(value);
        if (!settings->profile) {
            snprintf(message, size, "unknown profile \"%.32s\". Try: wii", value);
            return false;
        }
    } else if (strcmp(key, "width") == 0 || strcmp(key, "height") == 0) {
        int *target = key[0] == 'w' ? &settings->width : &settings->height;
        if (!parse_size(value, target)) {
            snprintf(message, size, "%s must be a whole number of pixels", key);
            return false;
        }
    } else {
        snprintf(message, size, "unknown setting \"%.32s\". "
                 "Try one of: title, profile, width, height", key);
        return false;
    }
    return true;
}

/* A missing game.ini is fine: every setting has a default. */
static bool read_settings(Player *p, Settings *settings)
{
    char path[CW_PATH_MAX + 16];
    snprintf(path, sizeof path, "%s/game.ini", p->game_dir);
    FILE *file = fopen(path, "r");
    if (!file) return true;

    bool ok = true;
    char buffer[256];
    for (int number = 1; ok && fgets(buffer, sizeof buffer, file); number++) {
        char *line = buffer;
        if (number == 1 && strncmp(line, "\xEF\xBB\xBF", 3) == 0) line += 3;
        line = trim(line);
        if (*line == '\0' || *line == ';' || *line == '#' || *line == '[') continue;
        ok = apply_setting(p, settings, line, p->error.message, sizeof p->error.message);
        if (!ok) p->error.line = number;
    }
    fclose(file);

    const CwProfile *profile = settings->profile;
    if (ok && (settings->width > profile->max_width
               || settings->height > profile->max_height)) {
        snprintf(p->error.message, sizeof p->error.message,
                 "the %s profile allows at most %dx%d pixels",
                 profile->name, profile->max_width, profile->max_height);
        ok = false;
    }
    if (!ok) snprintf(p->error.file, sizeof p->error.file, "game.ini");
    return ok;
}

/* ---- Public functions ---- */

void player_init(Player *p, const char *game_dir)
{
    memset(p, 0, sizeof *p);
    snprintf(p->game_dir, sizeof p->game_dir, "%s", game_dir);
    player_reload(p);
}

void player_reload(Player *p)
{
    platform_audio_reset();
    platform_unload_sprites();
    script_close(p->script);
    p->script = NULL;
    p->paused = false;
    p->unspent_time = 0;
    memset(&p->error, 0, sizeof p->error);
    snprintf(p->title, sizeof p->title, "Untitled game");

    const CwProfile *fallback = cw_default_profile();
    Settings settings = {.profile = fallback};
    if (!read_settings(p, &settings)) {
        cw_reset(&p->core, fallback, fallback->default_width, fallback->default_height);
        pause_on_error(p);
        return;
    }

    const CwProfile *profile = settings.profile;
    cw_reset(&p->core, profile,
             settings.width ? settings.width : profile->default_width,
             settings.height ? settings.height : profile->default_height);

    p->script = script_open(&p->core, p->game_dir, &p->error);
    if (!p->script) pause_on_error(p);
}

/* One fixed step, in the order given by docs/architecture.md (decision 8). */
static bool step(Player *p)
{
    bool held[CW_BUTTON_COUNT] = {false};
    platform_poll_input(held);
    cw_begin_step(&p->core, held);
    if (!script_update(p->script, &p->error)) return false;
    cw_test_overlaps(&p->core);
    if (!script_events(p->script, &p->error)) return false;
    cw_core_flush_destroyed(&p->core);
    return true;
}

static bool draw(Player *p)
{
    cw_begin_draw(&p->core);
    bool ok = cw_draw_background(&p->core) && cw_draw_objects(&p->core);
    if (!ok) snprintf(p->error.message, sizeof p->error.message, "%s", p->core.error);
    else ok = script_draw(p->script, &p->error);
    cw_end_draw(&p->core);
    return ok && platform_prepare_sprites(&p->core, p->game_dir, &p->error);
}

void player_frame(Player *p, double elapsed)
{
    if (!p->paused) {
        p->unspent_time += elapsed;
        int steps = 0;
        bool ok = true;
        while (ok && p->unspent_time >= STEP_SECONDS && steps < MAX_STEPS_PER_FRAME) {
            p->unspent_time -= STEP_SECONDS;
            steps++;
            ok = step(p);
        }
        /* Still behind after the most steps allowed: give up on catching up.
         * A leftover part of a step is normal and carries over. */
        if (p->unspent_time >= STEP_SECONDS) p->unspent_time = 0;

        /* Only the newest step can be seen, so catching up draws once. With no
         * new step, the previous draw list is simply presented again. */
        if (ok && steps > 0) ok = draw(p);

        /* Even without a new step, because music needs topping up. */
        if (ok) {
            ok = platform_audio_update(&p->core, p->game_dir, &p->error);
            cw_clear_audio(&p->core);
        }
        if (!ok) pause_on_error(p);
    }
    platform_present(&p->core, p->paused ? &p->error : NULL);
}

void player_shutdown(Player *p)
{
    platform_audio_reset();
    platform_unload_sprites();
    script_close(p->script);
    p->script = NULL;
}
