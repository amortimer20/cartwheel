// cartwheel.d.ts must keep describing the real engine, so compare it with the C and Lua.
import assert from "node:assert/strict";
import fs from "node:fs";
import { test } from "node:test";
import ts from "typescript";
import { compilerOptions } from "../src/build.js";
import { lua, squeezed } from "./helpers.js";

const read = name => fs.readFileSync(new URL(`../../../${name}`, import.meta.url), "utf8");
const types = read("tools/cartscript/cartwheel.d.ts");
const strings = text => [...text.matchAll(/"(\w+)"/g)].map(m => m[1]).sort();
const union = name => strings(new RegExp(`type ${name} =([^;]*);`).exec(types)[1]);

test("colors and buttons match core.c", () => {
  const core = read("core/core.c");
  const colors = strings(/color_names\[\] = \{([^}]*)\}/.exec(core)[1]);
  assert.ok(colors.length >= 20);
  assert.deepEqual(union("ColorName"), colors);
  assert.deepEqual(union("ButtonName"), strings(/button_names\[CW_BUTTON_COUNT\] = \{([^}]*)\}/.exec(core)[1]));
});

test("every engine function in lua_script.c is declared", () => {
  const camel = name => name.replace(/_(\w)/g, (_, c) => c.toUpperCase());
  const engine = [...read("script/lua/lua_script.c").matchAll(/lua_register\(L, "(\w+)"/g)]
    .map(m => m[1]).filter(name => name !== "require");
  const declared = [...types.matchAll(/^declare function (\w+)/gm)].map(m => m[1]);
  assert.deepEqual(declared.sort(), engine.map(camel).sort());
});

test("GameObject methods and lifecycle names match object.lua", () => {
  const object = read("script/lua/object.lua");
  for (const [, name] of object.matchAll(/^function methods:(\w+)/gm))
    assert.match(types, new RegExp(`^  ${name}[<(]`, "m"));
  for (const name of ["start", "update", "on_collide", "on_destroy"]) assert.match(object, new RegExp(`v:${name}\\(`));
  for (const name of ["__class", "__set", "__push", "__remove_at", "__str"]) assert.match(object, new RegExp(`^function ${name}\\(`, "m"));
});

test("cartwheel.d.ts has no type errors", () => {
  const file = new URL("../cartwheel.d.ts", import.meta.url);
  const name = "/cartwheel.d.ts", options = { ...compilerOptions, skipLibCheck: false };
  const host = { ...ts.createCompilerHost(options), fileExists: n => n === name, readFile: () => undefined,
    getSourceFile: (n, o) => n === name ? ts.createSourceFile(n, fs.readFileSync(file, "utf8"), o, true) : undefined };
  const program = ts.createProgram([name], options, host);
  assert.deepEqual(ts.getPreEmitDiagnostics(program).map(d => ts.flattenDiagnosticMessageText(d.messageText, "\n")), []);
});

test("the whole API compiles", () => {
  const output = lua(`
    const colors: ColorName[] = [${union("ColorName").map(c => `"${c}"`)}];
    const buttons: ButtonName[] = [${union("ButtonName").map(b => `"${b}"`)}];
    const o = new GameObject(1, 2, "tag");
    o.x = o.y; o.layer = 1; o.active = !o.active; o.tag = undefined;
    const s = o.add(Sprite, { image: "a.png", visible: false });
    s.image = "b.png"; s.visible = o.alive;
    const c = o.add(Collider, { w: 1, h: 1, ox: 1, oy: 1 });
    c.w = c.h; c.ox = c.oy;
    const found = o.get(Collider);
    if (found) found.w = 2;
    background("navy"); playSound("a.wav"); playMusic("a.ogg"); playMusic("a.ogg", false); stopMusic();
    log(); log("position", o.x, true, o, undefined);
    export function update() { if (buttonPressed("a")) log("A"); for (const b of buttons) if (button(b)) o.destroy(); }
    export function draw() { for (const c of colors) { clear(c); rect(0, 0, 1, 1, c); } }`);
  assert.match(output, /button_pressed\("a"\)/);
  assert.match(output, /log\(\)/);
  assert.doesNotMatch(output, /playSound|playMusic|stopMusic|new /);
});

test("every Math function compiles", () => {
  const names = [...types.matchAll(/^  (\w+)\((?:first|x|y)?[^)]*\): number;$/gm)].map(m => m[1]);
  assert.ok(names.length >= 12, names.join());
  for (const name of names) {
    const args = { random: "", atan2: "1, 2" }[name] ?? "1.5";
    assert.match(squeezed(`const x = Math.${name}(${args});`), /^local x = math\.\w+\(/);
  }
});
