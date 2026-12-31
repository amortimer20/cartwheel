import assert from "node:assert/strict";
import { test } from "node:test";
import { lua, squeezed } from "./helpers.js";

/** Each pair is [CartScript, Lua], ignoring spacing. */
function table(name, pairs, setup = "", luaSetup = "") {
  test(name, () => {
    for (const [source, expected] of pairs)
      assert.equal(squeezed(setup + source), (luaSetup + expected).trim());
  });
}

const numbers = ["let a = 1, b = 2, c = true, s = \"x\"; ",
  "local a = 1; local b = 2; local c = true; local s = \"x\"; "];

table("operators", [
  ["a = a + b * 2;", "a = a + b * 2;"],
  ["a = (a + b) * 2;", "a = (a + b) * 2;"],
  ["a = a - (b - 1);", "a = a - (b - 1);"],
  ["a = a - b - 1;", "a = a - b - 1;"],
  ["a = a / b;", "a = a / b;"],
  ["a = a % b;", "a = math.fmod(a, b);"],
  ["a = a ** b ** 2;", "a = a ^ b ^ 2;"],
  ["a = (a ** b) ** 2;", "a = (a ^ b) ^ 2;"],
  ["a = -(-a);", "a = -(-a);"],
  ["a = b - -a;", "a = b - -a;"],
  ["a += b;", "a = a + b;"],
  ["a -= b + 1;", "a = a - (b + 1);"],
  ["a *= b + 1;", "a = a * (b + 1);"],
  ["a /= b * 2;", "a = a / (b * 2);"],
  ["a++; --b;", "a = a + 1; b = b - 1;"],
  ["c = a === b;", "c = a == b;"],
  ["c = a !== b && a < b || !c;", "c = a ~= b and a < b or not c;"],
  ["c = !(a < b);", "c = not (a < b);"],
  ["c = (a < b) === c;", "c = (a < b) == c;"],
  ["c = c && (c || a > b);", "c = c and (c or a > b);"],
], ...numbers);

table("+ joins text only when the types say so", [
  ["s = s + a;", "s = s .. __str(a);"],
  ["s = a + s;", "s = __str(a) .. s;"],
  ["s = a + b + s;", "s = __str(a + b) .. s;"],
  ["s += a + b;", "s = s .. __str(a + b);"],
  ["s = `${a}/${s}!`;", "s = __str(a) .. \"/\" .. s .. \"!\";"],
  ["s = `${a}`;", "s = __str(a);"],
  ["s = `${s}`;", "s = s;"],
  ["s = `plain`;", "s = \"plain\";"],
  ["a = `${a}!`.length;", "a = #(__str(a) .. \"!\");"],
], ...numbers);

table("text is escaped for Lua", [
  [String.raw`const t = "a\"b\\c\n\t\0" + '9';`, String.raw`local t = "a\"b\\c\n\009\000" .. "9";`],
  ["const t = \"caf\u00e9\";", "local t = \"caf\u00e9\";"],
]);

table("numbers", [
  ["const n = 1_000 + 0x10 + .5;", "local n = 1000 + 16 + 0.5;"],
]);

table("arrays count from 0", [
  ["a[0] = a[i];", "__set(a, 0, a[i + 1]);"],
  ["a[i - 1] += 2;", "__set(a, i - 1, a[i - 1 + 1] + 2);"],
  ["a[i]++; (a[i]) = 3;", "__set(a, i, a[i + 1] + 1); __set(a, i, 3);"],
  ["i = a.length;", "i = #a;"],
  ["i = a[a.length - 1];", "i = a[#a - 1 + 1];"],
  ["a.push(i);", "__push(a, i);"],
  ["const last = a.pop();", "local last = table.remove(a);"],
  ["i = a.removeAt(i);", "i = __remove_at(a, i);"],
  ["for (const x of a) i += x;", "for _, x in ipairs(a) do i = i + x; end;"],
  ["const grid: number[][] = [[1], []]; i = grid[0][i];", "local grid = {{1}, {}}; i = grid[1][i + 1];"],
  ["const grid = [[1]]; grid[0][i] = 2;", "local grid = {{1}}; __set(grid[1], i, 2);"],
  ["const words = [\"a\"]; words[0] += i;", "local words = {\"a\"}; __set(words, 0, words[1] .. __str(i));"],
  ["const all = [{ n: 1 }]; all[i].n = 2;", "local all = {{ n = 1 }}; all[i + 1].n = 2;"],
], "const a = [1, 2]; let i = 0; ", "local a = {1, 2}; local i = 0; ");

table("loops", [
  ["for (let i = 0; i < 10; i++) f(i);", "for i = 0, 9 do f(i); end;"],
  ["for (let i = 0; i <= 10; i += 2) f(i);", "for i = 0, 10, 2 do f(i); end;"],
  ["for (let i = 5; i >= 0; i--) f(i);", "for i = 5, 0, -1 do f(i); end;"],
  ["for (let i = 5; i > -1; i -= 2) f(i);", "for i = 5, 0, -2 do f(i); end;"],
  ["for (let i = 0; i < n; i++) f(i);",
    "do local i = 0; while i < n do do f(i); end; i = i + 1; end end;"],
  ["for (let i = 0; i < 3; i++) { i++; }",
    "do local i = 0; while i < 3 do do i = i + 1; end; i = i + 1; end end;"],
  ["while (n < 3) { n++; if (n === 2) continue; break; }",
    "while n < 3 do do n = n + 1; if n == 2 then goto _cw_continue_1; end; break; end; ::_cw_continue_1:: end;"],
], "let n = 1; function f(x: number) {} ", "local n = 1; local function f(x) end; ");

test("a function made in a for loop remembers its own round", () => {
  assert.match(squeezed("const list: (() => void)[] = []; let n = 3; for (let i = 0; i < n; i++) list.push(() => { n = i; });"),
    /local _cw_next_1 = 0; while true do local i = _cw_next_1; if not \(i < n\) then break end; do .* end; _cw_next_1 = i \+ 1; end end;/);
});

table("if", [
  ["if (n > 1) n = 1; else if (n < 0) { n = 0; } else n = 5;",
    "if n > 1 then n = 1; elseif n < 0 then n = 0; else n = 5; end;"],
  ["const o = new GameObject().get(Sprite); if (o) o.visible = false;",
    "local o = object():get(Sprite); if o then o.visible = false; end;"],
  ["const o = new GameObject().get(Sprite); if (o === undefined) n = 2;",
    "local o = object():get(Sprite); if o == nil then n = 2; end;"],
], "let n = 1; ", "local n = 1; ");

table("functions", [
  ["function add(a: number, b = 2) { return a + b; }",
    "local function add(a, b) if b == nil then b = 2 end; do return a + b end; end;"],
  ["const twice = (n: number) => n * 2;", "local twice = function(n) return n * 2 end;"],
  ["const go = () => { stopMusic(); };", "local go = function() stop_music(); end;"],
  // Mentioned above their own declaration, so created at the start of the block.
  ["const again = (n: number): number => again(n);", "local again; again = function(n) return again(n) end;"],
  ["function a() { b(); } function b() {}", "local b; local function a() b(); end; function b() end;"],
]);

table("engine calls use Lua's names", [
  ["playSound(\"a.wav\"); playMusic(\"a.ogg\", false); stopMusic();",
    "play_sound(\"a.wav\"); play_music(\"a.ogg\", false); stop_music();"],
  ["const n = Math.floor(Math.PI) + Math.atan2(1, 2) + Math.round(2.5);",
    "local n = math.floor(math.pi) + math.atan(1, 2) + math.floor(2.5 + 0.5);"],
  ["const p = new GameObject(1, 2, \"tag\"); p.x += 1; p.destroy();",
    "local p = object(1, 2, \"tag\"); p.x = p.x + 1; p:destroy();"],
  ["export function update() { button(\"a\"); } export function draw() { clear(\"red\"); }",
    "function update() button(\"a\"); end; function draw() clear(\"red\"); end;"],
]);

table("names that mean something in Lua", [
  ["const end = 1, object = { end, nil: 2 }; const x = object.end + object.nil;",
    "local _cw_end = 1; local _cw_object = { [\"end\"] = _cw_end, [\"nil\"] = 2 }; local x = _cw_object[\"end\"] + _cw_object[\"nil\"];"],
  ["const play_sound = 1; playSound(`${play_sound}`);",
    "local _cw_play_sound = 1; play_sound(__str(_cw_play_sound));"],
]);

test("components", () => {
  assert.equal(squeezed(`
    class Enemy extends Component {
      private hp = 3;
      target?: GameObject;
      hits: number[] = [];
      onDone = () => { this.hurt(1); };
      hurt(n: number) { this.hp -= n; this.onDone(); }
      onCollide(other: GameObject) { this.hurt(1); }
      onDestroy() {}
    }
    class Boss extends Enemy {
      size = 2;
      hurt(n: number) { super.hurt(n / 2); }
      onCollide(other: GameObject) { super.onCollide(other); }
    }
    class Bare extends Component {}
    const o = new GameObject();
    o.add(Boss, { size: 3 }).hurt(1);
    o.add(Collider, { w: 1, h: 1 });`), `
    local Enemy = __class("Enemy", Component);
      function Enemy.__init(self) self.hp = 3;
      self.hits = {};
      self.onDone = function() self:hurt(1); end; end;
      function Enemy:hurt(n) self.hp = self.hp - n; self.onDone(); end;
      function Enemy:on_collide(other) self:hurt(1); end;
      function Enemy:on_destroy() end;
    local Boss = __class("Boss", Enemy);
      function Boss.__init(self) Enemy.__init(self); self.size = 2; end;
      function Boss:hurt(n) Enemy.hurt(self, n / 2); end;
      function Boss:on_collide(other) Enemy.on_collide(self, other); end;
    local Bare = __class("Bare", Component);
    local o = object();
    o:add(Boss, { size = 3 }):hurt(1);
    o:add(Collider, { w = 1, h = 1 });`.replace(/\s+/g, " ").trim());
});

test("methods named like JavaScript's own", () => {
  assert.equal(squeezed(`class A extends Component { toString() { return "a"; } valueOf() { return 1; } hasOwnProperty() {} }
    const a = new GameObject().add(A); const s = a.toString();`),
    "local A = __class(\"A\", Component); function A:toString() do return \"a\" end; end; "
    + "function A:valueOf() do return 1 end; end; function A:hasOwnProperty() end; "
    + "local a = object():add(A); local s = a:toString();");
});

test("super works with exported and imported classes", () => {
  const others = { "a.ts": "export class A extends Component { f(n: number) {} }\n"
    + "export class B extends A { f(n: number) { super.f(n); } }\n" };
  assert.match(squeezed("import { A as Base } from \"./a\"; class C extends Base { f(A: number) { super.f(A); } }", others),
    /function C:f\(A\) Base\.f\(self, A\); end;/);
  assert.match(lua("", others, "a.lua"), /A\.f\(self, n\)/);
});

test("imports and exports", () => {
  const others = {
    "enemies/slime.ts": "import { speed as fast } from \"../shared\";\nimport type { Boss } from \"./boss\";\n"
      + "export class Slime extends Component { v = fast; boss?: Boss; }\nexport interface Info { n: number }\n",
    "enemies/boss.ts": "import { Slime } from \"./slime\";\nexport class Boss extends Slime {}\n",
    "shared.ts": "export const speed = 2;\nexport function twice(n: number) { return n * 2; }\n\n",
  };
  const main = "import { Slime, Info } from \"./enemies/slime\";\nconst i: Info = { n: 1 };\nnew GameObject(i.n).add(Slime);\n";
  assert.equal(squeezed(main, others),
    "local Slime = require(\"enemies.slime\").Slime; local i = { n = 1 }; object(i.n):add(Slime);");
  assert.equal(lua(main, others, "enemies/slime.lua"),
    "local fast = require(\"shared\").speed;\n\n"
    + "local Slime = __class(\"Slime\", Component); function Slime.__init(self) self.v = fast; end;\n\nreturn { Slime = Slime }\n");
  assert.equal(lua(main, others, "shared.lua"),
    "local speed = 2;\nlocal function twice(n) do return n * 2 end; end;\n\nreturn { speed = speed, twice = twice }\n");
});
