#!/usr/bin/env node
import { spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { buildGame, isTemporary, listSources } from "../src/build.js";

const WATCH_MS = 100;
const usage = `usage: cartscript build <game folder>   compile once
       cartscript dev <game folder>     compile, play, and recompile on every save`;

const repo = path.join(path.dirname(fileURLToPath(import.meta.url)), "../../..");
const [command, folder, ...extra] = process.argv.slice(2);

/** Compile and print the result. Throws only if a file cannot be read or written. */
function build() {
  const errors = buildGame(folder);
  for (const e of errors) {
    console.error(e.line ? `${e.file}:${e.line}:${e.column}: ${e.message}` : e.message);
    if (e.stack) console.error(e.stack);
  }
  if (!errors.length) console.log(`compiled ${folder}`);
  return errors.length === 0;
}

/** Changes whenever a source file is saved, added or removed. */
function signature() {
  return listSources(folder).map(name => {
    const info = fs.statSync(path.join(folder, name));
    return `${name} ${info.mtimeMs} ${info.size}`;
  }).join("\n");
}

function dev() {
  const player = path.join(repo, "build", process.platform === "win32" ? "cartwheel.exe" : "cartwheel");
  if (!fs.existsSync(player)) {
    console.error(`could not find ${player}. Build the desktop player first (see README.md)`);
    return 1;
  }
  let built, previous, complaint;
  /** Nothing may stop the watcher, so print problems (once each) and carry on. */
  function attempt(action) {
    try {
      action();
      complaint = undefined;
    } catch (error) {
      if (error.message !== complaint) console.error(`could not compile ${folder}: ${error.message}`);
      complaint = error.message;
      return isTemporary(error);
    }
    return false;
  }

  if (!fs.existsSync(path.join(folder, "main.ts"))) {
    build();                                     // explains what is missing
    return 1;
  }
  // The player shows compile errors itself, so start it even if there are some.
  attempt(() => {
    const now = previous = signature();
    build();
    built = now;
  });

  // Modification times, as the player uses, because file events are unreliable on WSL.
  const timer = setInterval(() => {
    let now;
    try {
      now = signature();
    } catch {                                    // an editor may be replacing the file
      previous = undefined;
      return;
    }
    if (now === previous && now !== built) {     // two checks agree: the save is finished
      const tryAgain = attempt(build);
      if (!tryAgain) built = now;
    }
    previous = now;
  }, WATCH_MS);

  const child = spawn(player, [path.resolve(folder)], { stdio: "inherit" });
  child.on("error", error => {
    console.error(`could not start the player: ${error.message}`);
    clearInterval(timer);
    process.exitCode = 1;
  });
  child.on("exit", code => {
    clearInterval(timer);
    process.exitCode = code ?? 1;
  });
  for (const signal of ["SIGINT", "SIGTERM"]) process.on(signal, () => child.kill());
  return 0;
}

if (extra.length || !folder || !["build", "dev"].includes(command)) {
  console.error(usage);
  process.exitCode = 2;
} else if (!fs.existsSync(folder) || !fs.statSync(folder).isDirectory()) {
  console.error(`there is no folder ${folder}`);
  process.exitCode = 2;
} else {
  try {
    process.exitCode = command === "build" ? (build() ? 0 : 1) : dev();
  } catch (error) {
    console.error(`could not compile ${folder}: ${error.message}`);
    process.exitCode = 1;
  }
}
