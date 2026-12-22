import type { Boundary, InputCaptureMode, LayoutHost, LiveReviewApp, LiveReviewHost } from './types.d.mts';

export type * from './types.d.mts';

interface MountCommon {
  app: LiveReviewApp;
  host?: LiveReviewHost;
  /** Pf scene for apps without `host.scene` (update with `setScene`). */
  layoutId?: string;
  /** Element whose rect is the viewport when `host.viewport` is missing (default: the window). */
  target?: Element;
  /** Where the shadow host is appended (default: document.body). */
  container?: Element;
  fetch?: typeof fetch;
  /** For tests; default globalThis.indexedDB. */
  indexedDB?: IDBFactory;
}

export interface MountDirect extends MountCommon {
  /** Pf URL: https, or http on loopback only. No credentials, query or fragment. */
  baseUrl: string;
  projectId: string;
  /** Called per request; never stored. */
  headers?: () => HeadersInit | Promise<HeadersInit>;
  submitUrl?: undefined;
}

export interface MountRelay extends MountCommon {
  /** Same-origin relay for the POST; baseUrl / projectId / headers are not used. */
  submitUrl: string;
  baseUrl?: string;
  projectId?: string;
  headers?: undefined;
}

export interface LiveReviewHandle {
  setScene(layoutId?: string): void;
  refreshJumpTargets(): void;
  destroy(): void;
}

export function mountPraeformaLiveReview(options: MountDirect | MountRelay): LiveReviewHandle;

export function createDomHost(options?: { document?: Document; exclude?: (element: Element) => boolean }): {
  boundariesAt(x: number, y: number): Boundary[];
};

export function createDomTimeHost(options?: { document?: Document }): { pause(): void; resume(): void; isPaused(): boolean };

export function createDomLayoutHost(options?: {
  resolve?: (target: Boundary) => Element | null;
  getComputedStyle?: (element: Element) => CSSStyleDeclaration;
}): LayoutHost;

/** Library feature → exported C function of Ergo's bridge (`ergo_lr_*`, `include/ergo/live_review/c_bridge.h`, design §5.4). */
export const ERGO_BRIDGE: Readonly<Record<
  'acquirePause' | 'releasePause' | 'isPaused' | 'jumpTargets' | 'jump' | 'boundariesAt' | 'scene' | 'viewport'
  | 'requestCapture' | 'captureSize' | 'captureCopy' | 'layoutEditable' | 'layoutApply' | 'layoutRevert' | 'setInputCapture', string>>;

export interface ErgoWasmHost extends LiveReviewHost {
  features: Record<'pause' | 'isPaused' | 'jump' | 'boundaries' | 'scene' | 'viewport' | 'capture' | 'layout' | 'inputCapture', boolean>;
}

export function createErgoWasmHost(Module: object, options: { canvas: HTMLCanvasElement; requestFrame?: (callback: () => void) => void }): ErgoWasmHost;

export type { InputCaptureMode };
