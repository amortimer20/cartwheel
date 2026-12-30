# Cartwheel

Hobby retro-console game engine. Read `docs/architecture.md` before proposing design changes. Its decisions are settled unless there is new evidence or the developer reopens them.

## Who does what

- Agents write the engine, tools, build scripts and tests.
- The developer writes the games, shapes the scripting API and directs the work. They enjoy game scripting more than engine building, so get them to something scriptable quickly.
- They are new to Lua and Luau. Explain language features briefly as they come up.
- Leave writing the actual games to them unless asked. Tiny starter and test scripts are fine.

## Working style

- Work in small steps that end with something visible on screen.
- Keep the engine small and documented, since the developer maintains code they did not write.
- Ask before pushing. This repo is public.

## Next step

Nothing is built yet. Start with the desktop player: open a raylib window, run a Luau script, reload it on save, show errors on screen, and include a tiny starter script. Then run the Luau trial in Dolphin.

The development machine is Ubuntu under WSL2. CMake, the Wii toolchain and Dolphin were not installed when last checked. Dolphin should be installed on the Windows side.
