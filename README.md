# Cartwheel

A hobby engine for making small 2D games for retro consoles in beginner-friendly languages.

Write a game as a script, run it on your desktop, then run it on a real console. The Nintendo Wii comes first. More consoles and more scripting languages come later, and the SNES is the dream.

**Status:** planning. There is no engine code yet.

## What a game might look like

A first draft. The API is not final.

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

## Roadmap

- [ ] Desktop player: run a script, reload it on save, show errors on screen
- [ ] Run the same script in Dolphin, and decide between Luau and plain Lua
- [ ] Finish one small game on desktop and Wii
- [ ] Add a second scripting language (Ruby or Python)
- [ ] Add a second console (probably Dreamcast or PSP)
- [ ] Build the editor
- [ ] SNES

See [docs/architecture.md](docs/architecture.md) for the design and the reasons behind it.
