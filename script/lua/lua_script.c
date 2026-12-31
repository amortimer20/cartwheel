/* Plain Lua 5.4 implementation of script.h.
 *
 * Lua reports errors with longjmp, so anything that can fail must run under
 * run_protected(). Outside it, Lua would abort the whole program. */
#include "../script.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"

#define OBJECT_FILE "cartwheel/object.lua"
#define COMPILED_DIR ".cartwheel"    /* written by tools/cartscript */
#define HOOK_INTERVAL 1000           /* instructions between stuck-script checks */
#define MODULES "cartwheel.modules"  /* registry table: results of require() */

struct Script {
    lua_State *L;                    /* the main Lua thread */
    CwCore *core;
    char game_dir[CW_PATH_MAX];
    bool compiled;                   /* CartScript: run COMPILED_DIR, report .ts names */
    size_t memory_used;
    int instructions_left;
    bool stopped;                    /* ran too long; this VM may not continue */
    CwError error;                   /* filled by on_error() or charge() */
};

/* Lua copies this per-thread slot into new coroutines, so it always works. */
static Script *get_script(lua_State *L)
{
    return *(Script **)lua_getextraspace(L);
}

/* ---- Memory cap ---- */

static void *limited_alloc(void *user, void *ptr, size_t old_size, size_t new_size)
{
    Script *s = user;
    if (!ptr) old_size = 0;          /* Lua passes a type tag here, not a size */

    if (new_size == 0) {
        free(ptr);
        s->memory_used -= old_size;
        return NULL;
    }
    if (new_size > old_size
        && new_size - old_size > s->core->profile->script_memory - s->memory_used)
        return NULL;                 /* Lua collects garbage, retries, then errors */

    void *result = realloc(ptr, new_size);
    if (result) s->memory_used = s->memory_used - old_size + new_size;
    return result;
}

/* ---- Errors ---- */

/* Split Lua's "main.lua:12: message" into its parts. Compiled CartScript keeps
 * its line numbers and is loaded under its .ts name, as in "main.ts:12: ". */
static bool split_location(const char *text, CwError *error)
{
    const char *colon = strchr(text, ':');
    if (!colon) return false;
    size_t length = (size_t)(colon - text);
    if (!(length > 4 && !strncmp(colon - 4, ".lua", 4))
        && !(length > 3 && !strncmp(colon - 3, ".ts", 3)))
        return false;
    if (length >= sizeof error->file || strcspn(text, " \t\r\n") < length)
        return false;

    char *end;
    long line = strtol(text + length + 1, &end, 10);
    if (line <= 0 || strncmp(end, ": ", 2) != 0) return false;

    memcpy(error->file, text, length);
    error->file[length] = '\0';
    error->line = (int)line;
    snprintf(error->message, sizeof error->message, "%s", end + 2);
    return true;
}

/* Point the error at the innermost Lua function that is running. */
static void locate_error(lua_State *L, CwError *error)
{
    lua_Debug info;
    for (int level = 0; lua_getstack(L, level, &info); level++) {
        lua_getinfo(L, "Sl", &info);
        if (info.currentline > 0 && strcmp(info.short_src, OBJECT_FILE) != 0) {
            snprintf(error->file, sizeof error->file, "%s", info.short_src);
            error->line = info.currentline;
            return;
        }
    }
}

/* Message handler: runs at the point of failure, before the stack unwinds. */
static int on_error(lua_State *L)
{
    Script *s = get_script(L);
    if (s->stopped) return 1;        /* charge() already recorded it */

    CwError *error = &s->error;
    memset(error, 0, sizeof *error);

    if (lua_type(L, 1) != LUA_TSTRING) {
        snprintf(error->message, sizeof error->message,
                 "error() was given a %s instead of a message", luaL_typename(L, 1));
    } else if (split_location(lua_tostring(L, 1), error)) {
        if (!strcmp(error->file, OBJECT_FILE)) locate_error(L, error);
        return 1;
    } else {
        snprintf(error->message, sizeof error->message, "%s", lua_tostring(L, 1));
    }

    locate_error(L, error);          /* the message did not say where */
    return 1;
}

static void on_count(lua_State *L, lua_Debug *info);

/* Take HOOK_INTERVAL instructions from this call's budget, and stop the script
 * with an error once the budget runs out. */
static void charge(lua_State *L)
{
    Script *s = get_script(L);
    s->instructions_left -= HOOK_INTERVAL;
    if (!s->stopped && s->instructions_left > 0) return;

    if (!s->stopped) {
        s->stopped = true;
        memset(&s->error, 0, sizeof s->error);
        locate_error(L, &s->error);
        snprintf(s->error.message, sizeof s->error.message,
                 "the script ran for too long without finishing. "
                 "Is there a loop that never ends?");
    }
    /* Fail on every instruction from now on, so a script that catches this
     * error with pcall() cannot carry on looping. */
    lua_sethook(L, on_count, LUA_MASKCOUNT, 1);
    lua_sethook(s->L, on_count, LUA_MASKCOUNT, 1);
    luaL_error(L, "script stopped");
}

/* Lua calls this every HOOK_INTERVAL instructions, counted per coroutine. */
static void on_count(lua_State *L, lua_Debug *info)
{
    (void)info;
    charge(L);
}

/* Run a C function that may raise Lua errors. */
static bool run_protected(Script *s, lua_CFunction function, CwError *error)
{
    lua_State *L = s->L;
    int status = LUA_OK;

    if (!s->stopped) {
        s->instructions_left = s->core->profile->script_instructions;
        lua_settop(L, 0);
        lua_pushcfunction(L, on_error);
        lua_pushcfunction(L, function);
        status = lua_pcall(L, 0, 0, 1);
        /* A stopped script can still "succeed" by returning from pcall(). */
        if (status == LUA_OK && !s->stopped) return true;
    }

    if (status == LUA_ERRMEM && !s->stopped) {   /* on_error() is skipped */
        memset(&s->error, 0, sizeof s->error);
        snprintf(s->error.message, sizeof s->error.message,
                 "the script used more than its %d KB of memory. Is a table "
                 "growing forever, or a function calling itself forever?",
                 (int)(s->core->profile->script_memory / 1024));
    } else if (status == LUA_ERRERR && !s->stopped) {
        memset(&s->error, 0, sizeof s->error);
        snprintf(s->error.message, sizeof s->error.message,
                 "the script failed, and so did reporting the failure");
    }
    *error = s->error;
    return false;
}

/* ---- Loading game files ---- */

typedef struct Reader {
    FILE *file;
    bool started;
    char buffer[1024];
} Reader;

static const char *read_chunk(lua_State *L, void *user, size_t *size)
{
    (void)L;
    Reader *reader = user;
    const char *data = reader->buffer;
    *size = fread(reader->buffer, 1, sizeof reader->buffer, reader->file);
    if (!reader->started) {
        reader->started = true;
        /* Some Windows editors save an invisible UTF-8 marker at the start. */
        if (*size >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0) {
            data += 3;
            *size -= 3;
        }
    }
    return data;
}

/* Push a script file as a function, or raise an error. `module` is its path in
 * the game folder without the extension. */
static void load_game_file(lua_State *L, const char *module)
{
    const Script *s = get_script(L);
    const char *full_path = lua_pushfstring(L, "%s/%s%s.lua", s->game_dir,
                                            s->compiled ? COMPILED_DIR "/" : "", module);
    const char *chunk_name = lua_pushfstring(L, "@%s%s", module,
                                             s->compiled ? ".ts" : ".lua");

    Reader reader = {.file = fopen(full_path, "rb")};
    if (!reader.file) luaL_error(L, "could not open %s", full_path);

    /* lua_load() returns errors rather than raising them, so the file is
     * always closed. "t" accepts source text and refuses bytecode. */
    int status = lua_load(L, read_chunk, &reader, chunk_name, "t");
    bool read_failed = ferror(reader.file) != 0;
    fclose(reader.file);

    if (status != LUA_OK) lua_error(L);
    if (read_failed) luaL_error(L, "could not read %s", full_path);
}

/* "enemies.slime" is fine. Slashes, "..", and drive letters are not. */
static bool is_module_name(const char *name, size_t length)
{
    bool after_dot = true;
    for (size_t i = 0; i < length; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c == '.') {
            if (after_dot) return false;
            after_dot = true;
        } else if (isalnum(c) || c == '_' || c == '-') {
            after_dot = false;
        } else {
            return false;
        }
    }
    return !after_dot;
}

/* require("enemies.slime") runs enemies/slime.lua from the game folder once,
 * and returns the same result every time after that. */
static int l_require(lua_State *L)
{
    static char loading;             /* its address marks a module mid-load */
    size_t length;
    const char *name = luaL_checklstring(L, 1, &length);
    if (!is_module_name(name, length))
        return luaL_error(L, "bad module name '%s'. Use names like \"enemy\" or "
                             "\"enemies.slime\" for files in the game folder", name);
    lua_settop(L, 1);
    lua_getfield(L, LUA_REGISTRYINDEX, MODULES);                  /* index 2 */

    lua_getfield(L, 2, name);
    if (lua_touserdata(L, -1) == &loading)
        return luaL_error(L, "module '%s' requires itself, directly or through "
                             "another module", name);
    if (!lua_isnil(L, -1)) return 1;

    luaL_gsub(L, name, ".", "/");
    load_game_file(L, lua_tostring(L, -1));

    lua_pushlightuserdata(L, &loading);
    lua_setfield(L, 2, name);
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        lua_pushnil(L);              /* allow another try */
        lua_setfield(L, 2, name);
        return lua_error(L);
    }
    if (lua_isnil(L, -1)) lua_pushboolean(L, 1);
    lua_pushvalue(L, -1);
    lua_setfield(L, 2, name);
    return 1;
}

/* ---- Sandbox replacements for standard functions ---- */

/* load(), but source text only. Upvalue 1 is the original. */
static int l_load(lua_State *L)
{
    if (lua_gettop(L) < 3) lua_settop(L, 3);
    lua_pushliteral(L, "t");
    lua_replace(L, 3);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

/* setmetatable(), but without __gc. Lua turns hooks off while it runs those
 * finalizers, so an infinite loop in one could never be stopped. */
static int l_setmetatable(lua_State *L)
{
    if (lua_istable(L, 2)) {
        lua_pushliteral(L, "__gc");
        if (lua_rawget(L, 2) != LUA_TNIL)
            return luaL_error(L, "__gc is not supported in Cartwheel scripts");
        lua_pop(L, 1);
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, 1);
    return 1;
}

/* coroutine.create() and coroutine.wrap(). Upvalue 1 is the original. Lua counts
 * instructions separately for each coroutine, so one that ends before its first
 * on_count() would be free. Paying for that first interval up front stops a loop
 * from dodging the limit by starting endless short coroutines. */
static int l_new_coroutine(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TFUNCTION);
    charge(L);
    lua_settop(L, 1);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, 1, 1);
    return 1;
}

static void wrap_global(lua_State *L, const char *name, lua_CFunction wrapper)
{
    lua_getglobal(L, name);
    lua_pushcclosure(L, wrapper, 1);
    lua_setglobal(L, name);
}

/* ---- Engine functions for scripts ---- */

static int check_core(lua_State *L, bool ok)
{
    return ok ? 0 : luaL_error(L, "%s", get_script(L)->core->error);
}

static int l_background(lua_State *L)
{
    return check_core(L, cw_background(get_script(L)->core, luaL_checkstring(L, 1)));
}

static int l_clear(lua_State *L)
{
    const char *color = luaL_checkstring(L, 1);
    return check_core(L, cw_clear(get_script(L)->core, color));
}

static int l_rect(lua_State *L)
{
    double x = luaL_checknumber(L, 1), y = luaL_checknumber(L, 2);
    double w = luaL_checknumber(L, 3), h = luaL_checknumber(L, 4);
    const char *color = luaL_checkstring(L, 5);
    return check_core(L, cw_rect(get_script(L)->core, x, y, w, h, color));
}

/* Only convert primitive values. luaL_tolstring could invoke user __tostring. */
static int l_log(lua_State *L)
{
    char line[1024];
    size_t used = 0;
    int count = lua_gettop(L);
    for (int i = 1; i <= count; i++) {
        const char *value;
        size_t length;
        int type = lua_type(L, i);
        if (type == LUA_TNUMBER || type == LUA_TSTRING) {
            if (type == LUA_TNUMBER && !lua_isinteger(L, i)) {
                int exact;
                lua_Integer n = lua_tointegerx(L, i, &exact);
                if (exact) {
                    lua_pushinteger(L, n);
                    lua_replace(L, i);
                }
            }
            value = lua_tolstring(L, i, &length);
        } else {
            value = type == LUA_TBOOLEAN ? (lua_toboolean(L, i) ? "true" : "false")
                                         : lua_typename(L, type);
            length = strlen(value);
        }
        if (i > 1) line[used++] = ' ';
        size_t room = sizeof line - used;
        size_t copy = length < room ? length : room;
        memcpy(line + used, value, copy);
        used += copy;
        if (length > room || (used == sizeof line && i < count)) {
            memcpy(line + used - 3, "...", 3);
            break;
        }
    }
    fwrite(line, 1, used, stdout);
    fputc('\n', stdout);
    fflush(stdout);
    return 0;
}

static int l_button_pressed(lua_State *L)
{
    bool pressed = false;
    const char *name = luaL_checkstring(L, 1);
    check_core(L, cw_button_pressed(get_script(L)->core, name, &pressed));
    lua_pushboolean(L, pressed);
    return 1;
}

static int l_button(lua_State *L)
{
    bool held = false;
    const char *name = luaL_checkstring(L, 1);
    check_core(L, cw_button(get_script(L)->core, name, &held));
    lua_pushboolean(L, held);
    return 1;
}

/* Check a file name argument here, so mistakes get a friendlier message than
 * Lua's "bad argument #1 to '?'". */
static const char *audio_path(lua_State *L, const char *function, const char *example)
{
    if (lua_type(L, 1) != LUA_TSTRING)
        luaL_error(L, "%s() expected a file name in quotes, like %s(\"%s\"), but got %s",
                   function, function, example, luaL_typename(L, 1));
    size_t length;
    const char *path = lua_tolstring(L, 1, &length);
    if (strlen(path) != length)
        luaL_error(L, "%s() was given a file name containing a zero byte", function);
    return path;
}

static int l_play_sound(lua_State *L)
{
    const char *path = audio_path(L, "play_sound", "assets/coin.wav");
    return check_core(L, cw_play_sound(get_script(L)->core, path));
}

/* play_music(name, loop): leaving out `loop` means true. */
static int l_play_music(lua_State *L)
{
    const char *path = audio_path(L, "play_music", "assets/theme.ogg");
    if (!lua_isnoneornil(L, 2) && !lua_isboolean(L, 2))
        return luaL_error(L, "play_music() expected true or false for loop, but got %s",
                          luaL_typename(L, 2));
    bool loop = lua_isnoneornil(L, 2) || lua_toboolean(L, 2);
    return check_core(L, cw_play_music(get_script(L)->core, path, loop));
}

static int l_stop_music(lua_State *L)
{
    return check_core(L, cw_stop_music(get_script(L)->core));
}

static double finite_number(lua_State *L, int index)
{
    double value = luaL_checknumber(L, index);
    if (!isfinite(value)) luaL_error(L, "expected a finite number");
    return value;
}

static CwObject *checked_object(lua_State *L)
{
    CwObject *o = cw_object_get(get_script(L)->core, (CwId)luaL_checkinteger(L, 1));
    if (!o) luaL_error(L, "GameObject has been destroyed");
    return o;
}

static int l_create(lua_State *L)
{
    CwId id = cw_object_create(get_script(L)->core, finite_number(L, 1), finite_number(L, 2));
    check_core(L, id != 0);
    lua_pushinteger(L, id);
    return 1;
}

static int l_destroy(lua_State *L)
{
    cw_object_destroy(get_script(L)->core, checked_object(L)->id);
    return 0;
}

static int image_id(lua_State *L, int index)
{
    size_t length;
    if (lua_type(L, index) != LUA_TSTRING) luaL_error(L, "Sprite.image must be a PNG path");
    const char *path = luaL_checklstring(L, index, &length);
    if (strlen(path) != length) luaL_error(L, "invalid Sprite.image PNG path");
    int id = cw_sprite_register(get_script(L)->core, path);
    check_core(L, id >= 0);
    return id;
}

static int l_sprite(lua_State *L)
{
    CwObject *o = checked_object(L);
    if (!lua_isnil(L, 3)) luaL_checktype(L, 3, LUA_TBOOLEAN);
    o->sprite_id = image_id(L, 2);
    o->visible = lua_isnil(L, 3) || lua_toboolean(L, 3);
    return 0;
}

static double dimension(lua_State *L, int index, const char *key)
{
    double size = lua_tonumber(L, index);
    if (lua_type(L, index) != LUA_TNUMBER || !isfinite(size) || size <= 0)
        luaL_error(L, "Collider.%s must be a positive number", key);
    return size;
}

static int l_collider(lua_State *L)
{
    CwObject *o = checked_object(L);
    double ox = finite_number(L, 2), oy = finite_number(L, 3);
    double w = dimension(L, 4, "w"), h = dimension(L, 5, "h");
    o->ox = ox;
    o->oy = oy;
    o->w = w;
    o->h = h;
    return 0;
}

static int l_read(lua_State *L)
{
    const CwObject *o = cw_object_read(get_script(L)->core, (CwId)luaL_checkinteger(L, 1));
    if (!o) return luaL_error(L, "GameObject has been destroyed");
    const char *key = luaL_checkstring(L, 2);
    if (!strcmp(key, "x")) lua_pushnumber(L, o->x);
    else if (!strcmp(key, "y")) lua_pushnumber(L, o->y);
    else if (!strcmp(key, "layer")) lua_pushinteger(L, o->layer);
    else if (!strcmp(key, "active")) lua_pushboolean(L, o->active);
    else if (!strcmp(key, "visible")) lua_pushboolean(L, o->visible);
    else if (!strcmp(key, "image") && o->sprite_id >= 0)
        lua_pushstring(L, get_script(L)->core->sprites[o->sprite_id]);
    else if (!strcmp(key, "ox")) lua_pushnumber(L, o->ox);
    else if (!strcmp(key, "oy")) lua_pushnumber(L, o->oy);
    else if (!strcmp(key, "w")) lua_pushnumber(L, o->w);
    else if (!strcmp(key, "h")) lua_pushnumber(L, o->h);
    else lua_pushnil(L);
    return 1;
}

static int l_write(lua_State *L)
{
    CwObject *o = checked_object(L);
    const char *key = luaL_checkstring(L, 2);
    if (!strcmp(key, "x") || !strcmp(key, "y")) {
        double value = lua_tonumber(L, 3);
        if (lua_type(L, 3) != LUA_TNUMBER || !isfinite(value))
            return luaL_error(L, "GameObject.%s must be a finite number", key);
        if (key[0] == 'x') o->x = value;
        else o->y = value;
    }
    else if (!strcmp(key, "layer")) {
        lua_Integer value = luaL_checkinteger(L, 3);
        if (value < INT_MIN || value > INT_MAX) return luaL_error(L, "layer out of range");
        o->layer = (int)value;
    } else if (!strcmp(key, "active") || !strcmp(key, "visible")) {
        luaL_checktype(L, 3, LUA_TBOOLEAN);
        if (!strcmp(key, "active")) o->active = lua_toboolean(L, 3) != 0;
        else o->visible = lua_toboolean(L, 3) != 0;
    } else if (!strcmp(key, "image")) o->sprite_id = image_id(L, 3);
    else if (!strcmp(key, "ox")) o->ox = finite_number(L, 3);
    else if (!strcmp(key, "oy")) o->oy = finite_number(L, 3);
    else if (!strcmp(key, "w")) o->w = dimension(L, 3, key);
    else if (!strcmp(key, "h")) o->h = dimension(L, 3, key);
    return 0;
}

static int l_next_collision(lua_State *L)
{
    CwId a, b;
    if (!cw_next_collision(get_script(L)->core, &a, &b)) return 0;
    lua_pushinteger(L, a);
    lua_pushinteger(L, b);
    return 2;
}

/* ---- Steps run under run_protected() ---- */

static int setup(lua_State *L)
{
    static const luaL_Reg libraries[] = {
        {LUA_GNAME, luaopen_base},
        {LUA_MATHLIBNAME, luaopen_math},
        {LUA_STRLIBNAME, luaopen_string},
        {LUA_TABLIBNAME, luaopen_table},
        {LUA_COLIBNAME, luaopen_coroutine},
    };
    for (size_t i = 0; i < sizeof libraries / sizeof libraries[0]; i++) {
        luaL_requiref(L, libraries[i].name, libraries[i].func, 1);
        lua_pop(L, 1);
    }

    /* dofile/loadfile reach outside the game folder and warn() prints nothing.
     * xpcall is left out because its handler would run inside on_count(),
     * where hooks are off, so a loop there could never be stopped. */
    static const char *const removed[] = {"dofile", "loadfile", "warn", "xpcall"};
    for (size_t i = 0; i < sizeof removed / sizeof removed[0]; i++) {
        lua_pushnil(L);
        lua_setglobal(L, removed[i]);
    }
    lua_getglobal(L, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");     /* makes bytecode, which we never load */

    wrap_global(L, "load", l_load);
    wrap_global(L, "setmetatable", l_setmetatable);

    lua_getglobal(L, LUA_COLIBNAME);
    static const char *const creators[] = {"create", "wrap"};
    for (size_t i = 0; i < sizeof creators / sizeof creators[0]; i++) {
        lua_getfield(L, -1, creators[i]);
        lua_pushcclosure(L, l_new_coroutine, 1);
        lua_setfield(L, -2, creators[i]);
    }

    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, MODULES);

    lua_register(L, "require", l_require);
    lua_register(L, "background", l_background);
    lua_register(L, "clear", l_clear);
    lua_register(L, "rect", l_rect);
    lua_register(L, "button", l_button);
    lua_register(L, "button_pressed", l_button_pressed);
    lua_register(L, "log", l_log);
    lua_register(L, "play_sound", l_play_sound);
    lua_register(L, "play_music", l_play_music);
    lua_register(L, "stop_music", l_stop_music);

    static const char source[] = {
#include "object.inc"
    };
    if (luaL_loadbufferx(L, source, sizeof source, "@" OBJECT_FILE, "t") != LUA_OK)
        return lua_error(L);
    lua_pushcfunction(L, l_create);
    lua_pushcfunction(L, l_read);
    lua_pushcfunction(L, l_write);
    lua_pushcfunction(L, l_destroy);
    lua_pushcfunction(L, l_sprite);
    lua_pushcfunction(L, l_collider);
    lua_pushcfunction(L, l_next_collision);
    lua_call(L, 7, 2);
    lua_setfield(L, LUA_REGISTRYINDEX, "cartwheel.events");
    lua_setfield(L, LUA_REGISTRYINDEX, "cartwheel.tick");
    return 0;
}

static int run_entry(lua_State *L)
{
    load_game_file(L, "main");
    lua_call(L, 0, 0);
    if (!get_script(L)->core->object_count && lua_getglobal(L, "update") == LUA_TNIL
        && lua_getglobal(L, "draw") == LUA_TNIL)
        return luaL_error(L, "%s needs an update() or draw() function",
                          get_script(L)->compiled ? "main.ts" : "main.lua");
    return 0;
}

static int call_if_defined(lua_State *L, const char *name)
{
    if (lua_getglobal(L, name) != LUA_TNIL) lua_call(L, 0, 0);
    return 0;
}

static int run_update(lua_State *L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "cartwheel.tick");
    lua_call(L, 0, 0);
    return call_if_defined(L, "update");
}

static int run_events(lua_State *L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, "cartwheel.events");
    lua_call(L, 0, 0);
    return 0;
}

static int run_draw(lua_State *L) { return call_if_defined(L, "draw"); }

/* ---- CartScript ---- */

static FILE *open_game_file(const char *game_dir, const char *name)
{
    char path[CW_PATH_MAX + 32];
    snprintf(path, sizeof path, "%s/%s", game_dir, name);
    return fopen(path, "rb");
}

static bool game_file_exists(const char *game_dir, const char *name)
{
    FILE *file = open_game_file(game_dir, name);
    if (file) fclose(file);
    return file != NULL;
}

/* The compiler leaves its first error in a file: the .ts name, the line number,
 * then the message. True if there is one. */
static bool read_compile_error(const char *game_dir, CwError *error)
{
    FILE *file = open_game_file(game_dir, COMPILED_DIR "/error.txt");
    if (!file) return false;

    char text[sizeof error->file + sizeof error->message + 16];
    size_t size = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[size] = '\0';

    snprintf(error->message, sizeof error->message, "CartScript could not compile the game");
    char *line = strchr(text, '\n');
    char *message = line ? strchr(line + 1, '\n') : NULL;
    if (!message) return true;
    *line++ = *message++ = '\0';
    text[strcspn(text, "\r")] = '\0';
    size_t length = strlen(message);
    while (length > 0 && isspace((unsigned char)message[length - 1])) message[--length] = '\0';
    snprintf(error->file, sizeof error->file, "%.*s", (int)sizeof error->file - 1, text);
    if (length > 0)
        snprintf(error->message, sizeof error->message, "%.*s",
                 (int)sizeof error->message - 1, message);

    char *end;
    long number = strtol(line, &end, 10);   /* LONG_MAX if it is too big */
    if (end != line && (*end == '\0' || *end == '\r') && number > 0 && number < INT_MAX)
        error->line = (int)number;
    return true;
}

/* Decide between plain Lua and compiled CartScript. False if there is nothing
 * to run because of a compile error or a missing compile. */
static bool find_scripts(Script *s, CwError *error)
{
    if (read_compile_error(s->game_dir, error)) return false;

    bool has_source = game_file_exists(s->game_dir, "main.ts");
    if (!has_source && game_file_exists(s->game_dir, "main.lua")) return true;
    s->compiled = game_file_exists(s->game_dir, COMPILED_DIR "/main.lua");
    if (!has_source || s->compiled) return true;

    snprintf(error->file, sizeof error->file, "main.ts");
    snprintf(error->message, sizeof error->message,
             "This CartScript game has not been compiled yet. Run \"cartscript dev\" "
             "or \"cartscript build\" on the game folder.");
    return false;
}

/* ---- script.h ---- */

Script *script_open(CwCore *core, const char *game_dir, CwError *error)
{
    memset(error, 0, sizeof *error);
    Script *s = calloc(1, sizeof *s);
    if (s) {
        s->core = core;
        snprintf(s->game_dir, sizeof s->game_dir, "%s", game_dir);
        s->L = lua_newstate(limited_alloc, s);
    }
    if (!s || !s->L) {
        snprintf(error->message, sizeof error->message,
                 "not enough memory to start Lua");
        free(s);
        return NULL;
    }
    *(Script **)lua_getextraspace(s->L) = s;
    lua_sethook(s->L, on_count, LUA_MASKCOUNT, HOOK_INTERVAL);

    if (!find_scripts(s, error) || !run_protected(s, setup, error) || !run_protected(s, run_entry, error)) {
        script_close(s);
        return NULL;
    }
    return s;
}

bool script_update(Script *script, CwError *error)
{
    return run_protected(script, run_update, error);
}

bool script_events(Script *script, CwError *error)
{
    return run_protected(script, run_events, error);
}

bool script_draw(Script *script, CwError *error)
{
    return run_protected(script, run_draw, error);
}

void script_close(Script *script)
{
    if (!script) return;
    lua_close(script->L);
    free(script);
}
