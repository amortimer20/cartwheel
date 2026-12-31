import assert from "node:assert/strict";
import { compile } from "../src/build.js";

/** Compile main.ts, plus any other files, and return its Lua. */
export function lua(main, others = {}, file = "main.lua") {
  const result = compile({ "main.ts": main, ...others });
  assert.deepEqual(result.errors, []);
  return result.lua[file];
}

/** The Lua for `source` with all spacing and empty lines squeezed out. */
export const squeezed = (source, ...rest) => lua(source, ...rest).replace(/\s+/g, " ").trim();

export function errors(main, others = {}) {
  const result = compile({ "main.ts": main, ...others });
  assert.deepEqual(result.lua, {}, "a failed compile must not produce Lua");
  return result.errors;
}

/** Check that compiling fails, with the first error on `line` and matching `pattern`. */
export function fails(source, pattern, line = 1, others = {}, file = "main.ts") {
  const [first] = errors(source, others);
  assert.ok(first, `expected an error from: ${source}`);
  assert.match(first.message, pattern);
  assert.equal(`${first.file}:${first.line}`, `${file}:${line}`, first.message);
}
