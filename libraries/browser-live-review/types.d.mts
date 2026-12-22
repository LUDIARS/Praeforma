/** Shared types of the live review library (design §7, §8.5, §17.3). */

/** `[x, y, w, h]` normalized to 0..10000. */
export type NormalizedRect = [number, number, number, number];
/** Client rect in CSS px. */
export interface ClientRect { x: number; y: number; width: number; height: number }
/** Drawing viewport (§6.3) in client CSS px; `scale` is the device pixel ratio or the app's scale. */
export interface Viewport extends ClientRect { scale?: number }

export interface LiveReviewTarget {
  kind: 'ui' | 'actor' | 'object' | 'dom';
  id?: string;
  path?: string;
  label?: string;
  attrs?: Record<string, unknown>;
}

/** A boundary the selection snaps to. `hostRect` / `hostUnit` are the app's own coordinates before moving (§17.2). */
export interface Boundary {
  rect: ClientRect;
  target: LiveReviewTarget;
  element?: Element;
  hostRect?: [number, number, number, number];
  hostUnit?: string;
}

export interface LiveReviewScene { layoutId?: string; frameId?: string; name?: string }
export interface JumpTarget { id: string; label?: string; layoutId?: string }
export type InputCaptureMode = 'none' | 'pointer' | 'all';

/** Rect returned by `layout.apply` in the app's own coordinate system; null = refused (EG-LR-10). */
export interface HostRect { unit: string; rect: [number, number, number, number] }

export interface LayoutHost {
  editable(target: Boundary): boolean;
  apply(target: Boundary, rect: ClientRect): HostRect | null;
  revert(target: Boundary | string): void;
}

/** Everything is optional; a missing member disables its feature with a reason in the UI. */
export interface LiveReviewHost {
  /** Pause the world. Return false when the app cannot pause. */
  pause?(): boolean | void;
  resume?(): void;
  isPaused?(): boolean;
  jumpTargets?(): JumpTarget[];
  jump?(id: string): boolean | Promise<boolean>;
  /** Frame without the review UI (Blob or canvas). No capture → submissions without images. */
  capture?(): Promise<Blob | HTMLCanvasElement | OffscreenCanvas | null> | Blob | HTMLCanvasElement | null;
  /** Boundaries under a client point, inner → outer (apps that draw everything on one canvas). */
  boundariesAt?(x: number, y: number): Boundary[];
  scene?(): LiveReviewScene | undefined;
  viewport?(): Viewport | undefined;
  /** Input arbitration (§5.4): while `all`, the app ignores its own key / pointer handling and does not preventDefault. */
  setInputCapture?(mode: InputCaptureMode): void;
  layout?: LayoutHost;
}

export interface LiveReviewApp {
  name: string;
  build?: string;
  /** Lowercase, 32 chars at most. Default `web`. */
  platform?: string;
  /** Default `web`. */
  engine?: 'ergo' | 'web' | 'unity' | 'other';
}

export type LiveReviewAnnotation =
  | { id: string; shotId: string; kind: 'select'; note: string; rect: NormalizedRect; target?: LiveReviewTarget }
  | { id: string; shotId: string; kind: 'pen'; note: string; strokes: number[][] }
  | { id: string; shotId: string; kind: 'layout'; note: string; target: LiveReviewTarget; rect: NormalizedRect; toRect: NormalizedRect;
      host?: { unit: string; from: number[]; to: number[] } };

export interface DraftShot {
  id: string;
  scene?: LiveReviewScene;
  viewport: { width: number; height: number; scale: number };
  frame?: number;
  worldTime?: number;
  paused?: boolean;
  pauseEpoch?: number | null;
  layoutVersion?: number;
  layout: boolean;
}

export interface Draft {
  shots: DraftShot[];
  annotations: LiveReviewAnnotation[];
  nextShot: number;
  nextAnnotation: number;
}

export type SendOutcome = 'done' | 'failed' | 'config' | 'retry';

export interface OutboxEntry {
  id: string;
  url: string;
  bytes: Uint8Array;
  createdAt: string;
  state: 'pending' | 'failed' | 'config';
  attempts: number;
  nextAt: number;
  reason: string;
}
