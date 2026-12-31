# Architecture

These are design decisions, not descriptions of working code. The desktop player and Wii port (validated in Dolphin) both support quick scripts, GameObjects, components, colliders, sprites, and basic audio. Real Wii hardware testing is still pending.

## Goals

- Strictly for retro consoles, starting with the Nintendo Wii. Not trying to compete with mainstream engines.
- Desktop is a fast development and testing player, not a release target.
- Several approachable, high-level scripting languages (Lua first; Ruby and Python later).
- Fun to hand-code games with, inspired by Unity's GameObject and Component workflow. Games drive which engine features get built.

## Overview

```
  Lua     Ruby    Python        script adapters (script/)
    +-------+-------+
         player/                shared frame order, reload, error screen
            |
      core/cartwheel.h          one small C API
            |
          core/                 C engine core (objects, events, profiles)
            |
  Desktop  Wii  Dreamcast...    platform adapters (platform/)
```

Each language and each console plugs in once. Every pairing still needs testing, and smaller consoles may not have room for every language. The SNES gets its own runtime.

## Stack

| Part | Choice |
|---|---|
| Engine core | Plain C (C11) |
| First language | Plain Lua 5.4 (vendored in `third_party/lua/`) |
| Desktop player | raylib (fetched by CMake, desktop-only) |
| Wii | devkitPPC and libogc, tested in Dolphin, then on real hardware |
| Editor | Dear ImGui, as a separate program (later) |

## Repository layout

Folders are created only as they gain content.

```
cartwheel/
  CMakeLists.txt
  core/                C engine: objects, collision, timers, events, assets, profiles
    cartwheel.h        the public C API
  player/              shared frame sequence, pause-on-error, hot reload
  platform/
    platform.h         contract every console must implement
    desktop/           raylib window, input, audio, file watching
    wii/               libogc equivalent
  script/
    script.h           contract every language must implement
    lua/               C bindings + embedded object.lua (GameObject/Component)
  games/
    starter/           game.ini, main.lua, assets/
  tests/               headless core and script tests (with a stub platform)
  third_party/
    lua/               pinned Lua 5.4 source
  docs/
```

`tools/` (offline asset converters) and `editor/` (standalone Dear ImGui editor) will be added later when needed. Real games live in their own folders or repos and run via `cartwheel path/to/game`.

## Decisions

1. **The engine core and runtime are plain C.** Homebrew toolchains and Lua 5.4 are pure C, avoiding C++ toolchain friction on retro consoles. Only the future Dear ImGui editor needs C++.
2. **Consoles and languages are chosen at build time.** One scripting language per game.
3. **The platform owns the loop; `player/` sequences core and scripts.** `core/` includes no platform or Lua headers and never calls scripts, so a script error cannot unwind through engine code. Collisions and timers are queued as events.
4. **Sprites and tilemaps are the graphics model everywhere.** The Wii allows full-color images. SNES limits are an opt-in profile.
5. **Scripts use plain values and generation-checked IDs, never engine pointers.** IDs pack a pool slot and a generation number so using a destroyed object gives a clear error instead of corrupting a reused slot.
6. **The API is described in `core/cartwheel.h`.** The first bindings are written by hand. A generator can come with the second language.
7. **Unity-style GameObjects and Components, split cleanly across C and script.**
   - **C core** owns fixed-size pools of flat object records (position, active flag, built-in `Sprite` and `Collider` data), overlap tests, timers, events, audio, and resource limits.
   - **Script layer** (`script/lua/object.lua`) wraps object IDs in `GameObject` tables and runs developer-written components (`start`, `update`, `on_collide`, `on_destroy`). Position lives only in C (exposed via getters/setters) so there is no second copy to sync.
   - Plain global `update()` and `draw()` also work for quick prototypes.
   - Deferred until a game needs them: parent/child transform hierarchies, `late_update`, scene files, multiple colliders per object, and a general ECS.
8. **Frame order.** Each fixed 60 Hz step in `player/` runs:
   1. Platform polls input.
   2. Core begins step (input snapshot, timers).
   3. Script runs `start` for new objects, then `update`.
   4. Core advances animations, tests overlaps, and queues events.
   5. Script drains queued events (`on_collide`, timer callbacks).
   6. Core frees destroyed objects (destruction is deferred to this safe point).
   7. Core draws objects, then script `draw()` adds HUD/text; platform presents.
   Uses a bounded catch-up accumulator so game speed is decoupled from display refresh.
9. **Fixed virtual resolution and target profiles.** Each game declares a fixed resolution (default `320x240`, integer-scaled and letterboxed on desktop) and a target profile in `game.ini`. Profiles live in `core/` so the desktop player enforces console limits (max objects, Lua memory, texture size, simultaneous sounds) from day one.
10. **Basic audio.** `play_sound(name)`, `play_music(name, loop)`, and `stop_music()` with bounded simultaneous voices (WAV for effects, OGG for music). Audio pauses on script error and stops on reload.
11. **Script errors pause the game and show file, line, and message.** Saving a script triggers a fresh-state hot reload: close the Lua VM, reset objects/timers/events/audio, keep the window open and save files untouched, and re-run the entry script. File watching uses modification times (reliable on Windows/WSL).
12. **Lua 5.4 safety.** Load only safe standard libraries (no `dofile`/`loadfile`), accept source text only (avoids bytecode endianness issues), scope `require` to the game folder, cap memory with a custom allocator, and stop infinite loops with an instruction-count hook plus a stopped flag. Lua counts per coroutine, so creating one also costs a share of the budget (about 10,000 per script call at most).
13. **The player is a separate process from the editor**, so a frozen game cannot take unsaved work with it.
14. **Versioned saves and a standard virtual gamepad.** Extras such as the Wii pointer are optional. Layouts allow for TVs that crop the edges.
15. **Games are plain files in a folder**, so any code or art editor works. Offline asset converters will be added when console-specific formats require them.
16. **The SNES gets its own runtime.** Machine code or bytecode is undecided. Until then, support whole-number coordinates and give assets stable IDs.

## Lua on Wii validation

Once the desktop player works, validate the Wii port in Dolphin (and then on real hardware):

- run a script that moves sprites and plays audio
- survive syntax errors, runtime errors, and repeated reloads without leaking memory
- stop an infinite loop cleanly
- measure memory usage and frame-time stability on real hardware

## Considered and dropped

- **Luau:** C++17 dependency and big-endian PowerPC risks outweigh optional typing for a retro-only hobby engine. Plain Lua 5.4 is pure C and compiles everywhere. Internal type analysis may be explored as optional desktop tooling later.
- **Odin for the engine:** no PowerPC target, so reaching the Wii meant going through WebAssembly and generated C.
- **Existing Lua frameworks for the Wii:** none of those we found offers both multiple consoles and multiple languages in the way we want.
- **RmlUi, Clay and web-based editors:** more styling freedom, but Dear ImGui gets to a working map editor sooner.

## Not building yet

3D, a physics engine, transform hierarchies, a general ECS, a plugin marketplace, a built-in code or pixel-art editor, desktop game releases, or any promise that Wii games will run on the SNES.
