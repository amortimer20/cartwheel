# Architecture

These are design decisions, not descriptions of working code. Nothing here has been built or tested yet.

## Goals

- Several build targets, starting with desktop and the Wii.
- Several scripting languages, approachable for beginners and young people.
- Fun to write games with. The games drive which engine features get built.

## Overview

```
  Luau    Ruby    Python        language adapters
    +-------+-------+
      Cartwheel game API        one small set of functions
            |
      C engine core
    +-------+-------+
  Desktop  Wii  Dreamcast...    console adapters
```

Each language and each console plugs in once. Every pairing still needs testing, and smaller consoles may not have room for every language. The SNES gets its own runtime.

## Stack

| Part | Choice |
|---|---|
| Engine core | C |
| First language | Luau, on trial. Plain Lua is the fallback |
| Desktop player | raylib |
| Wii | devkitPPC and libogc, tested in Dolphin, then on real hardware |
| Editor | Dear ImGui, as a separate program |

## Decisions

1. **The engine core is plain C.** The homebrew toolchains and most libraries we need support it directly. Luau and Dear ImGui are C++, so building them needs a C++ compiler, but the core reaches Luau only through its C interface.
2. **Consoles and languages are chosen at build time.** One scripting language per game.
3. **The console layer owns the game loop.** It calls the core and the scripts. The core never calls scripts, so a script error cannot unwind through engine code. Collisions and timers are queued as events.
4. **Sprites and tilemaps are the graphics model everywhere.** The Wii allows full-color images. SNES limits are an opt-in profile.
5. **Scripts use plain values and IDs, never engine pointers.** The engine checks everything scripts pass in. Luau's types are checked on the PC and not enforced while a game runs.
6. **The API is described in one file.** The first bindings are written by hand. A generator can come with the second language.
7. **The player is a separate process from the editor**, so a frozen game cannot take unsaved work with it.
8. **Script errors pause the game and show the file, line and message**, with a way to reload. Infinite loops are stopped.
9. **Fixed 60 Hz updates and versioned saves.**
10. **A standard virtual gamepad.** Extras such as the Wii pointer are optional. Layouts allow for TVs that crop the edges.
11. **Games are plain files in a folder**, so any code or art editor works.
12. **The SNES gets its own runtime.** Machine code or bytecode is undecided. Until then, support whole-number coordinates and give assets stable IDs.

## The Luau trial

Luau adds optional types, sandboxing and a hook for stopping infinite loops. Its source has some big-endian handling, but we know of nobody running it on a Wii. Bytecode compiled on a PC may also need its byte order handled, or scripts may need compiling on the console.

Keep Luau if, in Dolphin, it can:

- run a script that moves sprites
- survive a script error and restart without leaking memory
- stop an infinite loop
- do this in a reasonable amount of memory

Otherwise use plain Lua. Until this is settled, keep example scripts to features both share. Dolphin is not a reliable guide to speed, so measure that on a real Wii.

## Considered and dropped

- **Odin for the engine:** it has no PowerPC target, so reaching the Wii meant going through WebAssembly and generated C.
- **Existing Lua frameworks for the Wii:** none of those we found offers both multiple consoles and multiple languages in the way we want.
- **RmlUi, Clay and web-based editors:** more styling freedom, but Dear ImGui gets to a working map editor sooner.

## Not building yet

3D, a physics engine, a plugin marketplace, a built-in code or pixel-art editor, or any promise that Wii games will run on the SNES.
