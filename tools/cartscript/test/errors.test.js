import assert from "node:assert/strict";
import { test } from "node:test";
import { errors, fails, lua } from "./helpers.js";

/** Each entry is [CartScript, pattern] or [CartScript, pattern, line]. */
function table(name, entries, setup = "") {
  test(name, () => {
    for (const [source, pattern, line] of entries) fails(setup + source, pattern, line);
  });
}

table("banned syntax", [
  ["\nvar x = 1;", /'let' or 'const' instead of 'var'/, 2],
  ["const x = 1 == 1;", /use '===' instead of '=='/],
  ["const x = 1 != 1;", /use '!==' instead of '!='/],
  ["let x: any = 1;", /'any' turns off type checking/],
  ["let x: unknown = 1;", /'unknown' is not supported/],
  ["let x = null;", /'null' is not supported. Use 'undefined'/],
  ["async function f() {}", /'async' is not supported/],
  ["const f = async () => {};", /'async' is not supported/],
  ["function f() { await g(); }", /await/],
  ["let p: Promise<number>;", /'Promise' is not supported/],
  ["Promise.resolve();", /'Promise' is not supported/],
  ["Component.prototype;", /'prototype' is not supported/],
  ["eval(\"1\");", /'eval' is not supported/],
  ["const o = { a: 1 }; delete o.a;", /'delete' is not supported/],
  ["for (const k in { a: 1 }) {}", /'for..in' is not supported/],
  ["function f() { return arguments; }", /'arguments' is not supported/],
  ["function* f() {}", /generator/],
  ["switch (1) {}", /'switch'/],
  ["do {} while (true);", /'do..while'/],
  ["const x = true ? 1 : 2;", /not supported. Use 'if'/],
  ["try {} catch {}", /'try'/],
  ["throw 1;", /'throw'/],
  ["enum E { A }", /enums/],
  ["const x = 1 as number;", /'as' is not supported/],
  ["new GameObject().get(Sprite)!.visible = false;", /'!' after a value/],
  ["const x = new GameObject()?.x;", /'\?\.' is not supported/],
  ["const x = 1 ?? 2;", /'\?\?' is not supported/],
  ["const { x } = { x: 1 };", /unpacking/],
  ["const x = [...[1]];", /'\.\.\.' is not supported/],
  ["function f(...x: number[]) {}", /'\.\.\.' is not supported/],
  ["const x = typeof 1;", /'typeof'/],
  ["const x = 1 & 2;", /'&' is not supported/],
  ["const x = /a/;", /regular expressions/],
  ["const f = function () {};", /arrow function/],
  ["const o = { f() {} };", /hold only data/],
  ["const o = { f: () => 1 };", /hold only data/],
  ["interface I { f(): void }", /hold only data/],
  ["interface I { f: () => void }", /hold only data/],
  ["function f<T>(x: T) {}", /generic/],
  ["globalThis.x;", /'globalThis'/],
  ["const caf\u00e9 = 1;", /English letters/],
  ["const _cw_x = 1;", /reserved for the engine/],
  ["const _ENV = 1;", /'_ENV' is reserved/],
  ["function f(_ENV: number) {}", /'_ENV' is reserved/],
  ["for (const _ of [1]) {}", /'_' is reserved/],
  ["const f = () => { const undefined = 1; };", /'undefined' cannot be used as a name/],
  ["function f(undefined: number) {}", /'undefined' cannot be used as a name/],
  ["const x = ;", /Expression expected/],
]);

table("components", [
  ["class A {}", /must extend Component/],
  ["class A extends Sprite {}", /./],
  ["class A extends Component { a() {} b = 1; }", /fields before methods/],
  ["class A extends Component { constructor() { super(); } }", /constructors are not supported/],
  ["class A extends Component { static x = 1; }", /'static'/],
  ["class A extends Component { get x() { return 1; } }", /getters/],
  ["class A extends Component { x: number; }", /give the field 'x' a starting value/],
  ["class A extends Component { x!: number; }", /'!:' is not supported/],
  ["class A extends Component { object = 1; }", /already the GameObject/],
  ["class A extends Component { end() {} }", /reserved word in Lua/],
  ["class A extends Component { start = () => {}; }", /'start' must be a method, not a field. Write it like: start\(\) \{/],
  ["class A extends Component { update = 1; }", /'update' must be a method/],
  ["class A extends Component { onCollide?: number; }", /'onCollide' must be a method.*onCollide\(other: GameObject\)/],
  ["class A extends Component { onDestroy = () => {}; }", /'onDestroy' must be a method/],
  ["class A extends Component { on_collide = 1; }", /'onCollide' must be a method/],
  ["class A extends Component { on_destroy = 1; }", /'onDestroy' must be a method/],
  ["class A extends Component {} class B extends A {} class C extends B {}", /Only one level/],
  ["class A extends Component {} new A();", /only GameObject can be created/],
  ["class A extends Component { f() { const g = this.f; } }", /call 'f\(\)' directly/],
  ["if (true) { class A extends Component {} }", /top level/],
  ["class A extends Component { hp = 1; } new GameObject().add(A, { ph: 2 });", /'ph' does not exist/],
  ["class A extends Component { hp = 1; } new GameObject().add(A, { hp: \"2\" });", /not assignable/],
  ["new GameObject().add(Collider, { w: 1 });", /'h' is missing|No overload/],
]);

test("a variable cannot hide the class that super needs", () => {
  const setup = "class A extends Component { f(n: number) {} }\n";
  fails(setup + "class B extends A { f(A: number) { super.f(A); } }", /'super' needs the class 'A'/, 2);
  fails(setup + "class B extends A { f(n: number) { if (n > 1) { const A = n; super.f(A); } } }", /'super' needs the class 'A'/, 2);
  lua(setup + "class B extends A { f(n: number) { if (n > 1) { const A = n; } super.f(n); } }");
});

test("comments cannot hide type errors", () => {
  const wrong = "const x: number = \"a\";";
  for (const comment of ["// @ts-ignore", "// @ts-expect-error: because", "/* @ts-ignore */", "/// @ts-ignore"])
    fails(`let y = 1;\n${comment}\n${wrong}`, /'@ts-ignore'.* not supported/, 2);
  fails(`// @ts-nocheck\n${wrong}`, /'@ts-nocheck' are not supported/);
  fails("", /not supported/, 2, { "a.ts": `// hello\n// @ts-nocheck\n${wrong}` }, "a.ts");
  lua("const x = \"// @ts-ignore\";");
});

test("mistyped special methods", () => {
  for (const [wrong, right] of [["on_collide", "onCollide"], ["OnCollide", "onCollide"], ["oncollide", "onCollide"],
    ["on_destroy", "onDestroy"], ["Update", "update"], ["Start", "start"]])
    fails(`class A extends Component {\n  ${wrong}() {}\n}`, new RegExp(`Did you mean '${right}'`), 2);
  fails("export function Update() {}", /Did you mean 'export function update\(\)'/);
  fails("function draw() {}", /write 'export function draw\(\)'/);
  fails("export function update(dt: number) {}", /does not take any parameters/);
  fails("export const speed = 1;", /main.ts can only export/);
});

table("conditions must be true or false", [
  ["if (n) {}", /this is 'number'. Compare it, like: count > 0/],
  ["while (s) {}", /this is 'string'/],
  ["const x = !n;", /this is 'number'/],
  ["const x = n && b;", /this is 'number'/],
  ["for (let i = 3; i; i--) {}", /this is 'number'/],
  ["let m: number | undefined; const f = () => { if (m) {} };", /value !== undefined/],
], "const n: number = 1, s: string = \"\", b: boolean = true; ");

table("types that Lua would treat differently", [
  ["const x = \"a\" + new GameObject();", /can be put into text/],
  ["const x = `${o}`;", /can be put into text/],
  ["const x = o[\"x\"];", /only works on arrays/],
  ["const x = true < false;", /two numbers or two strings/],
  ["const x = [1, undefined];", /cannot hold undefined/],
  ["let x: (number | undefined)[] = [];", /cannot hold undefined/],
  ["for (const c of \"abc\") {}", /only works on arrays/],
  ["const x = [1][0.5];", /whole number/],
  ["let x = 1; const y = x++;", /in its own statement/],
  ["let x = 1, y = 2; x = y = 3;", /in its own statement/],
  ["const l = [1]; const f = () => 0; l[f()] += 1;", /in a variable first/],
  ["for (let i = 0, j = 0; i < 3; i++) {}", /write the loop like/],
  ["1 + 1;", /no effect/],
  ["let x; x = 1;", /type of this is not known/],
  ["f(); function f() {}", /before it is declared/],
  ["const m = Math;", /cannot be used as a value/],
], "const o = new GameObject(); ");

table("the web and Node do not exist", ["console", "window", "document", "setTimeout", "process", "require", "fetch",
  "JSON", "Object", "Date", "Map", "parseInt"].map(name => [`${name}.x;`, new RegExp(`Cannot find name|only refers to a type`)]));

table("the Cartwheel API is typed", [
  ["console.log(1);", /Use log\(\.\.\.\)/],
  ["buttonPressed(\"jump\");", /not assignable/],
  ["clear(\"goldd\");", /not assignable/],
  ["button(\"jump\");", /not assignable/],
  ["play_sound(\"a.wav\");", /Cannot find name 'play_sound'/],
  ["new GameObject().alive = false;", /read-only/],
]);

test("imports", () => {
  const a = { "a.ts": "export const x = 1;\n" };
  fails("import { x } from \"lodash\";", /packages cannot be imported/);
  fails("import x from \"./a\";", /import by name/, 1, a);
  fails("import * as x from \"./a\";", /'import \*'/, 1, a);
  fails("import \"./a\";", /import something by name/, 1, a);
  fails("import { x } from \"./b\";", /there is no file b\.ts/, 1, a);
  fails("import { x } from \"./A\";", /Did you mean a\.ts/, 1, a);
  fails("import { x } from \"./a.ts\";", /Leave out the file extension/, 1, a);
  fails("import { x } from \"../a\";", /inside the game folder/, 1, a);
  fails("import { y } from \"./a\";", /no exported member/, 1, a);
  fails("const y = 1;\nimport { x } from \"./a\";", /top of the file/, 2, a);
  fails("", /only a 'const' can be exported/, 1, { "a.ts": "export let x = 1;" }, "a.ts");
  fails("", /'export default'/, 1, { "a.ts": "export default 1;" }, "a.ts");
  fails("", /main\.ts cannot be imported/, 1, { "a.ts": "import { update } from \"./main\";" }, "a.ts");
  fails("", /file and folder names/, 1, { "my enemy.ts": "" }, "my enemy.ts");
});

test("circular imports", () => {
  const circle = {
    "a.ts": "import { B } from \"./b\";\nexport class A extends Component { b?: B; }",
    "b.ts": "import { A } from \"./a\";\nexport class B extends Component { a?: A; }",
  };
  fails("import { A } from \"./a\";\nnew GameObject().add(A);", /a\.ts -> b\.ts -> a\.ts.*import type/, 1, circle, "b.ts");
  assert.deepEqual(errors("", { ...circle, "b.ts": circle["b.ts"].replace("import {", "import type {"), "bad.ts": "var x;" })
    .map(e => e.file), ["bad.ts"]);
});

test("every error is reported, in order", () => {
  const found = errors("var a = 1;\nconst b = 1 == 1;\n", { "z.ts": "var c = 1;" });
  assert.deepEqual(found.map(e => `${e.file}:${e.line}`), ["main.ts:1", "main.ts:2", "z.ts:1"]);
});
