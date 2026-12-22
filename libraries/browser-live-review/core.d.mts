import type {
  Boundary, ClientRect, Draft, DraftShot, InputCaptureMode, LayoutHost, LiveReviewAnnotation, LiveReviewApp, LiveReviewHost,
  LiveReviewTarget, NormalizedRect, OutboxEntry, SendOutcome, Viewport,
} from './types.d.mts';

export type * from './types.d.mts';

export const LIMITS: Readonly<{
  shots: number; annotations: number; coordMax: number; strokesPerAnnotation: number; strokeLengthMin: number; strokeLengthMax: number;
  strokesPerSubmission: number; pointsPerSubmission: number; noteChars: number; targetTextChars: number; targetAttrsBytes: number;
  imageBytes: number; imagesBytesPerSubmission: number; bodyBytes: number;
}>;
export const CLIENT_LIMITS: Readonly<{
  strokePointsMax: number; simplifyTolerancePx: number; imageLongEdge: number; jpegQuality: number; captureTimeoutMs: number;
  outboxEntries: number; outboxBytes: number; retryInitialMs: number; retryMaxMs: number; requestTimeoutMs: number;
  responseBytes: number; domTextChars: number; domClasses: number;
}>;

export function toNormalized(value: number, size: number): number;
export function normalizePoint(px: number, py: number, viewport: Viewport): [number, number];
export function normalizeRect(rect: ClientRect, viewport: Viewport): NormalizedRect | null;
export function denormalizeRect(rect: NormalizedRect, viewport: Viewport): ClientRect;
export function rectsEqual(a: unknown, b: unknown): boolean;

export function simplifyStroke(points: number[], tolerance?: number): number[];
export function capStroke(points: number[], maxPoints?: number): number[];
export function strokeToNormalized(pointsPx: number[], viewport: Viewport, tolerance?: number): number[] | null;

/** Any element-shaped object (tagName, getAttribute, parentElement, children, childNodes). */
export type ElementLike = object;
export function cssPath(element: ElementLike): string;
export function describeDomTarget(element: ElementLike): LiveReviewTarget & { kind: 'dom'; id: string; path: string; label: string; attrs: Record<string, unknown> };
export function visibleText(element: ElementLike, max?: number): string;
export function isSensitiveElement(element: ElementLike): boolean;

export function createDraft(): Draft;
export function findShotFor(draft: Draft, context: { paused: boolean; pauseEpoch: number; layout: boolean; layoutVersion: number }): string | null;
export function addShot(draft: Draft, shot: Omit<DraftShot, 'id'>): { draft: Draft; shotId: string } | null;
export function addSelect(draft: Draft, input: { shotId: string; rect: NormalizedRect; target?: LiveReviewTarget; note?: string }): { draft: Draft; id: string } | null;
export function addPen(draft: Draft, input: { shotId: string; strokes: number[][]; note?: string }): { draft: Draft; id: string } | null;
export interface LayoutInput {
  shotId: string;
  target: LiveReviewTarget & { id: string };
  rect: NormalizedRect;
  toRect: NormalizedRect;
  host?: { unit: string; from: number[]; to: number[] };
  note?: string;
}
export type LayoutAction = 'added' | 'updated' | 'removed' | 'unchanged';
export function upsertLayoutAnnotation(annotations: LiveReviewAnnotation[], input: LayoutInput, nextId: string): { annotations: LiveReviewAnnotation[]; action: LayoutAction; id: string | null };
export function upsertLayout(draft: Draft, input: LayoutInput): { draft: Draft; action: LayoutAction; id: string | null } | null;
export function removeAnnotation(draft: Draft, id: string): { draft: Draft; removed: LiveReviewAnnotation | null };
export function eraseAt(draft: Draft, px: number, py: number, viewport: Viewport, radius: number): { draft: Draft; changed: boolean; reverted: LiveReviewAnnotation[] };
export function strokeTotals(annotations: LiveReviewAnnotation[]): { strokes: number; points: number };

export const LIVE_REVIEW_SCHEMA: 'pf-live-review/1';
export interface SubmissionInput {
  clientSubmissionId: string;
  createdAt: string;
  app: LiveReviewApp;
  shots: DraftShot[];
  annotations: LiveReviewAnnotation[];
  images?: Record<string, { contentType: 'image/jpeg' | 'image/png' | 'image/webp'; dataBase64: string }>;
}
export function buildSubmission(input: SubmissionInput): Record<string, unknown> & { schema: 'pf-live-review/1'; shots: Array<{ id: string }>; annotations: LiveReviewAnnotation[] };
export function serializeSubmission(submission: object): Uint8Array;
export function normalizeApp(app: LiveReviewApp): Required<Pick<LiveReviewApp, 'name' | 'platform' | 'engine'>> & { build?: string };
export function uuidV4(cryptoApi?: Crypto): string;

export function validateEndpoint(url: string, base?: string): string;
export function submissionEndpoint(options: { baseUrl?: string; projectId?: string; submitUrl?: string }, pageUrl?: string): string;
export function classifySendStatus(status: number): SendOutcome;
export function retryDelayMs(attempt: number): number;
export function pickResult(text: string): { task?: { id: string; title: string }; replayed?: boolean; warnings?: string[]; error?: string };

export function checkOutboxAdmission(entries: Array<Pick<OutboxEntry, 'bytes'>>, newBytes: number, limits?: { outboxEntries: number; outboxBytes: number }): { ok: true } | { ok: false; reason: 'count' | 'bytes' };
export interface OutboxStore {
  persistent: boolean;
  list(): Promise<OutboxEntry[]>;
  put(entry: OutboxEntry): Promise<void>;
  remove(id: string): Promise<void>;
  close(): void;
}
export interface SendResult { outcome: SendOutcome | 'rejected' | 'queued'; status?: number; task?: { id: string; title: string }; replayed?: boolean; warnings?: string[]; reason?: string }
export function createSender(options: {
  outbox: OutboxStore;
  url: string;
  send: (entry: OutboxEntry) => Promise<SendResult>;
  onChange?: (event: { entries: OutboxEntry[]; last: unknown }) => void;
  now?: () => number;
  timers?: { setTimeout: (callback: () => void, ms: number) => unknown; clearTimeout: (handle: unknown) => void };
}): {
  admission(byteLength: number): Promise<{ ok: boolean; reason?: string }>;
  submit(id: string, bytes: Uint8Array): Promise<SendResult>;
  resendAll(): Promise<void>;
  discard(id: string): Promise<void>;
  start(): void;
  refresh(): Promise<void>;
  dispose(): void;
};

export function fitImagesToBudget(sizes: Array<number | null>, budget?: number): boolean[];
export function fitSize(width: number, height: number, longEdge: number): { width: number; height: number };

export function composeTransform(original: string | null | undefined, dx: number, dy: number): string;
export function createDomLayoutHost(options?: {
  resolve?: (target: Boundary) => Element | null;
  getComputedStyle?: (element: Element) => { transform?: string; width?: string; height?: string };
}): LayoutHost;

export function inputCaptureMode(state: { redline: boolean; noteFocused: boolean; overToolbar: boolean }): InputCaptureMode;
export function createInputCaptureController(setInputCapture?: (mode: InputCaptureMode) => void): {
  readonly mode: InputCaptureMode;
  update(patch: Partial<{ redline: boolean; noteFocused: boolean; overToolbar: boolean }>): InputCaptureMode;
  reset(): InputCaptureMode;
};

export function createPauseControl(host: LiveReviewHost): {
  readonly canPause: boolean;
  readonly epoch: number;
  readonly paused: boolean;
  readonly pausedByOther: boolean;
  has(reason: string): boolean;
  acquire(reason: string): boolean;
  release(reason: string): void;
  releaseAll(): void;
};

/** Library feature → exported C function of Ergo's bridge (`ergo_lr_*`, design §5.4). */
export const ERGO_BRIDGE: Readonly<Record<
  'acquirePause' | 'releasePause' | 'isPaused' | 'jumpTargets' | 'jump' | 'boundariesAt' | 'scene' | 'viewport'
  | 'requestCapture' | 'captureSize' | 'captureCopy' | 'layoutEditable' | 'layoutApply' | 'layoutRevert' | 'setInputCapture', string>>;
/** `ERGO_LR_INPUT_CAPTURE_*` of Ergo's `c_bridge.h`. */
export const INPUT_CAPTURE_CODES: Readonly<Record<InputCaptureMode, 0 | 1 | 2>>;
export type BridgeJsonStep = { action: 'none' } | { action: 'read'; length: number } | { action: 'grow'; capacity: number };
/** A bridge JSON function's return value (length without the NUL) for a buffer of `capacity` bytes. */
export function bridgeJsonStep(length: number, capacity: number): BridgeJsonStep;
/** `ergo_lr_capture_poll`: 1 ready, 0 pending, -1 none / failed. */
export function captureStep(code: number, width: number, height: number): 'ready' | 'pending' | 'failed';
/** `ergo_lr_layout_apply`'s `{unit,x,y,w,h}` → `{ unit, rect: [x, y, w, h] }`, or null. */
export function layoutResultFromBridge(json: unknown): { unit: string; rect: [number, number, number, number] } | null;
/** Ergo (Emscripten) host adapter; only `capture()` touches the DOM (it returns a canvas). */
export function createErgoWasmHost(Module: object, options: {
  canvas: { getBoundingClientRect(): { left: number; top: number } };
  requestFrame?: (callback: () => void) => void;
}): LiveReviewHost & { features: ReturnType<typeof bridgeFeatures> };
export function bridgeFeatures(Module: object): Record<'pause' | 'isPaused' | 'jump' | 'boundaries' | 'scene' | 'viewport' | 'capture' | 'layout' | 'inputCapture', boolean>;

export function dragRect(rect: ClientRect, handle: string, dx: number, dy: number): ClientRect;
export function handlePoints(rect: ClientRect): Array<{ name: string; x: number; y: number }>;
export function snapAnchor(x: number, y: number, width: number, height: number): string;
