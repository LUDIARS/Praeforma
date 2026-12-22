/**
 * Observation points of the browser live review library (libraries/browser-live-review, spec/feature/live-review.md §7).
 *
 * The library ships as dependency-free ES modules loaded without a build, so Augur's contract-wrap cannot be
 * injected into it (the injection imports `@ludiars/log-weaver`). These thin pass-throughs carry the
 * contracts C-30〜C-44 instead; the server tests call the library through them. Nothing in the server routes uses them.
 */
import * as lib from '../../../libraries/browser-live-review/core.mjs';
import type {
  ClientRect, ElementLike, LayoutInput, LiveReviewAnnotation, NormalizedRect, SubmissionInput, Viewport,
} from '../../../libraries/browser-live-review/core.mjs';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:4ec12e10 */
import augurContract_128d1c08 from '../../contracts/browser-live-review-simplify.contract.ts'; /* augur-inject:contract-predicate:4afd1d48 */
import augurContract_d9bf393c from '../../contracts/browser-live-review-rect.contract.ts'; /* augur-inject:contract-predicate:34bae9d9 */
import augurContract_7f318265 from '../../contracts/browser-live-review-dom-target.contract.ts'; /* augur-inject:contract-predicate:0f3a3c9b */
import augurContract_ff565761 from '../../contracts/browser-live-review-submission.contract.ts'; /* augur-inject:contract-predicate:237ac0f1 */
import augurContract_12929650 from '../../contracts/browser-live-review-send-status.contract.ts'; /* augur-inject:contract-predicate:449e75a8 */
import augurContract_424daa68 from '../../contracts/browser-live-review-retry.contract.ts'; /* augur-inject:contract-predicate:fadcc851 */
import augurContract_ffb05e88 from '../../contracts/browser-live-review-outbox.contract.ts'; /* augur-inject:contract-predicate:ae6a8274 */
import augurContract_43c92cf0 from '../../contracts/browser-live-review-layout.contract.ts'; /* augur-inject:contract-predicate:3e9cb51f */
import augurContract_50cde0db from '../../contracts/browser-live-review-transform.contract.ts'; /* augur-inject:contract-predicate:f703dd73 */
import augurContract_cc1a524e from '../../contracts/browser-live-review-input-capture.contract.ts'; /* augur-inject:contract-predicate:37381897 */
import augurContract_2eb01a34 from '../../contracts/browser-live-review-endpoint.contract.ts'; /* augur-inject:contract-predicate:21927a1a */
import augurContract_db5cabf8 from '../../contracts/browser-live-review-images.contract.ts'; /* augur-inject:contract-predicate:555f821e */
import augurContract_12881295 from '../../contracts/browser-live-review-bridge-json.contract.ts'; /* augur-inject:contract-predicate:7383b30e */
import augurContract_6fd4d949 from '../../contracts/browser-live-review-bridge-capture.contract.ts'; /* augur-inject:contract-predicate:a1c62c90 */
import augurContract_63e9aafd from '../../contracts/browser-live-review-bridge-layout.contract.ts'; /* augur-inject:contract-predicate:4e4233c1 */

/** RDP simplification of a flat px polyline (§7: 1.5 px at capture time). */
export function simplifyStroke(points: number[], tolerance: number): number[] {
  return lib.simplifyStroke(points, tolerance);
}
// @ts-expect-error augur-inject
simplifyStroke = contract(simplifyStroke, { ...augurContract_128d1c08, contractId: 'C-30', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:14', rule: 'contract-wrap', id: '128d1c08' }); /* augur-inject:contract-wrap:128d1c08 */

/** Client rect → `[x, y, w, h]` normalized to 0..10000 inside the viewport, or null. */
export function normalizeRect(rect: ClientRect, viewport: Viewport): NormalizedRect | null {
  return lib.normalizeRect(rect, viewport);
}
// @ts-expect-error augur-inject
normalizeRect = contract(normalizeRect, { ...augurContract_d9bf393c, contractId: 'C-31', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:19', rule: 'contract-wrap', id: 'd9bf393c' }); /* augur-inject:contract-wrap:d9bf393c */

/** DOM `target` with the §1 attrs (no input values, no text from inputs and editable regions). */
export function describeDomTarget(element: ElementLike): ReturnType<typeof lib.describeDomTarget> {
  return lib.describeDomTarget(element);
}
// @ts-expect-error augur-inject
describeDomTarget = contract(describeDomTarget, { ...augurContract_7f318265, contractId: 'C-32', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:24', rule: 'contract-wrap', id: '7f318265' }); /* augur-inject:contract-wrap:7f318265 */

/** The `pf-live-review/1` body from a draft. */
export function buildSubmission(input: SubmissionInput): ReturnType<typeof lib.buildSubmission> {
  return lib.buildSubmission(input);
}
// @ts-expect-error augur-inject
buildSubmission = contract(buildSubmission, { ...augurContract_ff565761, contractId: 'C-33', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:29', rule: 'contract-wrap', id: 'ff565761' }); /* augur-inject:contract-wrap:ff565761 */

/** EG-LR-3 classification of a response status (0 = timeout / network error). */
export function classifySendStatus(status: number): ReturnType<typeof lib.classifySendStatus> {
  return lib.classifySendStatus(status);
}
// @ts-expect-error augur-inject
classifySendStatus = contract(classifySendStatus, { ...augurContract_12929650, contractId: 'C-34', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:34', rule: 'contract-wrap', id: '12929650' }); /* augur-inject:contract-wrap:12929650 */

/** Backoff before resend number `attempt`. */
export function retryDelayMs(attempt: number): number {
  return lib.retryDelayMs(attempt);
}
// @ts-expect-error augur-inject
retryDelayMs = contract(retryDelayMs, { ...augurContract_424daa68, contractId: 'C-35', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:39', rule: 'contract-wrap', id: '424daa68' }); /* augur-inject:contract-wrap:424daa68 */

/** Outbox admission (20 entries / 64 MiB including the new body). */
export function checkOutboxAdmission(entries: Array<{ bytes: Uint8Array }>, newBytes: number): ReturnType<typeof lib.checkOutboxAdmission> {
  return lib.checkOutboxAdmission(entries, newBytes);
}
// @ts-expect-error augur-inject
checkOutboxAdmission = contract(checkOutboxAdmission, { ...augurContract_ffb05e88, contractId: 'C-36', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:44', rule: 'contract-wrap', id: 'ffb05e88' }); /* augur-inject:contract-wrap:ffb05e88 */

/** EG-LR-12 merge of a layout annotation. */
export function upsertLayoutAnnotation(annotations: LiveReviewAnnotation[], input: LayoutInput, nextId: string): ReturnType<typeof lib.upsertLayoutAnnotation> {
  return lib.upsertLayoutAnnotation(annotations, input, nextId);
}
// @ts-expect-error augur-inject
upsertLayoutAnnotation = contract(upsertLayoutAnnotation, { ...augurContract_43c92cf0, contractId: 'C-37', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:49', rule: 'contract-wrap', id: '43c92cf0' }); /* augur-inject:contract-wrap:43c92cf0 */

/** createDomLayoutHost's transform: the original transform first, then translate(). */
export function composeTransform(original: string | null | undefined, dx: number, dy: number): string {
  return lib.composeTransform(original, dx, dy);
}
// @ts-expect-error augur-inject
composeTransform = contract(composeTransform, { ...augurContract_50cde0db, contractId: 'C-38', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:54', rule: 'contract-wrap', id: '50cde0db' }); /* augur-inject:contract-wrap:50cde0db */

/** Input arbitration mode handed to host.setInputCapture. */
export function inputCaptureMode(state: { redline: boolean; noteFocused: boolean; overToolbar: boolean }): ReturnType<typeof lib.inputCaptureMode> {
  return lib.inputCaptureMode(state);
}
// @ts-expect-error augur-inject
inputCaptureMode = contract(inputCaptureMode, { ...augurContract_cc1a524e, contractId: 'C-39', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:59', rule: 'contract-wrap', id: 'cc1a524e' }); /* augur-inject:contract-wrap:cc1a524e */

/** Destination check (§11 of the design: https, http only on loopback, no credentials / query / fragment). */
export function validateEndpoint(url: string, base?: string): string {
  return lib.validateEndpoint(url, base);
}
// @ts-expect-error augur-inject
validateEndpoint = contract(validateEndpoint, { ...augurContract_2eb01a34, contractId: 'C-40', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:64', rule: 'contract-wrap', id: '2eb01a34' }); /* augur-inject:contract-wrap:2eb01a34 */

/** Which shot images fit the 4 MiB budget (later shots dropped first). */
export function fitImagesToBudget(sizes: Array<number | null>, budget: number): boolean[] {
  return lib.fitImagesToBudget(sizes, budget);
}
// @ts-expect-error augur-inject
fitImagesToBudget = contract(fitImagesToBudget, { ...augurContract_db5cabf8, contractId: 'C-41', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:69', rule: 'contract-wrap', id: 'db5cabf8' }); /* augur-inject:contract-wrap:db5cabf8 */

/** What to do with an Ergo bridge JSON function's return value for a buffer of `capacity` bytes (§8.5). */
export function bridgeJsonStep(length: number, capacity: number): ReturnType<typeof lib.bridgeJsonStep> {
  return lib.bridgeJsonStep(length, capacity);
}
// @ts-expect-error augur-inject
bridgeJsonStep = contract(bridgeJsonStep, { ...augurContract_12881295, contractId: 'C-42', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:111', rule: 'contract-wrap', id: '12881295' }); /* augur-inject:contract-wrap:12881295 */

/** `ergo_lr_capture_poll`'s answer → ready / pending / failed (§8.5). */
export function captureStep(code: number, width: number, height: number): ReturnType<typeof lib.captureStep> {
  return lib.captureStep(code, width, height);
}
// @ts-expect-error augur-inject
captureStep = contract(captureStep, { ...augurContract_6fd4d949, contractId: 'C-43', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:116', rule: 'contract-wrap', id: '6fd4d949' }); /* augur-inject:contract-wrap:6fd4d949 */

/** `ergo_lr_layout_apply`'s `{unit,x,y,w,h}` → `{ unit, rect }` (§8.5, §17). */
export function layoutResultFromBridge(json: unknown): ReturnType<typeof lib.layoutResultFromBridge> {
  return lib.layoutResultFromBridge(json);
}
// @ts-expect-error augur-inject
layoutResultFromBridge = contract(layoutResultFromBridge, { ...augurContract_63e9aafd, contractId: 'C-44', mode: 'observe', sample: 1, where: 'server/src/lib/browser-live-review.ts:121', rule: 'contract-wrap', id: '63e9aafd' }); /* augur-inject:contract-wrap:63e9aafd */
