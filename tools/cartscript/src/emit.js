// Second pass: turn one checked TypeScript file into Lua 5.4.
//
// Every piece of Lua lands on the same line number as the TypeScript it came from,
// so the engine's error screen can point straight at the .ts file. The writer moves
// down to a node's line before writing it, and nothing ever adds a line of its own.
import ts from "typescript";

const K = ts.SyntaxKind;

const luaKeywords = new Set(("and break do else elseif end false for function goto if in local nil " +
  "not or repeat return then true until while").split(" "));

/** A lookup table without the names every JavaScript object has, such as toString. */
const lookup = entries => Object.assign(Object.create(null), entries);

// Engine functions and values, by their CartScript names.
const engineNames = lookup({
  button: "button", buttonPressed: "button_pressed", log: "log",
  background: "background", clear: "clear", rect: "rect",
  playSound: "play_sound", playMusic: "play_music", stopMusic: "stop_music",
  Component: "Component", Sprite: "Sprite", Collider: "Collider",
});

const mathNames = lookup({
  abs: "math.abs", atan2: "math.atan", ceil: "math.ceil", cos: "math.cos",
  floor: "math.floor", max: "math.max", min: "math.min", random: "math.random",
  sin: "math.sin", sqrt: "math.sqrt", tan: "math.tan",
});

const arrayMethods = lookup({ push: "__push", pop: "table.remove", removeAt: "__remove_at" });
const lifecycleNames = lookup({ onCollide: "on_collide", onDestroy: "on_destroy" });

// A game's variable with one of these names would hide something the Lua needs.
const reserved = new Set([...luaKeywords, ...Object.values(engineNames),
  "self", "object", "math", "table", "ipairs", "require"]);

// Lua's operator precedence. PRIMARY can be followed by '.', '[' or '('.
const OR = 1, AND = 2, COMPARE = 3, CONCAT = 8, ADD = 10, MULTIPLY = 11, UNARY = 12,
  POWER = 13, LITERAL = 15, PRIMARY = 20;

const binary = {
  [K.BarBarToken]: ["or", OR], [K.AmpersandAmpersandToken]: ["and", AND],
  [K.EqualsEqualsEqualsToken]: ["==", COMPARE], [K.ExclamationEqualsEqualsToken]: ["~=", COMPARE],
  [K.LessThanToken]: ["<", COMPARE], [K.LessThanEqualsToken]: ["<=", COMPARE],
  [K.GreaterThanToken]: [">", COMPARE], [K.GreaterThanEqualsToken]: [">=", COMPARE],
  [K.PlusToken]: ["+", ADD], [K.MinusToken]: ["-", ADD],
  [K.AsteriskToken]: ["*", MULTIPLY], [K.SlashToken]: ["/", MULTIPLY],
  [K.AsteriskAsteriskToken]: ["^", POWER],
};

// "a += b" is written out as "a = a + b".
const compound = {
  [K.PlusEqualsToken]: K.PlusToken, [K.MinusEqualsToken]: K.MinusToken,
  [K.AsteriskEqualsToken]: K.AsteriskToken, [K.SlashEqualsToken]: K.SlashToken,
};

// Lua allows 200 local variables per function. Stop a little earlier, with a clear message.
const MAX_LOCALS = 180;

const isAssignment = node => ts.isBinaryExpression(node)
  && (node.operatorToken.kind === K.EqualsToken || node.operatorToken.kind in compound);
const isStep = node => (ts.isPrefixUnaryExpression(node) || ts.isPostfixUnaryExpression(node))
  && (node.operator === K.PlusPlusToken || node.operator === K.MinusMinusToken);
const skipParens = node => { while (ts.isParenthesizedExpression(node)) node = node.expression; return node; };
const isExported = node => !!node.modifiers?.some(m => m.kind === K.ExportKeyword);
const unionParts = type => type.isUnion() ? type.types : [type];
const everyPart = (type, flags) => unionParts(type).every(part => part.flags & flags);

function quote(text) {
  return '"' + text.replace(/[\\"\x00-\x1f\x7f]/g, c => c === "\\" || c === '"' ? "\\" + c
    : c === "\n" ? "\\n" : "\\" + String(c.charCodeAt(0)).padStart(3, "0")) + '"';
}

const member = name => luaKeywords.has(name) ? `["${name}"]` : "." + name;
const luaName = name => reserved.has(name) ? "_cw_" + name : name;

/** The function (or file) whose code `node` runs in. Field values run later, like a function. */
function runsIn(node) {
  do node = node.parent;
  while (!ts.isFunctionLike(node) && !ts.isPropertyDeclaration(node) && !ts.isSourceFile(node));
  return node;
}

/** True if `continue` inside this loop body belongs to this loop. */
function hasContinue(node) {
  if (ts.isContinueStatement(node)) return true;
  if (ts.isIterationStatement(node, false) || ts.isFunctionLike(node)) return false;
  return !!ts.forEachChild(node, child => hasContinue(child) || undefined);
}

/**
 * Returns the Lua source for `file`. Calls report(node, message) for each problem;
 * the result is only usable if there were none. moduleOf(importDeclaration) gives the
 * name to pass to require().
 */
export function emitLua(file, { checker, isMain, isEngineFile, moduleOf, report }) {
  // ---- Writer ----
  const lineStarts = file.getLineStarts();
  let out = "", line = 0, labels = 0;
  const continueLabels = [];

  const write = text => { out += /\s$/.test(out) ? text.trimStart() : text; };

  function moveTo(position) {
    const target = file.getLineAndCharacterOfPosition(position).line;
    if (target <= line) return;
    out = out.replace(/[ \t]+$/, "") + "\n".repeat(target - line)
      + /^[ \t]*/.exec(file.text.slice(lineStarts[target]))[0];
    line = target;
  }
  const at = node => moveTo(node.getStart(file));
  const atEnd = node => moveTo(node.end - 1);    // the line of a closing bracket

  // ---- Types ----
  const typeOf = node => checker.getTypeAtLocation(node);
  const isString = type => everyPart(type, ts.TypeFlags.StringLike);
  const isNumber = type => everyPart(type, ts.TypeFlags.NumberLike);
  const isArray = type => unionParts(type).every(part => checker.isArrayType(part));
  const isFunction = type => unionParts(type).some(part => part.getCallSignatures().length > 0);

  /** Lua and JavaScript disagree about whether 0 and "" count as true, so rule them out. */
  function checkCondition(node) {
    const fine = ts.TypeFlags.Never | ts.TypeFlags.BooleanLike | ts.TypeFlags.Undefined | ts.TypeFlags.Void | ts.TypeFlags.Object;
    const type = typeOf(node);
    if (everyPart(type, fine)) return;
    const hint = isNumber(type) ? "Compare it, like: count > 0"
      : isString(type) ? "Compare it, like: name !== \"\"" : "Compare it with something, like: value !== undefined";
    report(node, `a condition must be true or false, but this is '${checker.typeToString(type)}'. ${hint}`);
  }

  function checkArrayItems(node, arrayType) {
    const item = checker.getIndexTypeOfType(arrayType, ts.IndexKind.Number);
    if (item && unionParts(item).some(part => part.flags & (ts.TypeFlags.Undefined | ts.TypeFlags.Void)))
      report(node, "arrays cannot hold undefined. Remove the item instead");
  }

  /** Checks that need types but do not produce any Lua. */
  function checkTypes(node) {
    if (ts.isArrayTypeNode(node) || ts.isTypeReferenceNode(node)) {
      const type = checker.getTypeFromTypeNode(node);
      if (checker.isArrayType(type)) checkArrayItems(node, type);
    }
    if (ts.isPropertySignature(node) && node.type && isFunction(checker.getTypeFromTypeNode(node.type)))
      report(node, "interfaces and object types hold only data. Put functions in a component");
    ts.forEachChild(node, checkTypes);
  }

  // ---- Names ----
  /** The symbol an identifier refers to when it is used as a value. */
  function symbolOf(node) {
    return ts.isShorthandPropertyAssignment(node.parent)
      ? checker.getShorthandAssignmentValueSymbol(node.parent) : checker.getSymbolAtLocation(node);
  }

  const isEngineSymbol = symbol => !!symbol?.declarations?.some(d => isEngineFile(d.getSourceFile()));

  // Every use of a variable, function or class as a value: symbol -> [identifier].
  const uses = new Map();
  (function collect(node) {
    if (ts.isTypeNode(node) && !ts.isExpressionWithTypeArguments(node)) return;
    if (ts.isInterfaceDeclaration(node) || ts.isTypeAliasDeclaration(node) || ts.isImportDeclaration(node)) return;
    if (ts.isIdentifier(node) && !(node.parent.name === node && !ts.isShorthandPropertyAssignment(node.parent))) {
      const symbol = symbolOf(node);
      if (symbol) uses.set(symbol, [...uses.get(symbol) ?? [], node]);
    }
    ts.forEachChild(node, collect);
  })(file);

  // Names already created at the start of their block, because a function above the
  // declaration mentions them. TypeScript allows that, but a Lua local starts at its line.
  const created = new Set();

  function createEarly(statements) {
    const names = [];
    let count = 0;
    const consider = (declaration, visibleFrom) => {
      count++;
      const symbol = checker.getSymbolAtLocation(declaration.name);
      const isGlobal = isMain && isEntry(declaration);
      for (const use of uses.get(symbol) ?? []) {
        if (use.pos >= visibleFrom) continue;
        if (use.pos < declaration.pos && runsIn(use) === runsIn(declaration))
          report(use, `'${use.text}' is used before it is declared. Move its declaration above this line`);
        if (isGlobal || created.has(symbol)) continue;
        names.push(luaName(declaration.name.text));
        created.add(symbol);
      }
    };
    for (const node of statements) {
      if (ts.isVariableStatement(node)) for (const d of node.declarationList.declarations) consider(d, d.end);
      else if (ts.isFunctionDeclaration(node) || ts.isClassDeclaration(node)) consider(node, node.pos);
    }
    if (count > MAX_LOCALS)
      report(statements[0], `too many variables, functions and classes in one place (the limit is ${MAX_LOCALS}). Move some to another file`);
    if (names.length) write(`local ${names.join(", ")}; `);
  }

  const localPrefix = name => created.has(checker.getSymbolAtLocation(name)) ? "" : "local ";
  const isEntry = node => ts.isFunctionDeclaration(node) && node.parent === file && isExported(node);

  // ---- Expressions ----
  function precedence(node) {
    node = skipParens(node);
    if (ts.isBinaryExpression(node)) {
      const operator = node.operatorToken.kind;
      if (operator === K.PercentToken) return PRIMARY;
      return operator === K.PlusToken && isString(typeOf(node)) ? CONCAT : binary[operator]?.[1] ?? 0;
    }
    if (ts.isTemplateExpression(node)) {
      const parts = templateParts(node);
      return parts.length > 1 ? CONCAT
        : typeof parts[0] === "string" ? LITERAL
        : isString(typeOf(parts[0])) ? precedence(parts[0]) : PRIMARY;
    }
    if (ts.isPrefixUnaryExpression(node) || isLength(node)) return UNARY;
    if (ts.isLiteralExpression(node) || ts.isArrayLiteralExpression(node)
      || ts.isObjectLiteralExpression(node) || ts.isArrowFunction(node)
      || node.kind === K.TrueKeyword || node.kind === K.FalseKeyword) return LITERAL;
    return PRIMARY;
  }

  /** Write a value, in brackets if it binds less tightly than `minimum`. */
  function value(node, minimum = 0) {
    node = skipParens(node);
    at(node);
    if (precedence(node) < minimum) {
      write("(");
      bare(node);
      write(")");
    } else bare(node);
  }

  function list(nodes, writeItem = node => value(node)) {
    nodes.forEach((node, i) => {
      if (i) write(", ");
      writeItem(node);
    });
  }

  function isLength(node) {
    if (!ts.isPropertyAccessExpression(node) || node.name.text !== "length") return false;
    const type = typeOf(node.expression);
    return isArray(type) || isString(type);
  }

  const templateParts = node => [node.head.text, ...node.templateSpans.flatMap(s => [s.expression, s.literal.text])]
    .filter(part => part !== "");

  /** One operand of Lua's "..", which would print 3.0 where JavaScript prints 3. */
  function textValue(node, minimum) {
    const type = typeOf(node);
    if (isString(type)) return value(node, minimum);
    if (!everyPart(type, ts.TypeFlags.StringLike | ts.TypeFlags.NumberLike | ts.TypeFlags.BooleanLike))
      report(node, `only text, numbers and true/false can be put into text, but this is '${checker.typeToString(type)}'`);
    at(node);
    write("__str(");
    value(node);
    write(")");
  }

  function identifier(node) {
    if (node.text === "undefined") return write("nil");
    const symbol = symbolOf(node);
    if (!isEngineSymbol(symbol)) return write(luaName(node.text));
    if (engineNames[node.text]) return write(engineNames[node.text]);
    report(node, node.text === "GameObject" ? "create a GameObject with 'new GameObject(x, y)'"
      : `'${node.text}' cannot be used as a value here`);
  }

  const isMethod = node => {
    const declarations = checker.getSymbolAtLocation(node.name)?.declarations ?? [];
    const methods = declarations.filter(ts.isMethodDeclaration).length;
    if (methods && methods < declarations.length)
      report(node, `'${node.name.text}' is a method in one class and a field in another. Make them the same`);
    return methods > 0;
  };

  function property(node) {
    const owner = skipParens(node.expression), name = node.name.text;
    if (isLength(node)) {
      write("#");
      return value(owner, PRIMARY);
    }
    if (ts.isIdentifier(owner) && owner.text === "Math" && isEngineSymbol(symbolOf(owner))) {
      if (name === "PI") return write("math.pi");
      return report(node, `call Math.${name}() directly`);
    }
    if (owner.kind === K.SuperKeyword) return report(node, "'super' can only be used to call a method, like: super.update()");
    if (isMethod(node) || isArray(typeOf(owner)))
      return report(node, `call '${name}()' directly, or wrap it: () => { ... }`);
    value(owner, PRIMARY);
    moveTo(node.name.getStart(file));
    write(member(name));
  }

  function checkItem(node) {
    if (!isArray(typeOf(node.expression)))
      report(node, "[ ] only works on arrays. Use '.name' for a field");
    const index = skipParens(node.argumentExpression);
    if (ts.isNumericLiteral(index) && !Number.isInteger(+index.text))
      report(index, "an array index must be a whole number");
  }

  function item(node) {
    checkItem(node);
    value(node.expression, PRIMARY);
    write("[");
    const index = skipParens(node.argumentExpression);
    if (ts.isNumericLiteral(index)) write(String(+index.text + 1));
    else {
      value(index, ADD);
      write(" + 1");
    }
    write("]");
  }

  function argumentsOf(node) {
    write("(");
    list(node.arguments ?? []);
    write(")");
  }

  function call(node) {
    const target = skipParens(node.expression);
    if (!ts.isPropertyAccessExpression(target)) {
      if (target.kind === K.SuperKeyword) return report(node, "'super()' is not needed. Components have no constructor");
      value(target, PRIMARY);
      return argumentsOf(node);
    }

    const owner = skipParens(target.expression), name = target.name.text;
    if (ts.isIdentifier(owner) && owner.text === "Math" && isEngineSymbol(symbolOf(owner))) {
      if (name === "round") {
        write("math.floor(");
        value(node.arguments[0], ADD);
        return write(" + 0.5)");
      }
      write(mathNames[name]);
      return argumentsOf(node);
    }
    if (isArray(typeOf(owner))) {
      write(arrayMethods[name] + "(");
      list([owner, ...node.arguments]);
      return write(")");
    }
    if (owner.kind === K.SuperKeyword) {
      let parent = node;
      while (!ts.isClassDeclaration(parent)) parent = parent.parent;
      const base = parent.heritageClauses[0].types[0].expression;
      const visible = checker.getSymbolsInScope(node, ts.SymbolFlags.Value | ts.SymbolFlags.Alias)
        .find(symbol => symbol.name === base.text);
      if (visible?.declarations?.[0] !== symbolOf(base)?.declarations?.[0])
        report(node, `'super' needs the class '${base.text}', but a variable here has the same name. Rename the variable`);
      value(base);
      write(`${member(methodName(target.name))}(self`);
      if (node.arguments.length) write(", ");
      list(node.arguments);
      return write(")");
    }
    if (isMethod(target)) {
      value(owner, PRIMARY);
      moveTo(target.name.getStart(file));
      write(":" + methodName(target.name));
      return argumentsOf(node);
    }
    property(target);
    argumentsOf(node);
  }

  function methodName(name) {
    if (luaKeywords.has(name.text)) report(name, `'${name.text}' is a reserved word in Lua. Choose another method name`);
    return lifecycleNames[name.text] ?? name.text;
  }

  function operation(node) {
    const kind = node.operatorToken.kind, left = node.left, right = node.right;
    if (kind === K.PercentToken) {               // Lua's own % rounds differently below zero
      write("math.fmod(");
      list([left, right]);
      return write(")");
    }
    if (kind === K.PlusToken && isString(typeOf(node))) {
      textValue(left, CONCAT);
      moveTo(node.operatorToken.getStart(file));
      write(" .. ");
      return textValue(right, CONCAT);
    }
    const [lua, level] = binary[kind];
    if (kind === K.BarBarToken || kind === K.AmpersandAmpersandToken) checkCondition(left);
    if (level === COMPARE && lua !== "==" && lua !== "~=") {
      const types = [typeOf(left), typeOf(right)];
      if (!types.every(isNumber) && !types.every(isString))
        report(node, `'${lua}' compares two numbers or two strings`);
    }
    // Lua reads a < b == c and a ^ b ^ c differently, so bracket the ambiguous side.
    value(left, level === COMPARE || level === POWER ? level + 1 : level);
    moveTo(node.operatorToken.getStart(file));
    write(` ${lua} `);
    value(right, level === POWER ? level : level + 1);
  }

  function bare(node) {
    if (typeOf(node).flags & ts.TypeFlags.Any)
      report(node, "the type of this is not known. Write a type after the variable name");
    if (isAssignment(node) || isStep(node))
      return report(node, "change a variable in its own statement, not inside another expression");

    switch (node.kind) {
      case K.Identifier: return identifier(node);
      case K.NumericLiteral:
        if (!Number.isFinite(+node.text)) report(node, "this number is too big");
        return write(node.text);
      case K.StringLiteral:
      case K.NoSubstitutionTemplateLiteral: return write(quote(node.text));
      case K.TrueKeyword: return write("true");
      case K.FalseKeyword: return write("false");
      case K.ThisKeyword: return write("self");
      case K.PropertyAccessExpression: return property(node);
      case K.ElementAccessExpression: return item(node);
      case K.CallExpression: return call(node);
      case K.BinaryExpression: return operation(node);

      case K.TemplateExpression:
        return templateParts(node).forEach((part, i, parts) => {
          if (i) write(" .. ");
          if (typeof part === "string") write(quote(part));
          else textValue(part, parts.length > 1 ? CONCAT : 0);
        });

      case K.PrefixUnaryExpression:
        if (node.operator === K.ExclamationToken) checkCondition(node.operand);
        write(node.operator === K.ExclamationToken ? "not " : "-");
        return value(node.operand, UNARY + 1);

      case K.NewExpression: {
        const target = skipParens(node.expression);
        if (!ts.isIdentifier(target) || target.text !== "GameObject" || !isEngineSymbol(symbolOf(target)))
          return report(node, "only GameObject can be created with 'new'. Attach a component with: thing.add(Player)");
        write("object");
        return argumentsOf(node);
      }

      case K.ArrayLiteralExpression:
        checkArrayItems(node, typeOf(node));
        write("{");
        list(node.elements);
        atEnd(node);
        return write("}");

      case K.ObjectLiteralExpression:
        write(node.properties.length ? "{ " : "{");
        list(node.properties, field => {
          at(field);
          const content = field.initializer ?? field.name;
          if (isFunction(typeOf(content)))
            report(field, "object literals hold only data. Put functions in a component");
          const name = field.name.text;
          write(`${luaKeywords.has(name) ? `["${name}"]` : name} = `);
          value(content);
        });
        atEnd(node);
        return write(node.properties.length ? " }" : "}");

      case K.ArrowFunction:
        write("function");
        parameters(node);
        if (ts.isBlock(node.body)) block(node.body);
        else {
          write(" return ");
          value(node.body);
        }
        return write(" end");
    }
    report(node, `'${node.getText(file).slice(0, 40)}' is not supported here`);
  }

  // ---- Statements ----
  function parameters(node) {
    write("(");
    list(node.parameters, p => {
      at(p);
      write(luaName(p.name.text));
    });
    write(")");
    for (const p of node.parameters) {
      if (!p.initializer) continue;
      const name = luaName(p.name.text);
      write(` if ${name} == nil then ${name} = `);
      value(p.initializer);
      write(" end;");
    }
  }

  function statements(nodes) {
    createEarly(nodes);
    for (const node of nodes) statement(node);
  }

  /** The body of a function, loop or 'if', with the closing Lua keyword left to the caller. */
  function block(node) {
    write(" ");
    if (ts.isBlock(node)) {
      statements(node.statements);
      atEnd(node);
    } else statement(node);
  }

  /** A loop body. Lua has no 'continue', so jump to a label at the end instead. */
  function loopBody(node, needsOwnScope = false) {
    const label = hasContinue(node) ? `_cw_continue_${++labels}` : undefined;
    const wrap = needsOwnScope || label;
    continueLabels.push(label);
    if (wrap) write(" do");
    block(node);
    if (wrap) write(" end;");
    if (label) write(` ::${label}::`);
    continueLabels.pop();
  }

  /** Targets are written twice by "a += b", so they must not do anything themselves. */
  function hasCall(node) {
    return ts.isCallExpression(node) || ts.isNewExpression(node)
      || !!ts.forEachChild(node, child => hasCall(child) || undefined);
  }

  function assign(node, target = undefined) {
    const step = isStep(node), left = skipParens(step ? node.operand : node.left);
    const isItem = ts.isElementAccessExpression(left);
    const kind = step ? (node.operator === K.PlusPlusToken ? K.PlusToken : K.MinusToken)
      : compound[node.operatorToken.kind];
    at(node);
    if (isItem) {                                // checked while running: __set(list, index, value)
      checkItem(left);
      write("__set(");
      list([left.expression, left.argumentExpression]);
      write(", ");
    } else {
      if (target) write(target);
      else value(left);
      write(" = ");
    }
    newValue(node, left, kind);
    if (isItem) write(")");
  }

  /** The right side of an assignment. `kind` is the operator of "a += b", if there is one. */
  function newValue(node, left, kind) {
    if (kind === undefined) return value(node.right);

    const step = isStep(node);
    if (hasCall(left)) report(left, "store the result of the call in a variable first, then change that");
    const text = kind === K.PlusToken && !step && isString(typeOf(node));
    if (text) textValue(left, CONCAT);
    else value(left, binary[kind][1]);
    write(` ${text ? ".." : binary[kind][0]} `);
    if (step) write("1");
    else if (text) textValue(node.right, CONCAT);
    else value(node.right, binary[kind][1] + 1);
  }

  function variables(node) {
    for (const d of node.declarationList.declarations) {
      at(d);
      const prefix = localPrefix(d.name);
      write(prefix + luaName(d.name.text));
      if (d.initializer) {
        write(" = ");
        value(d.initializer);
      } else if (!prefix) write(" = nil");
      write("; ");
    }
  }

  function functionDeclaration(node) {
    const name = luaName(node.name.text);
    write(`${isMain && isEntry(node) ? "" : localPrefix(node.name)}function ${name}`);
    parameters(node);
    block(node.body);
    write(" end; ");
  }

  function classDeclaration(node) {
    const name = luaName(node.name.text), parent = node.heritageClauses[0].types[0].expression;
    let symbol = symbolOf(parent);
    if (symbol && symbol.flags & ts.SymbolFlags.Alias) symbol = checker.getAliasedSymbol(symbol);
    const parentClass = symbol?.declarations?.find(ts.isClassDeclaration);
    const extendsComponent = isEngineSymbol(symbol) && parent.text === "Component";
    if (!parentClass || (isEngineSymbol(symbol) && !extendsComponent))
      report(parent, "a class must extend Component, or a class that does");
    else if (!extendsComponent) {
      const grandparent = parentClass.heritageClauses?.[0].types[0].expression;
      if (!isEngineSymbol(grandparent && checker.getSymbolAtLocation(grandparent)))
        report(parent, `'${parent.text}' already extends another component. Only one level is allowed`);
    }

    write(`${localPrefix(node.name)}${name} = __class(${quote(node.name.text)}, `);
    value(parent);
    write("); ");

    const fields = node.members.filter(m => ts.isPropertyDeclaration(m) && m.initializer);
    if (fields.length) {
      at(fields[0]);
      write(`function ${name}.__init(self) `);
      if (!extendsComponent) {
        value(parent);
        write(".__init(self); ");
      }
      for (const field of fields) {
        at(field);
        write(`self${member(field.name.text)} = `);
        value(field.initializer);
        write("; ");
      }
      write("end; ");
    }
    for (const method of node.members.filter(ts.isMethodDeclaration)) {
      if (!method.body) {
        report(method, "a method needs a body, and only one version of it");
        continue;
      }
      at(method);
      write(`function ${name}:${methodName(method.name)}`);
      parameters(method);
      block(method.body);
      write(" end; ");
    }
    atEnd(node);
  }

  function ifStatement(node) {
    write("if ");
    for (;;) {
      checkCondition(node.expression);
      value(node.expression);
      write(" then");
      block(node.thenStatement);
      if (!node.elseStatement) break;
      if (!ts.isIfStatement(node.elseStatement)) {
        write(" else");
        block(node.elseStatement);
        break;
      }
      node = node.elseStatement;
      write(" elseif ");
    }
    write(" end; ");
  }

  /** The value of a whole number such as 10 or -1, or undefined for anything else. */
  function wholeNumber(node) {
    node = skipParens(node);
    const negative = ts.isPrefixUnaryExpression(node) && node.operator === K.MinusToken;
    const digits = negative ? skipParens(node.operand) : node;
    if (!ts.isNumericLiteral(digits) || !Number.isSafeInteger(+digits.text)) return undefined;
    return negative ? -digits.text : +digits.text;
  }

  function forStatement(node) {
    const { initializer, condition, incrementor } = node;
    const shape = "write the loop like: for (let i = 0; i < 10; i++), or use 'while'";
    const variable = initializer && ts.isVariableDeclarationList(initializer)
      && initializer.declarations.length === 1 ? initializer.declarations[0] : undefined;
    if (!variable?.initializer || !(initializer.flags & ts.NodeFlags.Let) || !isNumber(typeOf(variable.name))
      || !condition || !incrementor || !(isStep(incrementor) || isAssignment(incrementor)))
      return report(node, shape);
    const symbol = checker.getSymbolAtLocation(variable.name);
    const isVariable = other => ts.isIdentifier(skipParens(other)) && symbolOf(skipParens(other)) === symbol;
    if (!isVariable(isStep(incrementor) ? incrementor.operand : incrementor.left)) return report(incrementor, shape);
    checkCondition(condition);

    const name = luaName(variable.name.text);
    const inBody = (uses.get(symbol) ?? []).filter(use => use.pos >= node.statement.pos);
    const isChanged = inBody.some(use => {
      let outer = use.parent;
      while (ts.isParenthesizedExpression(outer)) outer = outer.parent;
      return isStep(outer) || (isAssignment(outer) && skipParens(outer.left) === use);
    });

    // The common case, for (let i = 0; i < 10; i++), is exactly a Lua numeric for.
    const from = wholeNumber(variable.initializer);
    const compare = ts.isBinaryExpression(condition) && isVariable(condition.left) ? condition.operatorToken.kind : 0;
    const limit = compare ? wholeNumber(condition.right) : undefined;
    const stepSize = isStep(incrementor) ? 1
      : incrementor.operatorToken.kind in compound ? wholeNumber(incrementor.right) : undefined;
    const stepKind = isStep(incrementor) ? incrementor.operator : incrementor.operatorToken.kind;
    const up = stepKind === K.PlusPlusToken || stepKind === K.PlusEqualsToken;
    const down = stepKind === K.MinusMinusToken || stepKind === K.MinusEqualsToken;
    const last = up && compare === K.LessThanToken ? limit - 1 : down && compare === K.GreaterThanToken ? limit + 1
      : (up && compare === K.LessThanEqualsToken) || (down && compare === K.GreaterThanEqualsToken) ? limit : undefined;
    if (!isChanged && from !== undefined && limit !== undefined && last !== undefined && stepSize > 0) {
      const stride = down ? -stepSize : stepSize;
      write(`for ${name} = ${from}, ${last}${stride === 1 ? "" : `, ${stride}`} do`);
      loopBody(node.statement);
      return write(" end; ");
    }

    // Otherwise a while loop. If a function in the loop remembers the variable, each
    // round needs its own copy, as in TypeScript.
    const remembered = (uses.get(symbol) ?? []).some(use => runsIn(use) !== runsIn(node));
    const counter = remembered ? `_cw_next_${++labels}` : name;
    write(`do local ${counter} = `);
    value(variable.initializer);
    if (remembered) {
      write(`; while true do local ${name} = ${counter}; if not `);
      value(condition, UNARY + 1);
      write(" then break end;");
    } else {
      write("; while ");
      value(condition);
      write(" do");
    }
    loopBody(node.statement, true);
    write(" ");
    assign(incrementor, counter);
    write("; end end; ");
  }

  function forOfStatement(node) {
    const variable = ts.isVariableDeclarationList(node.initializer) ? node.initializer.declarations[0] : undefined;
    if (!variable) return report(node.initializer, "declare the variable in the loop, like: for (const item of list)");
    if (!isArray(typeOf(node.expression))) report(node.expression, "'for..of' only works on arrays");
    write(`for _, ${luaName(variable.name.text)} in ipairs(`);
    value(node.expression);
    write(") do");
    loopBody(node.statement);
    write(" end; ");
  }

  function importDeclaration(node) {
    if (node.importClause.isTypeOnly) return;
    const module = moduleOf(node);
    for (const name of node.importClause.namedBindings.elements) {
      const target = checker.getAliasedSymbol(checker.getSymbolAtLocation(name.name));
      if (name.isTypeOnly || !(target.flags & ts.SymbolFlags.Value)) continue;
      at(name);
      write(`local ${luaName(name.name.text)} = require(${quote(module)})${member((name.propertyName ?? name.name).text)}; `);
    }
  }

  function statement(node) {
    at(node);
    switch (node.kind) {
      case K.VariableStatement: return variables(node);
      case K.FunctionDeclaration: return functionDeclaration(node);
      case K.ClassDeclaration: return classDeclaration(node);
      case K.IfStatement: return ifStatement(node);
      case K.ForStatement: return forStatement(node);
      case K.ForOfStatement: return forOfStatement(node);
      case K.ImportDeclaration: return importDeclaration(node);
      case K.BreakStatement: return write("break; ");
      case K.ContinueStatement: return write(`goto ${continueLabels.at(-1)}; `);
      case K.InterfaceDeclaration:
      case K.TypeAliasDeclaration:
      case K.EmptyStatement: return;

      case K.Block:
        write("do");
        block(node);
        return write(" end; ");

      case K.WhileStatement:
        checkCondition(node.expression);
        write("while ");
        value(node.expression);
        write(" do");
        loopBody(node.statement);
        return write(" end; ");

      case K.ReturnStatement:                    // "do" because Lua wants return to come last
        write("do return");
        if (node.expression) {
          write(" ");
          value(node.expression);
        }
        return write(" end; ");

      case K.ExpressionStatement: {
        const expression = skipParens(node.expression);
        if (isAssignment(expression) || isStep(expression)) assign(expression);
        else if (ts.isCallExpression(expression) || ts.isNewExpression(expression)) value(expression);
        else return report(node, "this line has no effect. Use 'if' to choose what to run");
        return write("; ");
      }
    }
    report(node, "this statement is not supported here");
  }

  // ---- The file ----
  checkTypes(file);
  statements(file.statements);
  moveTo(file.end);
  if (!isMain) {
    const names = file.statements.filter(isExported).flatMap(node =>
      ts.isVariableStatement(node) ? node.declarationList.declarations.map(d => d.name.text)
        : ts.isFunctionDeclaration(node) || ts.isClassDeclaration(node) ? [node.name.text] : []);
    write(`return { ${names.map(n => `${luaKeywords.has(n) ? `["${n}"]` : n} = ${luaName(n)}`).join(", ")} }`);
  }
  // Drop spaces at the ends of lines. Strings never contain a raw line break.
  return out.split("\n").map(text => text.trimEnd()).join("\n") + "\n";
}
