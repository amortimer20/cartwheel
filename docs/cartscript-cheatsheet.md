# CartScript Cheatsheet

Quick reference for writing Cartwheel games in **CartScript** (strict TypeScript subset compiled to Lua 5.4).

---

## Commands

```powershell
# Run desktop player with hot reload on save (from repo root)
node tools\cartscript\bin\cartscript.js dev games\my-game

# Compile once (required before building for Wii)
node tools\cartscript\bin\cartscript.js build games\my-game

# Build Wii .dol with your game embedded (in WSL2 / Podman)
podman run --rm --network=none -v "$PWD":/work -w /work docker.io/devkitpro/devkitppc:latest \
  bash -c "cmake --preset wii -B build-wii-game -DCARTWHEEL_WII_GAME=/work/games/my-game && cmake --build build-wii-game"
```

### New game folder layout
```text
games/my-game/
  game.ini          # title, width (320), height (240), profile (wii)
  tsconfig.json     # copy from games/starter_ts/ (for VS Code IntelliSense)
  main.ts           # entry point
  assets/           # .png, .wav, .ogg
```
*(No `package.json` or `node_modules`. `.cartwheel/` is auto-generated—don't edit or commit it, but include it when copying to a Wii SD card.)*

---

## GameObjects & Components

Coordinates start at **top-left `(0, 0)`** (`+x` right, `+y` down). Screen defaults to **`320x240`** at **60 Hz**.

```ts
background("navy");

class Player extends Component {
  speed = 2;                     // fields MUST come before methods

  start() {
    log("Player ready!");
  }

  update() {
    const p = this.object;
    if (button("left"))  p.x -= this.speed;
    if (button("right")) p.x += this.speed;
    if (button("up"))    p.y -= this.speed;
    if (button("down"))  p.y += this.speed;

    if (buttonPressed("a")) {
      log("Action at", p.x, p.y);
    }
  }

  onCollide(other: GameObject) {
    if (other.tag === "coin") {
      playSound("assets/coin.wav");
      other.destroy();
    }
  }

  onDestroy() {
    log("Goodbye from", this.object.x, this.object.y);
  }
}

const p = new GameObject(152, 112, "player");
p.add(Sprite, { image: "assets/player.png" });
p.add(Collider, { w: 16, h: 16 });
p.add(Player, { speed: 3 });     // overrides default field value
```

### `GameObject`
| Member | Meaning |
|---|---|
| `new GameObject(x?, y?, tag?)` | Create object at top-left `(x, y)` with optional string tag |
| `obj.x`, `obj.y` | Position (top-left corner) |
| `obj.layer` | Draw order (integer, `0` default; higher draws on top) |
| `obj.active` | `false` pauses updates, collisions, and drawing |
| `obj.tag` | Optional string tag (`string \| undefined`) |
| `obj.alive` | Read-only boolean; becomes `false` immediately on `destroy()` |
| `obj.add(Sprite, { image, visible? })` | Attach PNG sprite |
| `obj.add(Collider, { w, h, ox?, oy? })` | Attach AABB collider (offset `ox`, `oy` from top-left) |
| `obj.add(MyComp, { ...props })` | Attach custom component (overrides field defaults) |
| `obj.get(Comp)` | Returns attached component of exact class, or `undefined` |
| `obj.destroy()` | Marks object dead; freed at end of step |

### `Component` lifecycle
| Method | When it runs |
|---|---|
| `start()` | Once, before first `update()` |
| `update()` | 60 times/sec |
| `onCollide(other: GameObject)` | Every step overlapping another `Collider` (both sides notified) |
| `onDestroy()` | When destroyed (only if `start()` ran; `this.object` still readable) |

- Single-level inheritance works: `class Boss extends Enemy` + `super.update()`.
- Optional global hooks in `main.ts`: `export function update()` (runs after components) and `export function draw()` (runs after sprites, for HUD/rects).

---

## Global API

### Input
```ts
button("left" | "right" | "up" | "down" | "a" | "b" | "start"): boolean         // held
buttonPressed("left" | "right" | "up" | "down" | "a" | "b" | "start"): boolean  // first step only
```

### Drawing
```ts
background(color)                 // persistent background behind sprites (call anywhere)
clear(color)                      // fill screen (ONLY inside draw() — covers sprites!)
rect(x, y, w, h, color)           // filled rectangle (ONLY inside draw())
```

**Colors (`ColorName`):**
`black` · `white` · `gray` · `darkgray` · `lightgray` · `navy` · `blue` · `skyblue` · `cyan` · `green` · `darkgreen` · `lime` · `red` · `maroon` · `orange` · `gold` · `yellow` · `brown` · `pink` · `purple`

### Audio
```ts
playSound("assets/coin.wav")            // WAV (up to 16 simultaneous voices)
playMusic("assets/theme.ogg")           // OGG or 16-bit WAV, loops by default
playMusic("assets/win.ogg", false)      // plays once
stopMusic()
```

### Debugging
```ts
log("hp:", hp, "pos:", p.x, p.y)        // prints to dev terminal & Dolphin OSReport
```
*(No `console.log`—use `log()`.)*

---

## Language Essentials

### Arrays (0-indexed, dense)
```ts
const items: number[] = [10, 20, 30];
items.length;           // 3
items[0] = 99;          // only replaces existing indices (0 .. length-1)
items.push(40);         // append
const last = items.pop();
const removed = items.removeAt(1);
for (const x of items) { ... }
```

### Math
`Math.PI`, `abs`, `atan2(y, x)`, `ceil`, `cos`, `floor`, `max`, `min`, `random()`, `round`, `sin`, `sqrt`, `tan`

### Modules
```ts
// enemy.ts
export class Enemy extends Component { ... }

// main.ts
import { Enemy } from "./enemy";
import type { Stats } from "./types";   // circular type imports are allowed
```

### Supported vs. Banned
- **Supported:** `let`, `const`, `if`/`else`, `while`, `for`, `for..of`, `break`, `continue`, functions, arrow functions, `+=`/`-=`/`*=`/`/=`/`++`/`--`, `===`/`!==`, `&&`/`||`/`!`, `%`, `**`, template strings `` `Score: ${s}` ``, default params, object literals, data `interface`/`type`.
- **Banned (compile error):** `var`, `==`/`!=`, `any`, `null` (use `undefined`), `async`/`await`, `Promise`, `switch`, `?:` ternary, `?.`, `??`, `as`, `!`, `enum`, generics, destructuring, `@ts-ignore`, package imports, circular runtime imports.
- **Conditions must be boolean** (or `object | undefined`): write `if (hp > 0)`, not `if (hp)`.

---

## Controls & Wii Profile Limits

| Action | Desktop | Wii Remote (sideways) | Classic | GameCube |
|---|---|---|---|---|
| D-pad | Arrows / WASD | D-pad | D-pad | D-pad / Stick |
| `a` / `b` / `start` | `Z` / `X` / `Enter` | `2` / `1` / `+` | `A` / `B` / `+` | `A` / `B` / `Start` |
| Reload | `R` or `F5` (or save file) | `-` | `-` | `Z` |
| Exit | Close window | `HOME` | `HOME` | `L + R + Start` |

**Wii Profile Limits (enforced on desktop too):**
512 objects · 128 PNGs (max 1024×1024, 16 MiB total) · 64 WAVs (16 MiB decoded, ≤144 kHz mono/stereo, 16 voices) · 16 music files · 8 MiB Lua memory.
