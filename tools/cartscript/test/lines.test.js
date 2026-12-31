import assert from "node:assert/strict";
import fs from "node:fs";
import { test } from "node:test";
import { lua } from "./helpers.js";

// Every "@" below becomes "L<its line number>", and must come out on that same line.
const source = `// comment
/* a longer
   comment */
let text = "@";

class Thing extends Component {
  first = "@";

  // comment
  second =
    [
      "@",
    ];

  act(
    other: string,
    last = "@",
  ) {
    if (
      this.first === "@"
      && other !== "@"
    ) {
      text =
        "@"
        + "@";
    } else if (text === "@") {
      this
        .first = "@";
    }
    for (let i = 0; i < 3; i++) {
      if (i === 1) continue;
      playSound("@");
    }
    for (let i = 0; i < text.length; i++) {

      playSound("@");
    }
    const lines = \`one
two \${"@"}
three\`;
    return { a: 1,
      b: lines + "@",
    };
  }
}

type Unused =
  | "a"
  | "b";
const thing = new GameObject(
  1, 2, "@"
);
thing.add(Thing, {
  first: "@",
});
export function update() {
  const go = () => {
    playSound("@");
  };
  if (text === "@") go();
  else
    playSound("@");
  while (text.length < 3)
    text += "@";
}
`.split("\n").map((line, i) => line.replaceAll('"@"', `"L${i + 1}"`)).join("\n");

for (const [name, text] of [["LF", source], ["CRLF", source.replaceAll("\n", "\r\n")]])
  test(`Lua stays on the lines of the CartScript (${name})`, () => {
    const output = lua(text), wanted = source.match(/"L\d+"/g);
    const found = [];
    output.split("\n").forEach((line, i) => {
      for (const [whole, number] of line.matchAll(/"L(\d+)"/g)) {
        assert.equal(+number, i + 1, `${whole} moved to line ${i + 1}:\n${output}`);
        found.push(whole);
      }
    });
    assert.deepEqual(found, wanted);
  });

test("the starter game keeps its lines", () => {
  const text = fs.readFileSync(new URL("../../../games/starter_ts/main.ts", import.meta.url), "utf8");
  const output = lua(text).split("\n"), input = text.split("\n");
  const pairs = [["class Player", "__class(\"Player\""], ["onCollide(", ":on_collide("],
    ["playSound(", "play_sound("], ["other.destroy()", "other:destroy()"], ["player.add(Player", "player:add(Player"]];
  for (const [typed, compiled] of pairs) {
    const line = input.findIndex(l => l.includes(typed));
    assert.ok(line >= 0 && output[line].includes(compiled), typed);
  }
});
