import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { buildGame, writeIfChanged } from "../src/build.js";

const cli = fileURLToPath(new URL("../bin/cartscript.js", import.meta.url));
const run = (...args) => spawnSync(process.execPath, [cli, ...args], { encoding: "utf8" });

function scratch(t, files) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "cartscript-"));
  t.after(() => fs.rmSync(dir, { recursive: true, force: true }));
  const at = name => path.join(dir, name);
  const write = (name, text) => {
    fs.mkdirSync(path.dirname(at(name)), { recursive: true });
    fs.writeFileSync(at(name), text);
  };
  for (const [name, text] of Object.entries(files)) write(name, text);
  return { dir, at, write };
}

test("build writes Lua, then error.txt, then recovers", t => {
  const good = "import { n } from \"./sub/a\";\nexport function draw() { rect(n, 0, 1, 1, \"red\"); }\n";
  const { dir, at, write } = scratch(t, { "main.ts": good, "sub/a.ts": "export const n = 1;\n" });
  let result = run("build", dir);
  assert.equal(result.status, 0, result.stderr);
  assert.match(fs.readFileSync(at(".cartwheel/main.lua"), "utf8"), /require\("sub.a"\)/);
  assert.ok(fs.existsSync(at(".cartwheel/sub/a.lua")));

  write("sub/a.ts", "\nexport const n = 1 == 1;\n");
  result = run("build", dir);
  assert.equal(result.status, 1);
  assert.match(result.stderr, /^sub\/a\.ts:2:20: use '===' instead of '=='/);
  assert.equal(fs.readFileSync(at(".cartwheel/error.txt"), "utf8"), "sub/a.ts\n2\nuse '===' instead of '=='\n");

  // Deleting a source file removes its output too.
  fs.rmSync(at("sub/a.ts"));
  write("main.ts", "export function update() {}\n");
  assert.equal(run("build", dir).status, 0);
  assert.ok(!fs.existsSync(at(".cartwheel/error.txt")));
  assert.ok(!fs.existsSync(at(".cartwheel/sub/a.lua")));

  // Nothing changed, so nothing is written and the player does not reload.
  const before = fs.statSync(at(".cartwheel/main.lua")).mtimeMs;
  assert.equal(run("build", dir).status, 0);
  assert.equal(fs.statSync(at(".cartwheel/main.lua")).mtimeMs, before);
});

test("a bug in the compiler is reported like any other error", t => {
  const { dir, at } = scratch(t, { "main.ts": "" });
  const [error] = buildGame(dir, () => { throw new TypeError("oops"); });
  assert.match(error.message, /compiler itself failed.*oops/);
  assert.match(fs.readFileSync(at(".cartwheel/error.txt"), "utf8"), /^main\.ts\n0\nthe CartScript compiler/);
  assert.deepEqual(buildGame(dir), []);
  assert.ok(!fs.existsSync(at(".cartwheel/error.txt")));
});

test("output files are replaced in one step", t => {
  const { dir, at, write } = scratch(t, { "a.lua": "old" });
  const { renameSync } = fs;
  t.after(() => { fs.renameSync = renameSync; });
  let failures = 3;
  fs.renameSync = (from, to) => {
    assert.equal(fs.readFileSync(from, "utf8"), "new");
    assert.equal(fs.readFileSync(to, "utf8"), "old");
    if (failures-- > 0) throw Object.assign(new Error("busy"), { code: "EPERM" });
    renameSync(from, to);
  };
  writeIfChanged(at("a.lua"), "new");
  assert.equal(fs.readFileSync(at("a.lua"), "utf8"), "new");

  // It gives up in the end, leaving the old file whole.
  write("a.lua", "old");
  failures = Infinity;
  assert.throws(() => writeIfChanged(at("a.lua"), "new"), /busy/);
  assert.equal(fs.readFileSync(at("a.lua"), "utf8"), "old");
  assert.deepEqual(fs.readdirSync(dir), ["a.lua"]);
});

test("a folder that cannot be written is reported", t => {
  const { dir } = scratch(t, { "main.ts": "", ".cartwheel": "not a folder" });
  const result = run("build", dir);
  assert.equal(result.status, 1);
  assert.match(result.stderr, /^could not compile .*EEXIST|^could not compile .*ENOTDIR/);
});

test("mistakes on the command line", t => {
  const { dir, at } = scratch(t, { "main.lua": "" });
  assert.equal(run().status, 2);
  assert.equal(run("biuld", dir).status, 2);
  assert.equal(run("build", at("missing")).status, 2);
  const result = run("build", dir);
  assert.equal(result.status, 1);
  assert.match(result.stderr, /there is no main\.ts/);
  assert.ok(!fs.existsSync(at(".cartwheel")), "a plain Lua game must be left alone");
});
