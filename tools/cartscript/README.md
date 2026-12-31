# CartScript

A small, strict subset of TypeScript that compiles to the Lua that Cartwheel already runs. The Lua keeps the same line numbers, so errors on the pause screen point at your `.ts` file.

```
cd tools/cartscript
npm install                                      # once
cd ../..
node tools/cartscript/bin/cartscript.js dev games/starter_ts
```

- `dev <game>` compiles, starts `build/cartwheel`, and recompiles whenever you save.
- `build <game>` compiles once. Run it before building for the Wii.

Output goes to `<game>/.cartwheel/`. Don't edit or commit it. When copying a game to an SD card, include this folder, which some file managers hide.

Use `button("a")` while A is held and `buttonPressed("a")` for the first step only. Try `if (buttonPressed("a")) log("jump", this.object.x);` in a component update. Values print separated by spaces in the `dev` terminal.

## A game folder

`main.ts`, any other `.ts` files, `game.ini`, `assets/`, and a `tsconfig.json` that is only for your editor (copy it from `games/starter_ts/`, and correct its two paths if your game lives elsewhere). No `package.json` or `node_modules`.

[cartwheel.d.ts](cartwheel.d.ts) lists everything a game can call. There are no browser or Node features.

## The language

- **Components:** `class Player extends Component`, with fields first and methods after. Fields get fresh values for every `add()`, whose second argument can replace them: `thing.add(Player, { speed: 2 })`. A component can extend one other component and call `super.method()`.
- **Special methods:** `start`, `update`, `onCollide(other)` and `onDestroy`. Near misses such as `Update` are errors, and so are fields with these names.
- **Main file:** `export function update()` and `export function draw()` are optional once there are GameObjects.
- **Statements:** `let`, `const`, `if`, `while`, `for (let i = 0; i < n; i++)`, `for (const item of list)`, `break`, `continue`, functions and arrow functions.
- **Data:** numbers, strings, booleans, arrays, and `{ }` objects described by an `interface` or `type`.
- **Arrays** count from 0 and have `length`, `push`, `pop` and `removeAt(index)`. They cannot hold `undefined`, and `list[i] = x` only replaces an item that exists (use `push` to add one).
- **Files:** `import { Enemy } from "./enemy"`. Two files cannot import each other, but `import type { Enemy }` is always fine.

Everything else is an error that suggests what to write instead. `@ts-ignore` and similar comments are errors too, because the Lua is only right if the types are.

## Differences from TypeScript

- Conditions must be a boolean, or an object that may be `undefined`. Write `count > 0` rather than `count`, because Lua treats 0 and `""` as true.
- A function can call one declared further down the file, but only once the program has run past that declaration. Calling it sooner fails with "attempt to call a nil value".
- Reading past the end of an array gives `undefined`, although its type does not say so.
- `%` by zero is an error rather than `NaN`, and very large whole numbers (above 2^53) behave differently.
- `length` of a string counts bytes, so accented letters count as more than one.

## How it works

| File | Job |
|---|---|
| `src/check.js` | Allows only the supported syntax, and explains the rest |
| `src/emit.js` | Writes Lua, line for line |
| `src/build.js` | Type-checks a game folder and writes `.cartwheel/` |
| `tsconfig.base.json` | The type-checking options, shared with editors |

A failed compile writes `.cartwheel/error.txt` (file, line, message), which the engine shows on its pause screen. The few Lua helpers the output needs are at the top of `script/lua/object.lua`.

Run the tests with `npm test`.
