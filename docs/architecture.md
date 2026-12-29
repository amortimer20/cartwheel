# Architecture

These are design decisions, not descriptions of working code. The Odin-to-Wii route is untested.

## Overview

```
      Odin desktop tools: editor, command line, asset converter
                              |
                 Game project (Lua, PNG, maps)
                +-------------+-------------+
      Desktop, Wii, similar            SNES (later)
      Lua + Odin core                  compiled scripts
      thin console layer               its own small runtime
```

## Decisions

1. **Odin reaches the Wii through C.** Odin has no PowerPC target, so the core is compiled to WebAssembly, translated to C with [w2c2](https://github.com/turbolent/w2c2), then built with devkitPPC and libogc. Desktop builds are native Odin.
2. **The console layer owns the game loop.** It calls the core and the scripts. The core never calls scripts, so a Lua error cannot unwind through translated code. Collisions and timers are queued as events.
3. **Drawing uses simple calls with plain numbers and IDs**, such as `draw_sprite(id, x, y)`. This avoids byte-order bugs on the big-endian Wii. All calls leave the core from one place, so this can change later.
4. **Sprites and tilemaps are the graphics model everywhere.** The Wii allows full-color images. SNES limits are an opt-in profile.
5. **Lua comes first, with one language per game.** The API is described in one file. Lua bindings are written by hand until a second language justifies a generator.
6. **The editor runs games in a separate process**, so a frozen game cannot take unsaved work with it.
7. **Fixed 60 Hz updates and versioned saves.**
8. **A standard virtual gamepad.** Extras such as the Wii pointer are optional. Layouts allow for TVs that crop the edges.
9. **The SNES gets its own runtime.** Machine code or bytecode is undecided. Until then, support whole-number coordinates and give assets stable IDs.

## The Wii experiment

Time limit: two weekends. Develop in Dolphin, but judge speed on real hardware. It passes if a Wii can:

- run Lua that moves 256 sprites through the Odin core at 60 fps
- show a script error, then restart without leaking memory
- do this without hand-editing generated C, with rebuilds under about 10 seconds

If it fails, consider Nim for the console core or starting with the 3DS. Neither has been tested.

## Not building yet

3D, a physics engine, a plugin marketplace, a built-in code or pixel-art editor, or any promise that Wii games will run on the SNES.
