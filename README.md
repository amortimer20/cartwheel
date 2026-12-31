# Cartwheel

A hobby 2D game engine strictly for retro consoles, designed to be fun to hand-code in beginner-friendly, high-level languages.

Write a game as a script, iterate quickly in the desktop development player, then run it on a real console. The Nintendo Wii comes first. More consoles and scripting languages (Ruby, Python) come later, and the SNES is the dream.

**Status:** early. The desktop player runs Lua scripts with GameObjects, components, PNG sprites, rectangular colliders and basic audio. The same games also build for the Wii, which still needs testing on real hardware.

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
- The Wii profile plays up to 16 sounds at once, and a new one replaces the oldest. It allows 64 sound files and 16 music files per load. Loaded sounds can use 16 MiB in total, counted as 16-bit samples (about 3 minutes of 44.1 kHz mono), so use music for long recordings.
- For the Wii, use mono or stereo files with sample rates up to 144 kHz.
- Audio pauses on a script error and stops on reload.

### CartScript

Games can also be written in CartScript, a small, strict subset of TypeScript that compiles to the same Lua. It needs [Node.js](https://nodejs.org) on your PC, not on the console. See [tools/cartscript](tools/cartscript/README.md) and `games/starter_ts/`.

## Build and run

On Windows you need Visual Studio (C++ workload), CMake, Ninja and Git. In an "x64 Native Tools Command Prompt":

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\cartwheel.exe games\starter
ctest --test-dir build --output-on-failure
```

The first configure downloads raylib. Add `-DCARTWHEEL_DESKTOP=OFF` to build only the headless tests, without raylib.

In Lua, `button("a")` stays true while held. Use `if button_pressed("a") then log("jump", x) end` in `update()` to print once per press in the desktop terminal. CartScript calls this `buttonPressed("a")`.

| Virtual button | Keys |
|---|---|
| `left` `right` `up` `down` | Arrow keys or WASD |
| `a`, `b`, `start` | Z, X, Enter |
| (reload the game) | F5 or R |

Saving any `.lua`, `.png`, `.wav`, `.ogg` or `.ini` file in the game folder also restarts the game.

### Building & running on Wii

The Wii compiler runs in devkitPro's container, so you only need [Podman](https://podman.io) (on Windows, inside WSL2). From the repo folder:

```
podman run --rm -v "$PWD":/work -w /work docker.io/devkitpro/devkitppc:latest \
  bash -c "cmake --preset wii && cmake --build --preset wii"
```

This makes `build-wii/cartwheel_wii.dol` with the starter game built in. For another game inside the repo, add `-DCARTWHEEL_WII_GAME=/work/games/my-game` after `--preset wii`. Open the `.dol` in Dolphin, or copy it to an SD card as `apps/cartwheel/boot.dol` for the Homebrew Channel.

To read the game from the SD card instead, so you can change it without rebuilding, leave the game path empty:

```
podman run --rm -v "$PWD":/work -w /work docker.io/devkitpro/devkitppc:latest \
  bash -c "cmake --preset wii -B build-wii-sd -DCARTWHEEL_WII_GAME= && cmake --build build-wii-sd"
```

Copy `build-wii-sd/cartwheel_wii.dol` to `apps/cartwheel/boot.dol`, and the contents of the game folder to `apps/cartwheel/game/`.

| Virtual button | Wii Remote (sideways) | Classic Controller | GameCube |
|---|---|---|---|
| `left` `right` `up` `down` | D-pad | D-pad | D-pad or stick |
| `a`, `b`, `start` | 2, 1, + | a, b, + | A, B, Start |
| (reload the game) | - | - | Z |
| (exit) | HOME | HOME | L + R + Start |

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

See [docs/cartscript-cheatsheet.md](docs/cartscript-cheatsheet.md) for the CartScript quick reference, and [docs/architecture.md](docs/architecture.md) for the design, folder layout, and the reasons behind them.
