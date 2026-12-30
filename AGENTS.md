# Cartwheel

Hobby retro-console game engine. Read `docs/architecture.md` before proposing design changes. Its decisions are settled unless there is new evidence or the developer reopens them.

## Who does what

- Agents write the engine, tools, build scripts and tests.
- The developer writes the games, shapes the scripting API and directs the work. They enjoy game scripting more than engine building, so get them to something scriptable quickly.
- They are new to Lua, and familiar with Unity's GameObject/Component style. Explain Lua features briefly as they come up (comparing with Unity/C# where helpful).
- Leave writing the actual games to them unless asked. Tiny starter and test scripts are fine.

## Working style

- Work in small steps that end with something visible on screen.
- Keep the engine small and documented, since the developer maintains code they did not write.
- Respect architectural boundaries: `core/` includes no platform or Lua headers and never calls scripts; desktop features must stay within retro console constraints.
- Ask before pushing. This repo is public.

## Next step

The desktop dev player works (see README for building and testing). `GameObject`/Component support, sprites and audio are in place. Next, validate on Wii in Dolphin.

This checkout is on Windows (`C:\Users\agm20\Workspace\cartwheel`), also accessible from WSL2. Build tools (CMake, C compiler, devkitPPC, Dolphin) need to be checked/installed before building.
