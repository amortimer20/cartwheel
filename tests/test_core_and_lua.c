/* Headless tests: the real core, player and Lua adapter with a stub platform.
 *
 * usage: cartwheel_tests <starter game folder> <empty folder to write games in> */
#include <stdio.h>
#include <string.h>

#include "../platform/desktop/file_watch.h"
#include "../platform/platform.h"
#include "../player/player.h"

/* ---- Stub platform ---- */

static bool stub_held[CW_BUTTON_COUNT];
static int stub_polls, stub_presents;
static bool stub_showed_error;

void platform_poll_input(bool held[CW_BUTTON_COUNT])
{
    memcpy(held, stub_held, sizeof stub_held);
    stub_polls++;
}

void platform_present(const CwCore *core, const CwError *error)
{
    (void)core;
    stub_presents++;
    stub_showed_error = error != NULL;
}

/* ---- Helpers ---- */

#define STEP (1.0 / 60.0)
#define CHECK(condition) check((condition), #condition, __LINE__)

static int checks, failures;
static Player player;
static const char *starter_dir, *game_dir;

static void check(bool ok, const char *text, int line)
{
    checks++;
    if (ok) return;
    failures++;
    printf("  FAILED line %d: %s\n    last error: %s:%d: %s\n", line, text,
           player.error.file, player.error.line, player.error.message);
}

static void write_bytes(const char *name, const char *data, size_t size)
{
    char path[CW_PATH_MAX + 64];
    snprintf(path, sizeof path, "%s/%s", game_dir, name);
    FILE *file = fopen(path, "wb");
    if (!file || fwrite(data, 1, size, file) != size) {
        printf("could not write %s\n", path);
        failures++;
    }
    if (file) fclose(file);
}

static void write_file(const char *name, const char *text)
{
    write_bytes(name, text, strlen(text));
}

/* Save a new main.lua and reload, as the desktop player does. */
static void load(const char *script)
{
    write_file("main.lua", script);
    player_reload(&player);
}

static bool error_is(const char *file, int line, const char *message)
{
    return player.paused && strcmp(player.error.file, file) == 0
        && player.error.line == line && strstr(player.error.message, message);
}

static const CwDrawCommand *draw_at(int i)
{
    static const CwDrawCommand none = {.kind = (CwDrawKind)-1};
    return i < player.core.draw_count ? &player.core.draws[i] : &none;
}

/* A script whose top level checks itself with assert(). */
static void expect_script_passes(const char *script)
{
    load(script);
    CHECK(!player.paused);
}

static const char *const good_script =
    "function draw() clear('navy') rect(1, 2, 3, 4, 'gold') end";

/* ---- Tests ---- */

static void test_starter(void)
{
    static Player starter;
    memset(stub_held, 0, sizeof stub_held);
    player_init(&starter, starter_dir);
    CHECK(!starter.paused);
    CHECK(strcmp(starter.title, "Starter") == 0);
    CHECK(starter.core.width == 320 && starter.core.height == 240);

    player_frame(&starter, STEP);
    CHECK(!starter.paused && starter.core.draw_count == 2);
    CHECK(starter.core.draws[0].kind == CW_DRAW_CLEAR);
    CHECK(starter.core.draws[1].kind == CW_DRAW_RECT);
    int x = starter.core.draws[1].x, y = starter.core.draws[1].y;

    stub_held[CW_RIGHT] = stub_held[CW_DOWN] = true;
    for (int i = 0; i < 10; i++) player_frame(&starter, STEP);
    CHECK(starter.core.draws[1].x == x + 20 && starter.core.draws[1].y == y + 20);

    stub_held[CW_RIGHT] = stub_held[CW_DOWN] = false;
    stub_held[CW_LEFT] = stub_held[CW_UP] = true;
    for (int i = 0; i < 5; i++) player_frame(&starter, STEP);
    CHECK(starter.core.draws[1].x == x + 10 && starter.core.draws[1].y == y + 10);

    player_reload(&starter);
    memset(stub_held, 0, sizeof stub_held);
    player_frame(&starter, STEP);
    CHECK(starter.core.draws[1].x == x && starter.core.draws[1].y == y);
    player_shutdown(&starter);
}

static void test_core(void)
{
    static CwCore core;
    CwColor color;
    bool held;
    cw_reset(&core, cw_default_profile(), 320, 240);
    CHECK(core.profile->script_memory == 8 * 1024 * 1024);
    CHECK(cw_find_color(&core, "white", &color) && color.r == 255 && color.b == 255);
    CHECK(cw_find_color(&core, "purple", &color) && color.b == 190);  /* last in table */
    CHECK(!cw_find_color(&core, "goldd", &color) && strstr(core.error, "goldd")
          && strstr(core.error, "purple"));
    CHECK(!cw_button(&core, "jump", &held) && strstr(core.error, "start"));
    CHECK(!cw_clear(&core, "navy") && strstr(core.error, "inside draw()"));

    cw_begin_draw(&core);
    CHECK(cw_rect(&core, -0.5, 1.9, 1e30, 4, "red"));
    CHECK(core.draws[0].x == -1 && core.draws[0].y == 1 && core.draws[0].w == 32767);
    while (core.draw_count < core.profile->max_draw_commands) cw_clear(&core, "red");
    CHECK(!cw_clear(&core, "red") && strstr(core.error, "too many"));
}

static void test_timing(void)
{
    load("n = 0 function update() n = n + 1 end "
         "function draw() rect(n, 0, 1, 1, 'red') end");
    stub_polls = stub_presents = 0;
    player_frame(&player, STEP * 0.6);
    CHECK(stub_polls == 0 && stub_presents == 1);
    player_frame(&player, STEP * 0.6);
    CHECK(stub_polls == 1 && draw_at(0)->x == 1);
    player_frame(&player, 0);                     /* keeps the last picture */
    CHECK(stub_polls == 1 && draw_at(0)->x == 1);
    player_frame(&player, 100);                   /* a long stall is bounded */
    CHECK(stub_polls == 6 && draw_at(0)->x == 6);
    player_frame(&player, STEP);
    CHECK(stub_polls == 7);

    /* Exactly the most steps allowed: the leftover half step is kept. */
    player_reload(&player);
    stub_polls = 0;
    player_frame(&player, STEP * 5.5);
    CHECK(stub_polls == 5);
    player_frame(&player, STEP * 0.6);
    CHECK(stub_polls == 6);
}

static void test_errors_and_recovery(void)
{
    load("function draw()\n  clear('navy'\nend");
    CHECK(error_is("main.lua", 3, "expected"));
    player_frame(&player, STEP);
    CHECK(stub_showed_error);

    load(good_script);
    player_frame(&player, STEP);
    CHECK(!player.paused && !stub_showed_error && player.core.draw_count == 2);

    load("function update()\n  local t\n  t.x = 1\nend");
    CHECK(!player.paused);
    player_frame(&player, STEP);
    CHECK(error_is("main.lua", 3, "nil value"));
    stub_polls = 0;
    player_frame(&player, STEP);                  /* paused means no more steps */
    CHECK(stub_polls == 0);

    load("function draw()\n  clear('nvy')\nend");
    player_frame(&player, STEP);
    CHECK(error_is("main.lua", 2, "unknown color \"nvy\""));
    load("function update()\n\n button('jump')\nend");
    player_frame(&player, STEP);
    CHECK(error_is("main.lua", 3, "unknown button \"jump\""));
    load("function draw() rect(0/0, 1, 1, 1, 'red') end");
    player_frame(&player, STEP);
    CHECK(error_is("main.lua", 1, "not a normal number"));
    load("rect(1, 1, 1, 1, 'red')");
    CHECK(error_is("main.lua", 1, "inside draw()"));

    load("\nerror({})");
    CHECK(error_is("main.lua", 2, "table"));
    load("\nerror('plain', 0)");
    CHECK(error_is("main.lua", 2, "plain"));
    load("local x = 1");
    CHECK(player.paused && strstr(player.error.message, "needs an update()"));

    load(good_script);
    player_frame(&player, STEP);
    CHECK(!player.paused && player.core.draw_count == 2);
}

static void test_infinite_loops(void)
{
    static const char *const loops[] = {
        "while true do end",
        /* Scripts that try to catch the error and carry on. */
        "while true do pcall(function() while true do end end) end",
        "return pcall(function() while true do end end)",
        "while true do pcall(coroutine.wrap(function() while true do end end)) end",
        "local t <close> = setmetatable({}, {__close = function() while true do end end}) "
        "while true do end",
    };
    for (size_t i = 0; i < sizeof loops / sizeof loops[0]; i++) {
        char script[512];
        snprintf(script, sizeof script, "function update()\n%s\nend", loops[i]);
        load(script);
        CHECK(!player.paused);
        player_frame(&player, STEP);
        CHECK(error_is("main.lua", 2, "too long"));
    }
    load("while true do end");                    /* while loading, too */
    CHECK(error_is("main.lua", 1, "too long"));

    /* The limit is per call, so a busy but healthy script keeps running. */
    load("function update() for i = 1, 1000000 do end end " "function draw() end");
    for (int i = 0; i < 30; i++) player_frame(&player, STEP);
    CHECK(!player.paused);
}

/* Each coroutine counts its own instructions, so many short ones must still add
 * up. These loops do end, so a missing limit fails the test, not hangs it. */
static void test_coroutine_budget(void)
{
    static const char *const loops[] = {
        "for i = 1, 50000 do coroutine.wrap(work)() end",
        "for i = 1, 50000 do coroutine.resume(coroutine.create(work)) end",
        "for i = 1, 50000 do pcall(function() coroutine.wrap(work)() end) end",
        "coroutine.wrap(function() for i = 1, 50000 do coroutine.wrap(work)() end end)()",
    };
    for (size_t i = 0; i < sizeof loops / sizeof loops[0]; i++) {
        char script[512];
        snprintf(script, sizeof script,
                 "function work() for i = 1, 900 do end end function update()\n%s\nend",
                 loops[i]);
        load(script);
        CHECK(!player.paused);
        player_frame(&player, STEP);
        CHECK(error_is("main.lua", 2, "too long"));
    }

    /* A healthy number of coroutines every frame is fine, and they still work. */
    load("function update()\n"
         "  for i = 1, 1000 do\n"
         "    local next_value = coroutine.wrap(function(a) local b = coroutine.yield(a + 1) return b * 2 end)\n"
         "    assert(next_value(i) == i + 1 and next_value(i) == i * 2)\n"
         "  end\n"
         "  local ok, message = pcall(coroutine.create, 5)\n"
         "  assert(not ok and message:find('function expected'))\n"
         "end");
    for (int i = 0; i < 30; i++) player_frame(&player, STEP);
    CHECK(!player.paused);
}

static void test_memory_limit(void)
{
    load("t = {} function update() while true do t[#t + 1] = ('x'):rep(1000) .. #t end end");
    player_frame(&player, STEP);
    CHECK(player.paused && strstr(player.error.message, "8192 KB"));
    load("function update() local function f() return 1 + f() end f() end");
    player_frame(&player, STEP);
    CHECK(player.paused);
    /* Garbage is collected rather than counted against the limit. */
    load("function update() for i = 1, 100 do local s = ('x'):rep(1000000) .. i end end");
    player_frame(&player, STEP);
    CHECK(!player.paused);
}

static void test_sandbox(void)
{
    expect_script_passes(
        "for _, name in ipairs{'io', 'os', 'debug', 'package', 'dofile', 'loadfile', 'xpcall'} do\n"
        "  assert(_G[name] == nil, name)\n"
        "end\n"
        "assert(string.dump == nil)\n"
        "assert(math.floor(1.5) == 1 and table.concat{'a', 'b'} == 'ab')\n"
        "assert(load('return 1 + 1')() == 2)\n"
        "assert(load('return a', 'chunk', 'bt', {a = 5})() == 5)\n"
        "assert(load('\\27Lua', 'chunk', 'b') == nil)\n"
        "assert(getmetatable(setmetatable({}, {__index = {}})).__index)\n"
        "assert(not pcall(setmetatable, {}, {__gc = function() end}))\n"
        "function update() end");

    load("\x1bLua");
    CHECK(player.paused && strstr(player.error.message, "binary"));

    static const char bom[] = "\xEF\xBB\xBF" "function update() end";
    write_bytes("main.lua", bom, sizeof bom - 1);
    player_reload(&player);
    CHECK(!player.paused);
}

static void test_require(void)
{
    write_file("sub/thing.lua", "count = (count or 0) + 1 return {value = 42}");
    write_file("loop_a.lua", "require('loop_b')");
    write_file("loop_b.lua", "require('loop_a')");
    write_file("broken.lua", "\n\nlocal = 5");
    expect_script_passes(
        "local thing = require('sub.thing')\n"
        "assert(thing.value == 42 and require('sub.thing') == thing and count == 1)\n"
        "for _, name in ipairs{'../x', '..', 'sub/thing', 'C:x', '', 'a..b', '/etc/x', 'a\\0b'} do\n"
        "  local ok, message = pcall(require, name)\n"
        "  assert(not ok and message:find('bad module name'), name)\n"
        "end\n"
        "function update() end");
    load("require('loop_a')");
    CHECK(error_is("loop_a.lua", 1, "requires itself")
          || error_is("loop_b.lua", 1, "requires itself"));
    load("require('broken')");
    CHECK(error_is("broken.lua", 3, "expected"));
    load("\nrequire('missing')");
    CHECK(error_is("main.lua", 2, "missing.lua"));
}

static void test_settings(void)
{
    write_file("main.lua", good_script);
    write_file("game.ini", "; comment\r\n\r\ntitle = My Game \r\nwidth=256\r\nheight = 224\r\n");
    player_reload(&player);
    CHECK(!player.paused && strcmp(player.title, "My Game") == 0);
    CHECK(player.core.width == 256 && player.core.height == 224);

    write_file("game.ini", "title = x\nwidht = 5\n");
    player_reload(&player);
    CHECK(error_is("game.ini", 2, "unknown setting"));
    player_frame(&player, STEP);
    CHECK(stub_showed_error);
    write_file("game.ini", "width = 1920\n");
    player_reload(&player);
    CHECK(player.paused && strstr(player.error.message, "640x480"));
    write_file("game.ini", "");
    player_reload(&player);
    CHECK(!player.paused && player.core.width == 320);
}

static void test_file_watch(void)
{
    write_file("main.lua", good_script);
    uint64_t before = file_watch_signature(game_dir);
    CHECK(before != 0 && before == file_watch_signature(game_dir));
    write_file("main.lua", "-- changed");
    uint64_t after = file_watch_signature(game_dir);
    CHECK(after != before);
    write_file("sub/thing.lua", "-- changed too");
    CHECK(file_watch_signature(game_dir) != after);
}

static void test_many_reloads(void)
{
    for (int i = 0; i < 200; i++) {
        load(i % 2 ? good_script : "function update() error('x') end");
        player_frame(&player, STEP);
        if (player.paused != (i % 2 == 0)) break;
    }
    CHECK(!player.paused && player.core.draw_count == 2);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        printf("usage: cartwheel_tests <starter folder> <scratch folder>\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    starter_dir = argv[1];
    game_dir = argv[2];
    write_file("game.ini", "");
    write_file("main.lua", good_script);
    player_init(&player, game_dir);

    static const struct { const char *name; void (*run)(void); } tests[] = {
        {"starter game", test_starter},
        {"core", test_core},
        {"fixed-step timing", test_timing},
        {"errors and recovery", test_errors_and_recovery},
        {"infinite loops", test_infinite_loops},
        {"coroutine budget", test_coroutine_budget},
        {"memory limit", test_memory_limit},
        {"sandbox", test_sandbox},
        {"require", test_require},
        {"game.ini", test_settings},
        {"file watching", test_file_watch},
        {"many reloads", test_many_reloads},
    };
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        int before = failures;
        tests[i].run();
        printf("%s  %s\n", failures == before ? "ok  " : "FAIL", tests[i].name);
    }
    player_shutdown(&player);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
