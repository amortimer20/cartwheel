# Cartwheel

A hobby 2D game engine strictly for retro consoles, designed to be fun to hand-code in beginner-friendly, high-level languages.

Write a game as a script, iterate quickly in the desktop development player, then run it on a real console. The Nintendo Wii comes first. More consoles and scripting languages (Ruby, Python) come later, and the SNES is the dream.

**Status:** early. The desktop player runs Lua scripts with GameObjects, components, PNG sprites, rectangular colliders and basic audio. The Wii port is still ahead.

## What a game might look like

A first draft. The API is not final.

Quick script style:

```lua
local x = 100

function update()
  if button("right") then x = x + 2 end
  if button("left")  then x = x - 2 end
end

function draw()
  clear("navy")
  rect(x, 100, 16, 16, "gold")
end
```

Unity-inspired GameObject and Component style:

```lua
local Player = component("Player")

function Player:start()
  self.speed = self.speed or 2
end

function Player:update()
  if button("right") then self.object.x = self.object.x + self.speed end
end

local p = object(100, 100)
p:add(Sprite, { image = "assets/player.png" })
p:add(Player, { speed = 3 })
```

The colon in `Player:update()` gives the function a `self` parameter, like `this` in C#. Each `p:add(Player, props)` creates an instance with its own fields. Retrieve it with `p:get(Player)`.

- `object(x, y, tag)` places the top-left corner at (x, y). Right and down are positive. The tag is optional. Set `p.active = false` to suspend updates, collisions and drawing.
- `p:add(Collider, { w = 16, h = 16 })` adds a rectangle with optional offsets `ox` and `oy`. Each overlapping step calls `Player:on_collide(other)`. Touching edges alone don't count.
- Components run `start()` once before their first `update()`. Additions during callbacks start next step. Global `update()` runs after component updates. Calling `p:destroy()` sets read-only `p.alive` to false immediately. Both sides finish the current collision. Properties remain readable through `on_destroy()`, which runs only for started components.
- `background("navy")` sets a persistent color behind sprites. Sprites draw by ascending `layer`, then creation order. Set `p:get(Sprite).visible = false` to hide one. Global `draw()` runs last, so `clear()` there covers sprites.
- The Wii profile allows 512 objects and 128 distinct PNG paths per load, each up to 1024×1024 pixels.

Audio works from anywhere in a script:

```lua
play_sound("assets/coin.wav")            -- WAV
play_music("assets/theme.ogg")           -- OGG or 16-bit WAV, loops
play_music("assets/victory.ogg", false)  -- plays once
stop_music()
```

- One music track plays at a time. `play_music` always starts from the beginning, so call it once rather than in every `update()`.
- The Wii profile plays up to 16 sounds at once, and a new one replaces the oldest. It allows 64 sound files and 16 music files per load.
- Audio pauses on a script error and stops on reload.

## Build and run

On Windows you need Visual Studio (C++ workload), CMake, Ninja and Git. In an "x64 Native Tools Command Prompt":

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\cartwheel.exe games\starter
ctest --test-dir build --output-on-failure
```

The first configure downloads raylib. Add `-DCARTWHEEL_DESKTOP=OFF` to build only the headless tests, without raylib.

| Virtual button | Keys |
|---|---|
| `left` `right` `up` `down` | Arrow keys or WASD |
| `a`, `b`, `start` | Z, X, Enter |
| (reload the game) | F5 or R |

Saving any `.lua`, `.png`, `.wav`, `.ogg` or `.ini` file in the game folder also restarts the game.

## Roadmap

- [x] Desktop dev player: run a Lua 5.4 script, reload on save, show errors on screen
- [x] GameObjects, Components, colliders and sprites
- [x] Basic audio
- [ ] Run the same game in Dolphin, then on a real Wii
- [ ] Finish one small game on desktop and Wii
- [ ] Add a second scripting language (Ruby or Python)
- [ ] Add a second console (probably Dreamcast or PSP)
- [ ] Build the editor
- [ ] SNES

See [docs/architecture.md](docs/architecture.md) for the design, folder layout, and the reasons behind them.
