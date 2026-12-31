/* Headless tests: the real core, player and Lua adapter with a stub platform.
 *
 * usage: cartwheel_tests <starter game folder> <empty folder to write games in> */
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define dup _dup
#define dup2 _dup2
#define close _close
#define fileno _fileno
#else
#include <unistd.h>
#endif

#include "../platform/desktop/file_watch.h"
#include "../platform/platform.h"
#include "../player/player.h"

/* ---- Stub platform ---- */

static bool stub_held[CW_BUTTON_COUNT];
static int stub_polls, stub_presents;
static bool stub_showed_error, stub_sprite_fails;

/* What the player sent to the audio hooks. */
static CwAudioCommand stub_audio[CW_AUDIO_CAPACITY];
static char stub_audio_path[CW_PATH_MAX];     /* of the newest sound or music */
static int stub_audio_count, stub_audio_updates, stub_audio_pauses, stub_audio_resets;
static bool stub_audio_fails;

static void clear_stub_audio(void)
{
    stub_audio_count = stub_audio_updates = stub_audio_pauses = stub_audio_resets = 0;
    stub_audio_path[0] = '\0';
}

bool platform_audio_update(const CwCore *core, const char *dir, CwError *error)
{
    (void)dir;
    stub_audio_updates++;
    for (int i = 0; i < core->audio_count; i++) {
        const CwAudioCommand *a = &core->audio[i];
        if (stub_audio_count < CW_AUDIO_CAPACITY) stub_audio[stub_audio_count++] = *a;
        if (a->kind != CW_AUDIO_STOP_MUSIC)
            strcpy(stub_audio_path, a->kind == CW_AUDIO_PLAY_SOUND
                   ? core->sounds[a->asset_id] : core->music[a->asset_id]);
    }
    if (stub_audio_fails) snprintf(error->message, sizeof error->message, "Cannot play it");
    return !stub_audio_fails;
}

void platform_audio_pause(void) { stub_audio_pauses++; }
void platform_audio_reset(void) { stub_audio_resets++; }

void platform_unload_sprites(void) {}

bool platform_prepare_sprites(const CwCore *core, const char *dir, CwError *error)
{
    (void)dir;
    if (stub_sprite_fails && core->sprite_count) {
        snprintf(error->message, sizeof error->message, "Cannot load %s", core->sprites[0]);
        return false;
    }
    return true;
}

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
static const char *starter_dir, *game_dir, *suite_dir;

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

static void remove_file(const char *name)
{
    char path[CW_PATH_MAX + 64];
    snprintf(path, sizeof path, "%s/%s", game_dir, name);
    remove(path);
}

/* Return the scratch game to plain Lua. */
static void remove_cartscript(void)
{
    remove_file("main.ts");
    remove_file(".cartwheel/main.lua");
    remove_file(".cartwheel/error.txt");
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
    player_frame(&starter, STEP);
    CHECK(!starter.paused && !strcmp(starter.title, "Starter"));
    CwColor navy;
    CHECK(cw_find_color(&starter.core, "navy", &navy));
    CHECK(starter.core.draw_count == 3 && starter.core.draws[0].kind == CW_DRAW_CLEAR);
    CHECK(!memcmp(&starter.core.draws[0].color, &navy, sizeof navy));
    CHECK(starter.core.draws[1].kind == CW_DRAW_SPRITE);
    CHECK(!strcmp(starter.core.sprites[starter.core.draws[2].sprite_id], "assets/player.png"));
    clear_stub_audio();
    stub_held[CW_RIGHT] = true;
    for (int i = 0; i < 24; i++) player_frame(&starter, STEP);
    CHECK(starter.core.draw_count == 3 && starter.core.draws[2].x == 200);
    CHECK(stub_audio_count == 0);
    player_frame(&starter, STEP);
    CHECK(stub_audio_count == 1 && stub_audio[0].kind == CW_AUDIO_PLAY_SOUND);
    CHECK(!strcmp(stub_audio_path, "assets/coin.wav"));
    CHECK(!starter.paused && starter.core.draw_count == 2 && starter.core.draws[1].x == 202);
    stub_held[CW_RIGHT] = false;
    player_reload(&starter);
    player_frame(&starter, STEP);
    CHECK(starter.core.draw_count == 3 && starter.core.draws[2].x == 152);
    player_shutdown(&starter);
}

static void tap(Player *p, CwButton key)
{
    stub_held[key] = true;
    player_frame(p, STEP);
    stub_held[key] = false;
    player_frame(p, STEP);
}

static void test_wii_suite(void)
{
    static Player suite;
    player_init(&suite, suite_dir);
    for (int i = 0; i < 120; i++) player_frame(&suite, STEP);
    CHECK(!suite.paused && suite.core.sprite_count == 2);
    tap(&suite, CW_RIGHT);
    clear_stub_audio();
    tap(&suite, CW_A);
    CHECK(stub_audio_count == 20 && !strcmp(stub_audio_path, "assets/blip.wav"));
    tap(&suite, CW_B);
    CHECK(stub_audio_count == 21 && stub_audio[20].kind == CW_AUDIO_PLAY_MUSIC
          && !stub_audio[20].loop);
    tap(&suite, CW_B);
    CHECK(stub_audio_count == 22 && stub_audio[21].loop);
    tap(&suite, CW_START);
    CHECK(stub_audio_count == 23 && stub_audio[22].kind == CW_AUDIO_STOP_MUSIC);
    tap(&suite, CW_RIGHT);
    tap(&suite, CW_A);
    CHECK(suite.paused && strstr(suite.error.message, "Deliberate suite error"));
    player_reload(&suite);
    tap(&suite, CW_LEFT);
    tap(&suite, CW_B);
    CHECK(suite.paused && strstr(suite.error.message, "too long"));
    player_reload(&suite);
    player_frame(&suite, STEP);
    CHECK(!suite.paused && !stub_showed_error && suite.core.sprite_count == 2);
    player_shutdown(&suite);
}

static void test_log(void)
{
    char path[CW_PATH_MAX + 64], line[1100];
    snprintf(path, sizeof path, "%s/log.txt", game_dir);
    FILE *file = fopen(path, "w+");
    CHECK(file != NULL);
    if (!file) return;
    int saved = dup(fileno(stdout));
    CHECK(saved >= 0);
    if (saved >= 0) {
        CHECK(dup2(fileno(file), fileno(stdout)) >= 0);
        load("log() log('value',3.0,2.5,nil,true,false,object(),"
             "setmetatable({}, {__tostring=function() error('called') end})) "
             "log(string.rep('x',1025)) log(string.rep('y',1024))");
        int restored = dup2(saved, fileno(stdout));
        close(saved);
        CHECK(restored >= 0 && !player.paused);
        rewind(file);
        CHECK(fgets(line, sizeof line, file) && !strcmp(line, "\n"));
        CHECK(fgets(line, sizeof line, file) &&
              !strcmp(line, "value 3 2.5 nil true false table table\n"));
        CHECK(fgets(line, sizeof line, file) && strspn(line, "x") == 1021 &&
              !strcmp(line + 1021, "...\n"));
        CHECK(fgets(line, sizeof line, file) && strspn(line, "y") == 1024 &&
              !strcmp(line + 1024, "\n"));
    }
    fclose(file);
    remove_file("log.txt");
}

static void test_button_pressed(void)
{
    memset(stub_held, 0, sizeof stub_held);
    load("local step=0 function update() step=step+1 "
         "local pressed=step==1 or step==4 "
         "assert(button_pressed('a')==pressed and button_pressed('a')==pressed) "
         "assert(button('a')==(step~=3) and not button_pressed('b')) end");
    stub_held[CW_A] = true;
    player_frame(&player, STEP);
    CHECK(!player.paused && cw_core_button_pressed(&player.core, CW_A));
    player_frame(&player, STEP);
    CHECK(!player.paused && !cw_core_button_pressed(&player.core, CW_A));
    stub_held[CW_A] = false;
    player_frame(&player, STEP);
    stub_held[CW_A] = true;
    player_frame(&player, STEP);
    CHECK(!player.paused && cw_core_button_pressed(&player.core, CW_A));
    player_frame(&player, STEP);
    player_reload(&player);
    player_frame(&player, STEP);
    CHECK(!player.paused && cw_core_button_pressed(&player.core, CW_A));
    stub_held[CW_A] = false;
    load("button_pressed('jump')");
    CHECK(error_is("main.lua", 1, "unknown button \"jump\""));
}

/* Keep exercising the original quick-script starter alongside the sprite game. */
static void test_quick_script(void)
{
    static Player starter;
    memset(stub_held, 0, sizeof stub_held);
    write_file("game.ini", "title = Starter");
    write_file("main.lua",
        "local x,y = 152,112 function update() "
        "if button('right') then x=x+2 end if button('left') then x=x-2 end "
        "if button('down') then y=y+2 end if button('up') then y=y-2 end end "
        "function draw() clear('navy') rect(x,y,16,16,'gold') end");
    player_init(&starter, game_dir);
    write_file("game.ini", "");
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

static void test_objects(void)
{
    static CwCore c;
    CwProfile profile = *cw_default_profile();
    profile.max_objects = 2;
    profile.max_sprites = 1;
    cw_reset(&c, &profile, 320, 240);
    CwId a = cw_object_create(&c, 0, 0), b = cw_object_create(&c, 3, 0);
    CHECK(a && b && a != b && !cw_object_get(&c, 0));
    CHECK(cw_sprite_register(&c, "a.png") == 0);
    CHECK(cw_sprite_register(&c, "a.png") == 0 && cw_sprite_register(&c, "b.png") < 0);
    CwObject *first = cw_object_get(&c, a), *second = cw_object_get(&c, b);
    first->w = first->h = second->w = second->h = 3;
    CwId left, right;
    cw_test_overlaps(&c);
    CHECK(!cw_next_collision(&c, &left, &right));
    first->ox = 1;
    cw_test_overlaps(&c);
    CHECK(cw_next_collision(&c, &left, &right) && left == a && right == b);
    CHECK(!cw_next_collision(&c, &left, &right));
    second->active = false;
    cw_test_overlaps(&c);
    CHECK(!cw_next_collision(&c, &left, &right));
    second->active = true;
    cw_test_overlaps(&c);
    CHECK(cw_object_destroy(&c, a) && !cw_object_get(&c, a));
    CHECK(!cw_object_create(&c, 1, 1) && !cw_next_collision(&c, &left, &right));
    cw_core_flush_destroyed(&c);
    CwId fresh = cw_object_create(&c, 4, 5);
    CHECK(fresh && fresh != a && cw_object_get(&c, fresh) == first);
    CHECK(!cw_object_get(&c, a) && !cw_object_destroy(&c, a) && cw_object_get(&c, fresh));
    CHECK(first->w == 0 && first->active && first->sprite_id == -1);

    load("local o=object() o.add(Sprite)");
    CHECK(error_is("main.lua", 1, "did you mean ':'"));
    load("local o=object() o.get(Sprite)");
    CHECK(error_is("main.lua", 1, "did you mean ':'"));
    load("local o=object() o.destroy()");
    CHECK(error_is("main.lua", 1, "did you mean ':'"));
    load("object():add(Sprite)");
    CHECK(error_is("main.lua", 1, "Sprite.image"));
    load("object():add(Collider,{h=1})");
    CHECK(error_is("main.lua", 1, "Collider.w"));
    load("object():add(Collider,{w=1,h='bad'})");
    CHECK(error_is("main.lua", 1, "Collider.h"));
    load("local o=object() o.x='abc'");
    CHECK(error_is("main.lua", 1, "GameObject.x"));
    load("local o=object() o.alive=false");
    CHECK(error_is("main.lua", 1, "read-only"));
    load("for i=1,513 do object() end");
    CHECK(error_is("main.lua", 1, "too many objects"));
    load("object():add(Sprite,{image='../outside.png'})");
    CHECK(player.paused && strstr(player.error.message, "relative PNG"));
    load("object():add(Collider,{w=0,h=1})");
    CHECK(player.paused && strstr(player.error.message, "positive"));
    load("local a=object() local s=a:add(Sprite,{image='a.png'}) "
         "a:destroy() function update() if n then object() s.visible=false end n=true end");
    player_frame(&player, STEP);
    CHECK(!player.paused && player.core.object_count == 0);
    player_frame(&player, STEP);
    CHECK(error_is("main.lua", 1, "destroyed"));

    load("local function make(x,l) local o=object(x,2) o.layer=l "
         "local s=o:add(Sprite,{image='a.png'}) assert(o:get(Sprite)==s and s.visible) "
         "return o end "
         "local old=make(1,0) make(2,0) make(3,-1) make(4,1).active=false "
         "make(5,1):get(Sprite).visible=false old:destroy() "
         "function update() if n then make(6,0) end n=true end "
         "function draw() rect(9,0,1,1,'red') end");
    player_frame(&player, STEP);
    CHECK(!player.paused && player.core.draw_count == 3 && player.core.sprite_count == 1);
    player_frame(&player, STEP);
    CHECK(draw_at(0)->x == 3 && draw_at(1)->x == 2 && draw_at(2)->x == 6);
    CHECK(draw_at(3)->kind == CW_DRAW_RECT && draw_at(3)->x == 9);
}

static void test_callbacks(void)
{
    load("local C=component('C') local log='' "
         "local function mark(s) log=log..s end "
         "function C:start() mark('s'..self.name) end "
         "function C:update() mark('u'..self.name) end "
         "function C:on_collide(other) mark(self.name..other.tag) "
         "if other.tag=='b' then other:destroy() "
         "assert(not other.alive and other.x==1) end end "
         "function C:on_destroy() mark('d'..self.name) end "
         "for _,name in ipairs{'a','b','c'} do local o=object(1,2,name) "
         "local col=o:add(Collider,{w=2,h=3}) col.ox=1 assert(o:get(Collider).ox==1) "
         "local v=o:add(C,{name=name}) assert(o:get(C)==v) end "
         "function update() mark('g') end "
         "function draw() assert(log=='sasbscuaubucgabbaaccadb',log) end");
    player_frame(&player, STEP);
    CHECK(!player.paused && player.core.object_count == 2);

    load("local B,E=component('Bullet'),component('Enemy') "
         "local b,e=object(3,4,'bullet'),object(3,4) b.layer=7 assert(b.alive) "
         "b:add(Collider,{w=1,h=1}) e:add(Collider,{w=1,h=1}) "
         "function B:on_collide() self.object:destroy() end "
         "function E:on_collide(o) assert(not o.alive and o.tag=='bullet' and o.x==3) hit=true end "
         "function B:on_destroy() local o=self.object "
         "assert(hit and o.y==4 and o.layer==7 and o.active and not o.alive) done=true end "
         "b:add(B) e:add(E) function draw() assert(done and not b.alive) "
         "assert(not pcall(function() return b.x end)) end");
    player_frame(&player, STEP);
    CHECK(!player.paused && player.core.object_count == 1);

    load("local C=component('C') function C:on_destroy() error('never started') end "
         "local a=object() a:add(C) a:destroy()");
    player_frame(&player, STEP);
    CHECK(!player.paused && player.core.object_count == 0);

    load("local C=component('C') local a,b=object(),object() "
         "function C:update() self.object:destroy() end "
         "function C:on_destroy() if self.object==a then b:destroy() end end "
         "a:add(C) b:add(C) b.active=false");
    player_frame(&player, STEP);
    CHECK(!player.paused && player.core.object_count == 0);

    load("local C=component('C') local n=0 "
         "function C:start() n=n+1 end function C:update() assert(n==1) end "
         "function update() if n==0 and not added then added=true object():add(C) end end "
         "function draw() rect(n,0,1,1,'red') end");
    player_frame(&player, STEP);
    CHECK(!player.paused && draw_at(0)->x == 0);
    player_frame(&player, STEP * 2);
    CHECK(!player.paused && draw_at(0)->x == 1);
    load("local C=component('C') function C:update() while true do end end object():add(C)");
    player_frame(&player, STEP);
    CHECK(error_is("main.lua", 1, "too long"));
}

static void test_object_edges(void)
{
    load("local o,C=object(),component('Counter') local starts,ticks,frame=0,0,0 "
         "function C:start() starts=starts+1 end function C:update() ticks=ticks+1 end "
         "o:add(C) function update() frame=frame+1 o.active=frame~=1 end "
         "function draw() rect(starts,ticks,1,1,'red') end");
    player_frame(&player, STEP);
    player_frame(&player, STEP);
    CHECK(!player.paused && draw_at(0)->x == 1 && draw_at(0)->y == 1);
    player_frame(&player, STEP);
    CHECK(!player.paused && draw_at(0)->x == 1 && draw_at(0)->y == 2);

    load("local o,C=object(),component('C') o:add(C) o:add(C)");
    CHECK(error_is("main.lua", 1, "component already attached"));
    expect_script_passes(
        "local o=object(7,8) for _,v in ipairs{0/0,1/0} do "
        "local ok,msg=pcall(object,v,0) assert(not ok and msg:find('finite number')) "
        "ok,msg=pcall(function() o.x=v end) "
        "assert(not ok and msg:find('finite number') and o.x==7) end");
    CHECK(player.core.object_count == 1);

    static CwCore c;
    CwProfile profile = *cw_default_profile();
    profile.max_objects = 1;
    cw_reset(&c, &profile, 320, 240);
    CwId stale[256];
    bool isolated = true;
    for (int i = 0; i < 256 && isolated; i++) {
        CwId id = cw_object_create(&c, i, 0);
        for (int j = 0; j < i; j++)
            if (cw_object_read(&c, stale[j]) || cw_object_destroy(&c, stale[j])) isolated = false;
        stale[i] = id;
        isolated = isolated && cw_object_get(&c, id) && cw_object_destroy(&c, id);
        cw_core_flush_destroyed(&c);
    }
    CHECK(isolated);
}

static void test_sprite_failure(void)
{
    load("object():add(Sprite,{image='missing.png'})");
    clear_stub_audio();
    stub_sprite_fails = true;
    player_frame(&player, STEP);
    stub_sprite_fails = false;
    player_frame(&player, STEP);
    CHECK(player.paused && stub_showed_error && strstr(player.error.message, "missing.png"));
    CHECK(stub_audio_pauses == 1 && stub_audio_updates == 0);
    player_reload(&player);
    player_frame(&player, STEP);
    CHECK(!player.paused && !stub_showed_error && !player.error.message[0]);
    CHECK(player.core.sprite_count == 1 && player.core.draw_count > 0);
}

static void test_audio_core(void)
{
    static CwCore c;
    CwProfile profile = *cw_default_profile();
    CHECK(profile.max_voices == 16 && profile.max_sounds > 0 && profile.max_music > 0);
    CHECK(profile.max_sound_bytes == 16 * 1024 * 1024);
    profile.max_sounds = 2;
    profile.max_music = 1;
    cw_reset(&c, &profile, 320, 240);

    CHECK(cw_play_sound(&c, "a.wav") && cw_play_sound(&c, "b.wav") && cw_play_sound(&c, "a.wav"));
    CHECK(c.sound_count == 2 && c.audio_count == 3);
    CHECK(c.audio[1].asset_id == 1 && c.audio[2].asset_id == 0);
    CHECK(!cw_play_sound(&c, "c.wav") && strstr(c.error, "sound files (limit 2)"));
    CHECK(cw_play_music(&c, "a.ogg", false) && cw_play_music(&c, "a.ogg", true));
    CHECK(!cw_play_music(&c, "b.wav", true) && strstr(c.error, "music files (limit 1)"));
    CHECK(cw_stop_music(&c) && c.audio_count == 6 && c.music_count == 1);
    CHECK(c.audio[3].kind == CW_AUDIO_PLAY_MUSIC && !c.audio[3].loop && c.audio[4].loop);
    CHECK(c.audio[5].kind == CW_AUDIO_STOP_MUSIC);

    static const char *const bad[] = {
        "", ".wav", "/a.wav", "../a.wav", "sub/../a.wav", "C:/a.wav", "sub\\a.wav",
        "sub//a.wav", "a.png", "a.mp3", "a",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(!cw_play_sound(&c, bad[i]) && strstr(c.error, "relative WAV path"));
        CHECK(!cw_play_music(&c, bad[i], true) && strstr(c.error, "relative OGG or WAV path"));
    }
    CHECK(!cw_play_sound(&c, "a.ogg"));           /* effects are WAV only */
    char longest[CW_PATH_MAX + 1];
    memset(longest, 'a', sizeof longest);
    strcpy(longest + CW_PATH_MAX - 4, ".wav");
    CHECK(!cw_play_sound(&c, longest));
    CHECK(c.audio_count == 6);

    while (c.audio_count < CW_AUDIO_CAPACITY) cw_stop_music(&c);
    CHECK(!cw_play_sound(&c, "a.wav") && strstr(c.error, "in one frame"));
    CHECK(!cw_stop_music(&c) && c.audio_count == CW_AUDIO_CAPACITY);

    /* A call rejected by a full queue must not use up a file slot. */
    cw_reset(&c, &profile, 320, 240);
    CHECK(cw_play_sound(&c, "a.wav"));
    while (c.audio_count < CW_AUDIO_CAPACITY) cw_stop_music(&c);
    CHECK(!cw_play_sound(&c, "new.wav") && strstr(c.error, "in one frame"));
    CHECK(!cw_play_music(&c, "new.ogg", true) && strstr(c.error, "in one frame"));
    CHECK(c.sound_count == 1 && c.music_count == 0 && c.audio_count == CW_AUDIO_CAPACITY);
    cw_clear_audio(&c);
    CHECK(cw_play_sound(&c, "b.wav") && cw_play_music(&c, "b.ogg", true));
    cw_clear_audio(&c);
    CHECK(c.audio_count == 0 && c.sound_count == 2 && cw_play_sound(&c, "a.wav"));
    cw_reset(&c, &profile, 320, 240);
    CHECK(c.audio_count == 0 && c.sound_count == 0 && c.music_count == 0);
}

static void test_audio_scripts(void)
{
    /* Commands from loading, update() and draw() arrive in order, once. */
    load("play_music('assets/theme.ogg') "
         "function update() if not n then n=1 play_sound('a.wav') "
         "play_music('b.wav',false) play_music('b.wav',true) play_music('b.wav',nil) end end "
         "function draw() if n==1 then n=2 stop_music() end end");
    clear_stub_audio();
    player_frame(&player, STEP);
    CHECK(!player.paused && stub_audio_count == 6 && player.core.audio_count == 0);
    CHECK(stub_audio[0].kind == CW_AUDIO_PLAY_MUSIC && stub_audio[0].loop);
    CHECK(stub_audio[1].kind == CW_AUDIO_PLAY_SOUND);
    CHECK(stub_audio[2].kind == CW_AUDIO_PLAY_MUSIC && !stub_audio[2].loop);
    CHECK(stub_audio[3].loop && stub_audio[4].loop && !strcmp(stub_audio_path, "b.wav"));
    CHECK(stub_audio[5].kind == CW_AUDIO_STOP_MUSIC);
    player_frame(&player, STEP);
    player_frame(&player, 0);                     /* no step, but music still streams */
    CHECK(stub_audio_count == 6 && stub_audio_updates == 3 && stub_audio_pauses == 0);

    static const struct { const char *call, *message; } bad[] = {
        {"play_sound()", "play_sound() expected a file name in quotes"},
        {"play_sound(5)", "but got number"},
        {"play_sound({})", "but got table"},
        {"play_sound('a\\0.wav')", "zero byte"},
        {"play_sound('coin.mp3')", "expected a relative WAV path like assets/coin.wav, but got \"coin.mp3\""},
        {"play_sound('../coin.wav')", "relative WAV path"},
        {"play_music()", "play_music() expected a file name in quotes"},
        {"play_music('/theme.ogg')", "relative OGG or WAV path"},
        {"play_music('a.ogg', 1)", "expected true or false for loop, but got number"},
        {"play_music('a.ogg', 'yes')", "but got string"},
        {"for i=1,65 do play_sound(i..'.wav') end", "sound files (limit 64)"},
        {"for i=1,17 do play_music(i..'.ogg') end", "music files (limit 16)"},
        {"while true do stop_music() end", "in one frame"},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char script[256];
        snprintf(script, sizeof script, "function update()\n%s\nend", bad[i].call);
        load(script);
        clear_stub_audio();
        player_frame(&player, STEP);
        CHECK(error_is("main.lua", 2, bad[i].message));
        CHECK(stub_audio_pauses == 1 && stub_audio_updates == 0);
    }
}

static void test_audio_pause_and_reset(void)
{
    /* An error pauses once, and nothing queued before it is played. */
    load("function update() play_sound('a.wav') error('oops') end");
    clear_stub_audio();
    player_frame(&player, STEP);
    player_frame(&player, STEP);
    CHECK(error_is("main.lua", 1, "oops"));
    CHECK(stub_audio_pauses == 1 && stub_audio_updates == 0 && stub_audio_resets == 0);

    load(good_script);
    CHECK(stub_audio_resets == 1 && stub_audio_pauses == 1);
    CHECK(player.core.audio_count == 0 && player.core.sound_count == 0);
    player_frame(&player, STEP);
    CHECK(!player.paused && stub_audio_updates == 1 && stub_audio_count == 0);

    clear_stub_audio();                           /* failing to load pauses, too */
    load("play_music('a.ogg') error('oops')");
    CHECK(player.paused && stub_audio_resets == 1 && stub_audio_pauses == 1);

    load("play_sound('missing.wav') function update() end");
    clear_stub_audio();
    stub_audio_fails = true;
    player_frame(&player, STEP);
    stub_audio_fails = false;
    CHECK(player.paused && strstr(player.error.message, "Cannot play"));
    CHECK(stub_audio_pauses == 1 && stub_showed_error);

    CHECK(player.core.audio_count == 0);
    player_reload(&player);
    player_frame(&player, STEP);
    CHECK(!player.paused && !stub_showed_error && !player.error.message[0]);
    CHECK(stub_audio_updates == 2 && stub_audio_count == 2);

    static Player other;
    player_init(&other, game_dir);
    clear_stub_audio();
    player_shutdown(&other);
    CHECK(stub_audio_resets == 1);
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
    load("function update() return string.gsub('x','x',update) end");
    player_frame(&player, STEP);
    CHECK(player.paused && stub_showed_error && strstr(player.error.message, "C stack overflow"));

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

/* These write what tools/cartscript would, so they need no Node. */
static void load_compiled(const char *script)
{
    write_file(".cartwheel/main.lua", script);
    player_reload(&player);
}

static void test_cartscript_loading(void)
{
    /* A plain main.lua wins over leftover output, until there is a main.ts. */
    write_file("main.lua", "function update() end function draw() rect(1,0,1,1,'red') end");
    load_compiled("function update() end function draw() rect(2,0,1,1,'red') end");
    player_frame(&player, STEP);
    CHECK(!player.paused && draw_at(0)->x == 1);
    write_file("main.ts", "");
    player_reload(&player);
    player_frame(&player, STEP);
    CHECK(!player.paused && draw_at(0)->x == 2);

    /* On an SD card there may be only the output. */
    remove_file("main.lua");
    remove_file("main.ts");
    player_reload(&player);
    player_frame(&player, STEP);
    CHECK(!player.paused && draw_at(0)->x == 2);

    write_file("main.ts", "");
    remove_file(".cartwheel/main.lua");
    player_reload(&player);
    CHECK(error_is("main.ts", 0, "cartscript dev") && strstr(player.error.message, "cartscript build"));
    load_compiled("local x = 1");
    CHECK(player.paused && strstr(player.error.message, "main.ts needs an update()"));

    /* Errors name the .ts file, with the line from the Lua. */
    load_compiled("\n\nerror('oops')");
    CHECK(error_is("main.ts", 3, "oops"));
    load_compiled("\nlocal = 5");
    CHECK(error_is("main.ts", 2, "expected"));
    load_compiled("function update()\n\n\n  rect(1, 1, 1, 1, 'red')\nend");
    player_frame(&player, STEP);
    CHECK(error_is("main.ts", 4, "inside draw()"));
    load_compiled("function update()\n while true do end\nend");
    player_frame(&player, STEP);
    CHECK(error_is("main.ts", 2, "too long"));

    write_file(".cartwheel/sub/helper.lua",
               "local function fail()\n  error('deep')\nend\nreturn { fail = fail, value = 7 }");
    load_compiled("local helper = require('sub.helper')\nassert(helper.value == 7)\nhelper.fail()");
    CHECK(error_is("sub/helper.ts", 2, "deep"));
    load_compiled("\nrequire('thing')");
    CHECK(error_is("main.ts", 2, "could not open"));
    remove_cartscript();
}

static void test_cartscript_compile_error(void)
{
    write_file("main.lua", good_script);
    write_file("main.ts", "");
    load_compiled(good_script);
    CHECK(!player.paused);

    uint64_t before = file_watch_signature(game_dir);
    write_file(".cartwheel/error.txt", "enemies/slime.ts\n12\nuse '===' instead of '=='\n");
    CHECK(file_watch_signature(game_dir) != before);
    player_reload(&player);
    CHECK(error_is("enemies/slime.ts", 12, "use '===' instead of '=='"));
    CHECK(player.error.message[strlen(player.error.message) - 1] == '\'');
    player_frame(&player, STEP);
    CHECK(stub_showed_error);

    write_file(".cartwheel/error.txt", "main.ts\r\n3\r\nfirst\r\nsecond\r\n");
    player_reload(&player);
    CHECK(error_is("main.ts", 3, "first\r\nsecond"));
    write_file(".cartwheel/error.txt", "");
    player_reload(&player);
    CHECK(player.paused && strstr(player.error.message, "could not compile"));

    static const char *const bad_lines[] = {"-4", "0", "x", "", "7x", "2147483648", "99999999999999999999"};
    for (size_t i = 0; i < sizeof bad_lines / sizeof bad_lines[0]; i++) {
        char bad[64];
        snprintf(bad, sizeof bad, "main.ts\n%s\noops\n", bad_lines[i]);
        write_file(".cartwheel/error.txt", bad);
        player_reload(&player);
        CHECK(error_is("main.ts", 0, "oops"));
    }
    write_file(".cartwheel/error.txt", "main.ts\n3\n \n");
    player_reload(&player);
    CHECK(error_is("main.ts", 3, "could not compile"));

    char text[2048] = "main.ts\n1\n";
    memset(text + strlen(text), 'x', 1500);
    write_file(".cartwheel/error.txt", text);
    player_reload(&player);
    CHECK(error_is("main.ts", 1, "xxx")
          && strlen(player.error.message) == sizeof player.error.message - 1);

    remove_file(".cartwheel/error.txt");
    CHECK(file_watch_signature(game_dir) == before);
    player_reload(&player);
    CHECK(!player.paused);
    before = file_watch_signature(game_dir);
    write_file(".cartwheel/main.lua", "-- recompiled");
    CHECK(file_watch_signature(game_dir) != before);
    remove_cartscript();
}

static void test_cartscript_runtime(void)
{
    expect_script_passes(
        "local Enemy = __class('Enemy', Component)\n"
        "function Enemy.__init(self) self.hits = {} self.hp = 3 self.x0 = self.object.x end\n"
        "function Enemy:hurt() self.hp = self.hp - 1 return self.hp end\n"
        "local Boss = __class('Boss', Enemy)\n"
        "function Boss.__init(self) Enemy.__init(self) self.hp = 10 end\n"
        "local Bare = __class('Bare', Component)\n"
        "local o, p = object(5, 0), object(6, 0)\n"
        "local a, b = o:add(Enemy), p:add(Enemy, { hp = 8 })\n"
        "assert(a.hp == 3 and b.hp == 8 and a.x0 == 5 and b.x0 == 6)\n"
        "assert(a.hits ~= b.hits and a.object == o and b.object == p)\n"
        "local c = o:add(Boss)\n"
        "assert(c.hp == 10 and c.hits ~= a.hits and c:hurt() == 9 and a.hp == 3)\n"
        "assert(o:get(Boss) == c and o:get(Enemy) == a and p:get(Boss) == nil)\n"
        "assert(o:add(Bare).object == o)");
    expect_script_passes(
        "local list = {}\n"
        "__push(list, 'a') __push(list, 'b') __push(list, 'c')\n"
        "assert(__remove_at(list, 0) == 'a' and #list == 2 and list[1] == 'b')\n"
        "for _, i in ipairs{-1, 2, 0.5} do assert(not pcall(__remove_at, list, i)) end\n"
        "assert(not pcall(__push, list, nil) and #list == 2)\n"
        "assert(__str(3.0) == '3' and __str(6 / 2) == '3' and __str(0.5) == '0.5')\n"
        "assert(__str(-0.0) == '0' and __str(true) == 'true' and __str('x') == 'x')\n"
        "assert(__str(1e300) == '1e+300' and __str(1/0) == 'inf')\n"
        "function update() end");
    expect_script_passes(
        "local list = {'a', 'b'}\n"
        "__set(list, 0, 'c') __set(list, 1.0, 'd')\n"
        "assert(list[1] == 'c' and list[2] == 'd' and #list == 2)\n"
        "for _, i in ipairs{-1, 2, 7, 0.5, 1/0, 0/0} do\n"
        "  assert(not pcall(__set, list, i, 'x'))\n"
        "end\n"
        "assert(not pcall(__set, list, 0, nil) and not pcall(__set, {}, 0, 'x'))\n"
        "local n = 0 for _ in pairs(list) do n = n + 1 end\n"
        "assert(n == 2 and list[1] == 'c' and list[2] == 'd')\n"
        "function update() end");
    load("local list = {1}\n__set(list, -1, 5)");
    CHECK(error_is("main.lua", 2, "cannot set item -1: the array has 1 items"));
    load("local list = {1}\n\n__set(list, 1, 5)");
    CHECK(error_is("main.lua", 3, "Use push() to add one"));

    /* A component's name must not look like a field of its instances. */
    expect_script_passes(
        "local A = __class('A', Component)\n"
        "local B = __class('B', A)\n"
        "local P = component('P')\n"
        "local o = object()\n"
        "assert(o:add(A).name == nil and o:add(B).name == nil and o:add(P).name == nil)\n"
        "assert(object():add(A, { name = 'x' }).name == 'x')");
    load("local A, o = __class('Enemy', Component), object()\no:add(A) o:add(A)");
    CHECK(error_is("main.lua", 2, "component already attached: Enemy"));
    load("local list = {}\n__remove_at(list, 0)");
    CHECK(error_is("main.lua", 2, "the array has 0 items"));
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
    write_file("sub/art.png", "a");
    after = file_watch_signature(game_dir);
    write_file("sub/art.png", "ab");
    CHECK(file_watch_signature(game_dir) != after);
    static const char *const audio[] = {"sub/sound.wav", "sub/song.ogg"};
    for (size_t i = 0; i < sizeof audio / sizeof audio[0]; i++) {
        write_file(audio[i], "a");
        after = file_watch_signature(game_dir);
        write_file(audio[i], "ab");
        CHECK(file_watch_signature(game_dir) != after);
    }
    after = file_watch_signature(game_dir);
    write_file("sub/notes.txt", "ignored");
    CHECK(file_watch_signature(game_dir) == after);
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
    if (argc != 4) {
        printf("usage: cartwheel_tests <starter folder> <scratch folder> <suite folder>\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    starter_dir = argv[1];
    game_dir = argv[2];
    suite_dir = argv[3];
    remove_cartscript();         /* in case an earlier run stopped halfway */
    write_file("game.ini", "");
    write_file("main.lua", good_script);
    player_init(&player, game_dir);

    static const struct { const char *name; void (*run)(void); } tests[] = {
        {"starter game", test_starter},
        {"Wii suite", test_wii_suite},
        {"quick script", test_quick_script},
        {"log", test_log},
        {"button_pressed", test_button_pressed},
        {"objects", test_objects},
        {"callbacks", test_callbacks},
        {"object edges", test_object_edges},
        {"sprite failure", test_sprite_failure},
        {"core", test_core},
        {"audio core", test_audio_core},
        {"audio scripts", test_audio_scripts},
        {"audio pause and reset", test_audio_pause_and_reset},
        {"fixed-step timing", test_timing},
        {"errors and recovery", test_errors_and_recovery},
        {"infinite loops", test_infinite_loops},
        {"coroutine budget", test_coroutine_budget},
        {"memory limit", test_memory_limit},
        {"sandbox", test_sandbox},
        {"require", test_require},
        {"CartScript loading", test_cartscript_loading},
        {"CartScript compile errors", test_cartscript_compile_error},
        {"CartScript runtime", test_cartscript_runtime},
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
