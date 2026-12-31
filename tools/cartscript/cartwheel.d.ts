// Everything a CartScript game can use. There is no browser or Node library here:
// if it is not in this file, it does not exist on the console.

// ---- Drawing, input and audio ----

type ButtonName = "left" | "right" | "up" | "down" | "a" | "b" | "start";

type ColorName =
  | "black" | "white" | "gray" | "darkgray" | "lightgray" | "navy" | "blue"
  | "skyblue" | "cyan" | "green" | "darkgreen" | "lime" | "red" | "maroon"
  | "orange" | "gold" | "yellow" | "brown" | "pink" | "purple";

/** True while a virtual gamepad button is held down. */
declare function button(name: ButtonName): boolean;
/** True only on the first step of a press. */
declare function buttonPressed(name: ButtonName): boolean;
/** Print a space-separated line to the development terminal. */
declare function log(...values: unknown[]): void;
/** Set the color drawn behind all sprites from now on. */
declare function background(color: ColorName): void;
/** Fill the whole screen. Only works inside draw(). */
declare function clear(color: ColorName): void;
/** Draw a filled rectangle from its top-left corner. Only works inside draw(). */
declare function rect(x: number, y: number, w: number, h: number, color: ColorName): void;
/** Play a WAV file once, such as "assets/coin.wav". */
declare function playSound(path: string): void;
/** Play an OGG or 16-bit WAV file from the beginning. It loops unless `loop` is false. */
declare function playMusic(path: string, loop?: boolean): void;
declare function stopMusic(): void;

// ---- GameObjects and components ----

/** Something in the game world. (x, y) is its top-left corner; right and down are positive. */
declare class GameObject {
  constructor(x?: number, y?: number, tag?: string);
  x: number;
  y: number;
  /** Higher layers draw on top. A whole number, 0 by default. */
  layer: number;
  /** False pauses this object's updates, collisions and drawing. */
  active: boolean;
  tag?: string;
  /** Becomes false as soon as destroy() is called. */
  readonly alive: boolean;

  add(kind: typeof Sprite, props: SpriteProps): Sprite;
  add(kind: typeof Collider, props: ColliderProps): Collider;
  /** Attach a new component. `props` replace the starting values of its fields. */
  add<T extends Component>(kind: new () => T, props?: ComponentProps<T>): T;

  /** The attached component of exactly this class, or undefined. */
  get(kind: typeof Sprite): Sprite | undefined;
  get(kind: typeof Collider): Collider | undefined;
  get<T extends Component>(kind: new () => T): T | undefined;

  destroy(): void;
}

/** Extend this to write your own components, like MonoBehaviour in Unity. */
declare abstract class Component {
  /** The GameObject this component is attached to. */
  readonly object: GameObject;
  /** Runs once, before the first update(). */
  start?(): void;
  /** Runs 60 times a second. */
  update?(): void;
  /** Runs every step that this object's Collider overlaps another. */
  onCollide?(other: GameObject): void;
  onDestroy?(): void;
}

/** The fields of a component that add() can set: all but its functions and `object`. */
type ComponentProps<T> = {
  [K in keyof T as K extends keyof Component ? never
    : T[K] & {} extends (...args: never[]) => unknown ? never : K]?: T[K];
};

interface SpriteProps {
  /** A PNG path such as "assets/player.png". */
  image: string;
  visible?: boolean;
}

/** Draws a PNG at the object's position. */
declare class Sprite {
  private constructor();
  image: string;
  visible: boolean;
}

interface ColliderProps {
  w: number;
  h: number;
  ox?: number;
  oy?: number;
}

/** A rectangle that detects overlaps, offset from the object by (ox, oy). */
declare class Collider {
  private constructor();
  w: number;
  h: number;
  ox: number;
  oy: number;
}

// ---- The language itself ----

interface ReadonlyArray<T> {
  readonly length: number;
  readonly [index: number]: T;
  [Symbol.iterator](): Iterator<T>;
}

/** A list, counted from 0. */
interface Array<T> {
  readonly length: number;
  [index: number]: T;
  /** Add one item to the end. */
  push(item: T): void;
  /** Remove and return the last item. */
  pop(): T | undefined;
  /** Remove and return the item at `index`, moving later items down. */
  removeAt(index: number): T;
  [Symbol.iterator](): Iterator<T>;
}

interface String {
  /** The length in bytes, which is the number of characters for plain English text. */
  readonly length: number;
}

interface Math {
  readonly PI: number;
  abs(x: number): number;
  /** The angle of the point (x, y) in radians. Note that y comes first. */
  atan2(y: number, x: number): number;
  ceil(x: number): number;
  cos(x: number): number;
  floor(x: number): number;
  max(first: number, ...rest: number[]): number;
  min(first: number, ...rest: number[]): number;
  /** A random number from 0 up to, but not including, 1. */
  random(): number;
  round(x: number): number;
  sin(x: number): number;
  sqrt(x: number): number;
  tan(x: number): number;
}
declare const Math: Math;

// The type checker needs these names to exist. Games cannot use them.
interface Boolean {}
interface Number {}
interface Object {}
interface Function {}
interface CallableFunction {}
interface NewableFunction {}
interface IArguments {}
interface RegExp {}
interface SymbolConstructor { readonly iterator: unique symbol; }
declare const Symbol: SymbolConstructor;
interface Symbol {}
interface IteratorYieldResult<T> { done?: false; value: T; }
interface IteratorReturnResult<T> { done: true; value: T; }
type IteratorResult<T, R = unknown> = IteratorYieldResult<T> | IteratorReturnResult<R>;
interface Iterator<T, R = unknown, N = unknown> { next(value?: N): IteratorResult<T, R>; }
interface Iterable<T, R = unknown, N = unknown> { [Symbol.iterator](): Iterator<T, R, N>; }
