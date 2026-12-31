// First pass: allow only the syntax CartScript supports, and explain the rest.
// Anything not listed here is an error, so new TypeScript features stay out by default.
import ts from "typescript";

const K = ts.SyntaxKind;

const allowed = new Set([
  // Values
  K.Identifier, K.NumericLiteral, K.StringLiteral, K.NoSubstitutionTemplateLiteral,
  K.TemplateExpression, K.TemplateSpan, K.TemplateHead, K.TemplateMiddle, K.TemplateTail,
  K.TrueKeyword, K.FalseKeyword, K.ThisKeyword, K.SuperKeyword,
  K.ArrayLiteralExpression, K.ObjectLiteralExpression, K.PropertyAssignment,
  K.ShorthandPropertyAssignment, K.PropertyAccessExpression, K.ElementAccessExpression,
  K.CallExpression, K.NewExpression, K.ArrowFunction, K.EqualsGreaterThanToken,
  K.ParenthesizedExpression, K.PrefixUnaryExpression, K.PostfixUnaryExpression,
  K.BinaryExpression,
  // Statements
  K.VariableStatement, K.VariableDeclarationList, K.VariableDeclaration, K.ExpressionStatement,
  K.IfStatement, K.WhileStatement, K.ForStatement, K.ForOfStatement, K.Block,
  K.ReturnStatement, K.BreakStatement, K.ContinueStatement, K.EmptyStatement,
  K.FunctionDeclaration, K.Parameter, K.ClassDeclaration, K.HeritageClause,
  K.ExpressionWithTypeArguments, K.PropertyDeclaration, K.MethodDeclaration,
  K.ImportDeclaration, K.ImportClause, K.NamedImports, K.ImportSpecifier,
  K.InterfaceDeclaration, K.TypeAliasDeclaration, K.EndOfFileToken,
  // Types, which leave no trace in the Lua
  K.NumberKeyword, K.StringKeyword, K.BooleanKeyword, K.VoidKeyword, K.UndefinedKeyword,
  K.TypeReference, K.ArrayType, K.UnionType, K.LiteralType, K.ParenthesizedType,
  K.FunctionType, K.TypeLiteral, K.PropertySignature, K.TypeOperator, K.QuestionToken,
  // Modifiers
  K.ExportKeyword, K.PublicKeyword, K.PrivateKeyword, K.ProtectedKeyword,
  K.ReadonlyKeyword, K.OverrideKeyword,
]);

const operators = new Set([
  K.PlusToken, K.MinusToken, K.AsteriskToken, K.SlashToken, K.PercentToken,
  K.AsteriskAsteriskToken, K.EqualsToken, K.PlusEqualsToken, K.MinusEqualsToken,
  K.AsteriskEqualsToken, K.SlashEqualsToken, K.EqualsEqualsEqualsToken,
  K.ExclamationEqualsEqualsToken, K.LessThanToken, K.LessThanEqualsToken,
  K.GreaterThanToken, K.GreaterThanEqualsToken, K.AmpersandAmpersandToken, K.BarBarToken,
]);

const reasons = {
  [K.AnyKeyword]: "'any' turns off type checking. Write the real type instead",
  [K.UnknownKeyword]: "'unknown' is not supported. Write the real type instead",
  [K.NullKeyword]: "'null' is not supported. Use 'undefined' instead",
  [K.AsyncKeyword]: "'async' is not supported. Count frames in update() to wait for something",
  [K.AwaitExpression]: "'await' is not supported. Count frames in update() to wait for something",
  [K.YieldExpression]: "'yield' is not supported. Count frames in update() to wait for something",
  [K.AsteriskToken]: "generator functions are not supported",
  [K.DeleteExpression]: "'delete' is not supported. Set an optional field to undefined, or use removeAt() on an array",
  [K.ForInStatement]: "'for..in' is not supported. Use 'for (const item of list)'",
  [K.DoStatement]: "'do..while' is not supported. Use 'while'",
  [K.SwitchStatement]: "'switch' is not supported. Use 'if' and 'else if'",
  [K.ConditionalExpression]: "'a ? b : c' is not supported. Use 'if' and 'else'",
  [K.QuestionDotToken]: "'?.' is not supported. Check with 'if' first",
  [K.NonNullExpression]: "'!' after a value is not supported. Check with 'if' first",
  [K.ExclamationToken]: "'!:' is not supported. Give the field a starting value, or make it optional with '?:'",
  [K.AsExpression]: "'as' is not supported. Write a type after the variable name instead",
  [K.TypeAssertionExpression]: "type assertions are not supported. Write a type after the variable name instead",
  [K.SatisfiesExpression]: "'satisfies' is not supported",
  [K.TypeOfExpression]: "'typeof' is not supported. Give each variable one type",
  [K.FunctionExpression]: "'function' inside an expression is not supported. Use an arrow function: () => { ... }",
  [K.ClassExpression]: "a class must be declared on its own, like: class Player extends Component { ... }",
  [K.Constructor]: "constructors are not supported. Give fields starting values, or use start()",
  [K.GetAccessor]: "getters are not supported. Use a normal method",
  [K.SetAccessor]: "setters are not supported. Use a normal method",
  [K.StaticKeyword]: "'static' is not supported. Use a variable or function outside the class",
  [K.AbstractKeyword]: "'abstract' is not supported",
  [K.DeclareKeyword]: "'declare' is not supported",
  [K.DefaultKeyword]: "'export default' is not supported. Export by name, like: export class Enemy",
  [K.ExportAssignment]: "'export default' is not supported. Export by name, like: export class Enemy",
  [K.ExportDeclaration]: "write 'export' in front of the class, function or const instead",
  [K.NamespaceImport]: "'import *' is not supported. Import by name, like: import { Enemy } from \"./enemy\"",
  [K.EnumDeclaration]: "enums are not supported. Use a type like: type Mode = \"walk\" | \"jump\"",
  [K.ModuleDeclaration]: "namespaces are not supported. Use a separate file",
  [K.TryStatement]: "'try' is not supported. Errors pause the game and show where they happened",
  [K.ThrowStatement]: "'throw' is not supported",
  [K.ObjectBindingPattern]: "unpacking with { } is not supported. Use a separate variable for each value",
  [K.ArrayBindingPattern]: "unpacking with [ ] is not supported. Use a separate variable for each value",
  [K.SpreadElement]: "'...' is not supported",
  [K.SpreadAssignment]: "'...' is not supported",
  [K.DotDotDotToken]: "'...' is not supported. Take an array instead",
  [K.OmittedExpression]: "arrays cannot have gaps",
  [K.LabeledStatement]: "labels are not supported",
  [K.TypeParameter]: "generic types are not supported",
  [K.MethodSignature]: "interfaces and object types hold only data. Put functions in a component",
  [K.ComputedPropertyName]: "computed names are not supported",
  [K.PrivateIdentifier]: "'#' names are not supported. Use 'private' instead",
  [K.BigIntLiteral]: "bigint numbers are not supported",
  [K.RegularExpressionLiteral]: "regular expressions are not supported",
  [K.Decorator]: "decorators are not supported",
};

const operatorReasons = {
  [K.EqualsEqualsToken]: "use '===' instead of '=='",
  [K.ExclamationEqualsToken]: "use '!==' instead of '!='",
  [K.QuestionQuestionToken]: "'??' is not supported. Check for undefined with 'if'",
  [K.CommaToken]: "the comma operator is not supported. Write separate statements",
  [K.InstanceOfKeyword]: "'instanceof' is not supported. Check a tag, or use get()",
  [K.InKeyword]: "'in' is not supported",
};

const bannedNames = {
  arguments: "'arguments' is not supported. Name each parameter",
  eval: "'eval' is not supported",
  prototype: "'prototype' is not supported. Use 'class X extends Component'",
  Promise: "'Promise' is not supported. Count frames in update() to wait for something",
  globalThis: "'globalThis' is not supported. Export a value and import it instead",
  Symbol: "'Symbol' is not supported",
  _: "'_' is reserved for the engine. Choose another name",
  _ENV: "'_ENV' is reserved in Lua. Choose another name",
};

const internalTypes = {
  String: "string", Number: "number", Boolean: "boolean", Object: undefined,
  Function: "() => void", CallableFunction: undefined, NewableFunction: undefined,
  IArguments: undefined, RegExp: undefined, SymbolConstructor: undefined,
  Iterator: undefined, Iterable: undefined, IteratorResult: undefined, Math: undefined,
  IteratorYieldResult: undefined, IteratorReturnResult: undefined,
};

// Special method names, and what someone might type by mistake.
const lifecycle = ["start", "update", "onCollide", "onDestroy"];
const entryFunctions = ["update", "draw"];
const normalize = name => name.replaceAll("_", "").toLowerCase();

/** The correctly spelled name if `name` is a near miss such as "Update" or "on_collide". */
function misspelled(name, correct) {
  const match = correct.find(other => normalize(other) === normalize(name));
  return match === name ? undefined : match;
}

/** `file` is a ts.SourceFile. Calls report(node, message) for each problem. */
export function checkSyntax(file, isMain, report) {
  const isTopLevel = node => node.parent === file;

  function checkClass(node) {
    if (!isTopLevel(node)) report(node, "declare classes at the top level of the file, not inside a function or block");
    const parent = node.heritageClauses?.[0];
    if (parent?.token !== K.ExtendsKeyword)
      report(node.name ?? node, "a class must extend Component, like: class Player extends Component");
    else if (node.heritageClauses.length > 1) report(node.heritageClauses[1], "'implements' is not supported");
    else if (!ts.isIdentifier(parent.types[0].expression)) report(parent, "extend a class by its name");
    let method = false;
    for (const member of node.members) {
      if (ts.isMethodDeclaration(member)) method = true;
      else if (ts.isPropertyDeclaration(member) && method) report(member, "put fields before methods");
      if (!member.name || !ts.isIdentifier(member.name)) continue;
      const name = member.name.text, fixed = misspelled(name, lifecycle);
      const special = fixed ?? name;
      if (ts.isPropertyDeclaration(member) && lifecycle.includes(special))
        report(member.name, `'${special}' must be a method, not a field. Write it like: ${special}(${special === "onCollide" ? "other: GameObject" : ""}) { ... }`);
      else if (fixed) report(member.name, `'${name}' would never be called. Did you mean '${fixed}'?`);
      if (name === "object") report(member.name, "'object' is already the GameObject this component is attached to");
      if (member.questionToken && ts.isMethodDeclaration(member))
        report(member.name, "methods cannot be optional");
    }
  }

  function checkMainExports(node) {
    const exported = node.modifiers?.some(m => m.kind === K.ExportKeyword);
    if (ts.isFunctionDeclaration(node) && node.name) {
      const name = node.name.text, fixed = misspelled(name, entryFunctions);
      if (fixed) return report(node.name, `'${name}' would never be called. Did you mean 'export function ${fixed}()'?`);
      if (entryFunctions.includes(name)) {
        if (!exported) report(node.name, `write 'export function ${name}()' so the engine can call it`);
        if (node.parameters.length) report(node.parameters[0], `${name}() does not take any parameters`);
        return;
      }
    }
    if (exported && !ts.isInterfaceDeclaration(node) && !ts.isTypeAliasDeclaration(node))
      report(node, "main.ts can only export update() and draw(). Put shared code in another file");
  }

  function visit(node) {
    const children = () => ts.forEachChild(node, visit);
    if (!allowed.has(node.kind) && !(ts.isToken(node) && node.parent.operatorToken === node)) {
      const name = node.getText(file).split("\n", 1)[0].slice(0, 40);
      return report(node, reasons[node.kind] ?? `'${name}' is not supported in CartScript`);
    }

    switch (node.kind) {
      case K.Identifier:
        if (Object.hasOwn(bannedNames, node.text)) report(node, bannedNames[node.text]);
        else if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(node.text))
          report(node, "names can only use English letters, digits and '_'");
        else if (/^(__|_cw_)/.test(node.text)) report(node, "names starting with '__' or '_cw_' are reserved for the engine");
        else if (node.text === "undefined" && node.parent.name === node) report(node, "'undefined' cannot be used as a name");
        else if (node.text === "on_collide" || node.text === "on_destroy")
          report(node, `did you mean '${node.text === "on_collide" ? "onCollide" : "onDestroy"}'?`);
        break;

      case K.VariableDeclarationList:
        if ((node.flags & ts.NodeFlags.BlockScoped) === 0) report(node, "use 'let' or 'const' instead of 'var'");
        else if ((node.flags & ts.NodeFlags.BlockScoped) > ts.NodeFlags.Const) report(node, "'using' is not supported");
        break;

      case K.VariableStatement:
        if (node.modifiers?.length && !(node.declarationList.flags & ts.NodeFlags.Const))
          report(node, "only a 'const' can be exported. To share a changing value, export a function that returns it");
        break;

      case K.BinaryExpression: {
        const operator = node.operatorToken;
        if (!operators.has(operator.kind))
          return report(operator, operatorReasons[operator.kind] ?? `'${operator.getText(file)}' is not supported in CartScript`);
        break;
      }

      case K.PrefixUnaryExpression:
        if (node.operator === K.PlusToken || node.operator === K.TildeToken)
          report(node, `'${ts.tokenToString(node.operator)}' before a value is not supported`);
        break;

      case K.ForOfStatement:
        if (node.awaitModifier) return report(node, reasons[K.AwaitExpression]);
        break;

      case K.PropertyAssignment:
      case K.PropertySignature:
      case K.PropertyDeclaration:
      case K.MethodDeclaration:
        if (ts.isObjectLiteralExpression(node.parent) && ts.isMethodDeclaration(node))
          return report(node, "object literals hold only data. Put functions in a component");
        if (!ts.isIdentifier(node.name) && allowed.has(node.name.kind))
          return report(node.name, "write names without quotes or brackets");
        break;

      case K.Parameter:
        if (ts.isIdentifier(node.name) && node.name.text === "this") return report(node, "'this' cannot be a parameter");
        break;

      case K.FunctionDeclaration:
        if (!node.body) return report(node, "a function needs a body, and only one version of it");
        break;

      case K.ClassDeclaration:
        checkClass(node);
        break;

      case K.TypeReference:
        if (ts.isIdentifier(node.typeName) && Object.hasOwn(internalTypes, node.typeName.text)) {
          const better = internalTypes[node.typeName.text];
          return report(node, `the type '${node.typeName.text}' is not supported` + (better ? `. Use '${better}'` : ""));
        }
        break;

      case K.TypeOperator:
        if (node.operator !== K.ReadonlyKeyword) return report(node, `'${ts.tokenToString(node.operator)}' is not supported`);
        break;

      case K.ImportDeclaration: {
        const from = node.moduleSpecifier;
        if (!ts.isStringLiteral(from) || !/^\.\.?\//.test(from.text))
          return report(node, "packages cannot be imported, only files in this game, like: import { Enemy } from \"./enemy\"");
        if (!node.importClause) return report(node, "import something by name, like: import { Enemy } from \"./enemy\"");
        if (node.importClause.name) return report(node, "import by name with { }, like: import { Enemy } from \"./enemy\"");
        if (node.attributes) return report(node.attributes, "import attributes are not supported");
        const index = file.statements.indexOf(node);
        if (index > 0 && !ts.isImportDeclaration(file.statements[index - 1]))
          report(node, "put imports at the top of the file");
        break;
      }
    }
    if (isMain && isTopLevel(node) && node.kind !== K.EndOfFileToken) checkMainExports(node);
    children();
  }
  ts.forEachChild(file, visit);
}
