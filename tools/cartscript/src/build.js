// Compiles a whole game folder: finds its .ts files, checks them, and writes
// .cartwheel/*.lua, or .cartwheel/error.txt for the engine to show.
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import ts from "typescript";
import { checkSyntax } from "./check.js";
import { emitLua } from "./emit.js";

const toolDir = path.join(path.dirname(fileURLToPath(import.meta.url)), "..");
const typesPath = path.join(toolDir, "cartwheel.d.ts").replaceAll("\\", "/");

function readOptions() {
  const config = ts.readConfigFile(path.join(toolDir, "tsconfig.base.json"), ts.sys.readFile);
  const parsed = ts.convertCompilerOptionsFromJson(config.config.compilerOptions, toolDir);
  return parsed.options;
}
export const compilerOptions = readOptions();

/** Files under `dir` that end in `extension`, as sorted relative paths with '/'. */
export function listFiles(dir, extension, prefix = "") {
  const found = [];
  for (const entry of fs.readdirSync(path.join(dir, prefix), { withFileTypes: true })) {
    if (entry.name.startsWith(".") || entry.name === "node_modules") continue;
    const relative = prefix + entry.name;
    if (entry.isDirectory()) found.push(...listFiles(dir, extension, relative + "/"));
    else if (entry.name.endsWith(extension)) found.push(relative);
  }
  return found.sort();
}

export const listSources = gameDir =>
  listFiles(gameDir, ".ts").filter(file => !file.endsWith(".d.ts"));

const friendlier = {
  2488: () => "'for..of' only works on arrays",
  2564: text => /^Property '(.*?)'/.exec(text)?.[1].replace(/^(.*)$/, "give the field '$1' a starting value, or make it optional with '?:'"),
  2580: text => /^Cannot find name '.*?'/.exec(text)?.[0],
  2583: text => /^Cannot find name '.*?'/.exec(text)?.[0],
  2584: text => /^Cannot find name '.*?'/.exec(text)?.[0],
};

function messageOf(diagnostic) {
  const text = ts.flattenDiagnosticMessageText(diagnostic.messageText, "\n");
  if (text.startsWith("Cannot find name 'console'"))
    return "Cannot find name 'console'. Use log(...) instead of console.log(...)";
  return friendlier[diagnostic.code]?.(text) ?? text;
}

/**
 * Compile { "main.ts": source, ... } without touching the disk. Returns
 * { errors: [{ file, line, message }], lua: { "main.lua": source, ... } }.
 */
export function compile(sources) {
  // An imaginary folder keeps the compiler from finding anything else on this computer.
  const root = "/cartscript-game/";
  const names = Object.keys(sources).sort();
  const files = new Map(names.map(name => [root + name, sources[name].replace(/^\uFEFF/, "")]));
  files.set(typesPath, fs.readFileSync(typesPath, "utf8"));

  const host = {
    fileExists: name => files.has(name),
    readFile: name => files.get(name),
    getSourceFile: (name, options) =>
      files.has(name) ? ts.createSourceFile(name, files.get(name), options, true) : undefined,
    getDefaultLibFileName: () => "lib.d.ts",
    writeFile: () => {},
    getCurrentDirectory: () => root,
    getCanonicalFileName: name => name,
    useCaseSensitiveFileNames: () => true,
    getNewLine: () => "\n",
  };
  const program = ts.createProgram([typesPath, ...names.map(name => root + name)], compilerOptions, host);

  const errors = [];
  const seen = new Set();
  function add(file, position, message) {
    const { line, character } = file.getLineAndCharacterOfPosition(position);
    const key = `${file.fileName}:${position}`;
    if (seen.has(key)) return;           // one explanation per place is enough
    seen.add(key);
    errors.push({ file: file.fileName.slice(root.length), line: line + 1, column: character + 1, message });
  }
  const finish = (lua = {}) => {
    errors.sort((a, b) => a.file < b.file ? -1 : a.file > b.file ? 1 : a.line - b.line || a.column - b.column);
    return { errors, lua: errors.length ? {} : lua };
  };
  function addDiagnostics(diagnostics) {
    for (const d of diagnostics) {
      if (d.file && d.file.fileName.startsWith(root)) add(d.file, d.start, messageOf(d));
      else errors.push({ file: "cartwheel.d.ts", line: 1, column: 1, message: messageOf(d) });
    }
  }

  for (const name of names)
    if (!/^([A-Za-z0-9_-]+\/)*[A-Za-z0-9_-]+\.ts$/.test(name))
      errors.push({ file: name, line: 1, column: 1, message: "file and folder names can only use English letters, digits, '_' and '-'" });
  if (errors.length) return finish();

  // Each check assumes that the ones before it passed.
  const sourceFiles = names.map(name => program.getSourceFile(root + name));
  for (const file of sourceFiles) addDiagnostics(program.getSyntacticDiagnostics(file));
  if (errors.length) return finish();

  // These comments would hide type errors, and the Lua is only right if the types are.
  // Both properties are what the type checker itself goes by.
  for (const file of sourceFiles) {
    const hiding = (file.commentDirectives ?? []).map(d => d.range.pos);
    if (file.checkJsDirective?.enabled === false) hiding.push(file.checkJsDirective.pos);
    for (const position of hiding)
      add(file, position, "'@ts-ignore', '@ts-expect-error' and '@ts-nocheck' are not supported. Fix the error instead of hiding it");
  }
  if (errors.length) return finish();

  for (const file of sourceFiles)
    checkSyntax(file, file.fileName === root + "main.ts", (node, message) => add(file, node.getStart(file), message));
  if (errors.length) return finish();

  // The exact spelling matters, because the console's file names are case-sensitive.
  const imports = new Map(sourceFiles.map(file => [file, file.statements.filter(ts.isImportDeclaration)]));
  const targetOf = node =>
    path.posix.join(path.posix.dirname(node.getSourceFile().fileName), node.moduleSpecifier.text) + ".ts";
  for (const [file, nodes] of imports)
    for (const node of nodes) {
      const target = targetOf(node), start = node.moduleSpecifier.getStart(file);
      if (target === root + "main.ts") add(file, start, "main.ts cannot be imported. Put shared code in another file");
      else if (!target.startsWith(root)) add(file, start, "imports must stay inside the game folder");
      else if (!files.has(target)) {
        const similar = names.find(name => (root + name).toLowerCase() === target.toLowerCase());
        add(file, start, `there is no file ${target.slice(root.length)}` + (similar ? `. Did you mean ${similar}?`
          : /\.(ts|js|lua)$/.test(node.moduleSpecifier.text) ? ". Leave out the file extension" : ""));
      }
    }
  if (errors.length) return finish();

  addDiagnostics(program.getOptionsDiagnostics());
  addDiagnostics(program.getGlobalDiagnostics());
  for (const file of sourceFiles) addDiagnostics(program.getSemanticDiagnostics(file));
  if (errors.length) return finish();

  // 'import type' leaves nothing at run time, so it cannot be part of a circle.
  const state = new Map();
  function findCircle(file, trail) {
    state.set(file, "visiting");
    for (const node of imports.get(file)) {
      if (node.importClause.isTypeOnly) continue;
      const next = program.getSourceFile(targetOf(node));
      if (state.get(next) === "visiting") {
        const circle = [...trail.slice(trail.indexOf(next)), next].map(f => f.fileName.slice(root.length));
        add(file, node.getStart(file), `files import each other in a circle: ${circle.join(" -> ")}. `
          + "Use 'import type' if only the type is needed, or move the shared code to another file");
      } else if (!state.has(next)) findCircle(next, [...trail, next]);
    }
    state.set(file, "done");
  }
  for (const file of sourceFiles) if (!state.has(file)) findCircle(file, [file]);
  if (errors.length) return finish();

  const lua = {};
  const checker = program.getTypeChecker();
  for (const file of sourceFiles) {
    const name = file.fileName.slice(root.length);
    lua[name.replace(/\.ts$/, ".lua")] = emitLua(file, {
      checker,
      isMain: name === "main.ts",
      isEngineFile: other => other.fileName === typesPath,
      moduleOf: node => targetOf(node).slice(root.length, -".ts".length).replaceAll("/", "."),
      report: (node, message) => add(file, node.getStart(file), message),
    });
  }
  return finish(lua);
}

/** Errors that pass by themselves, when another program is busy with the file. */
export const isTemporary = error => ["ENOENT", "EBUSY", "EPERM", "EACCES"].includes(error.code);

/** Windows refuses to replace or delete a file while the player is reading it. */
function retry(action) {
  for (let tries = 1; ; tries++) {
    try {
      return action();
    } catch (error) {
      if (tries === 20 || error.code === "ENOENT" || !isTemporary(error)) throw error;
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 10);   // sleep 10 ms
    }
  }
}
const remove = file => retry(() => fs.rmSync(file, { force: true }));

/**
 * Replace the file in one step, so that the player never reads half of it. Skipping
 * identical files keeps the player from reloading for nothing.
 */
export function writeIfChanged(file, text) {
  if (fs.existsSync(file) && fs.readFileSync(file, "utf8") === text) return;
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const temporary = file + ".tmp";               // the player does not watch .tmp files
  try {
    retry(() => fs.writeFileSync(temporary, text));
    retry(() => fs.renameSync(temporary, file));
  } catch (error) {
    fs.rmSync(temporary, { force: true });
    throw error;
  }
}

/** compile(), but a bug in the compiler becomes an ordinary error. */
function compileSafely(sources, compiler) {
  try {
    return compiler(sources);
  } catch (error) {
    return { lua: {}, errors: [{ file: "main.ts", line: 0, column: 0, stack: error?.stack,
      message: `the CartScript compiler itself failed, which is a bug in it: ${error?.message ?? error}` }] };
  }
}

/** Compile the game in `gameDir` and update its .cartwheel folder. Returns the errors. */
export function buildGame(gameDir, compiler = compile) {
  if (!fs.existsSync(path.join(gameDir, "main.ts")))
    return [{ file: "main.ts", line: 0, column: 0, message: `there is no main.ts in ${gameDir}` }];

  const sources = {};
  for (const name of listSources(gameDir)) sources[name] = fs.readFileSync(path.join(gameDir, name), "utf8");
  const { errors, lua } = compileSafely(sources, compiler);

  const outDir = path.join(gameDir, ".cartwheel"), errorFile = path.join(outDir, "error.txt");
  if (errors.length) {
    const { file, line, message } = errors[0];
    writeIfChanged(errorFile, `${file}\n${line}\n${message}\n`);
    return errors;
  }
  for (const [name, text] of Object.entries(lua)) writeIfChanged(path.join(outDir, name), text);
  for (const name of listFiles(outDir, ".lua")) if (!Object.hasOwn(lua, name)) remove(path.join(outDir, name));
  remove(errorFile);
  return [];
}
