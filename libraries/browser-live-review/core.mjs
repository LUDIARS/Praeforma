/**
 * The pure parts of the library (no DOM), exported for tests and for hosts that build their own UI.
 */
export { LIMITS, CLIENT_LIMITS } from './limits.mjs';
export { normalizeRect, normalizePoint, denormalizeRect, toNormalized, rectsEqual } from './geometry.mjs';
export { simplifyStroke, capStroke, strokeToNormalized } from './simplify.mjs';
export { cssPath, describeDomTarget, visibleText, isSensitiveElement } from './selector.mjs';
export {
  createDraft, findShotFor, addShot, addSelect, addPen, upsertLayout, upsertLayoutAnnotation, removeAnnotation, eraseAt, strokeTotals,
} from './annotations.mjs';
export { buildSubmission, serializeSubmission, normalizeApp, uuidV4, LIVE_REVIEW_SCHEMA } from './submission.mjs';
export { validateEndpoint, submissionEndpoint, classifySendStatus, retryDelayMs, pickResult } from './transport.mjs';
export { checkOutboxAdmission } from './outbox.mjs';
export { createSender } from './sender.mjs';
export { fitImagesToBudget, fitSize } from './image.mjs';
export { composeTransform, createDomLayoutHost } from './dom-layout-host.mjs';
export { inputCaptureMode, createInputCaptureController } from './input-capture.mjs';
export { createPauseControl } from './pause-control.mjs';
export { bridgeFeatures, createErgoWasmHost } from './ergo-wasm-host.mjs';
export { ERGO_BRIDGE, INPUT_CAPTURE_CODES, bridgeJsonStep, captureStep, layoutResultFromBridge } from './ergo-bridge.mjs';
export { dragRect, handlePoints } from './tools/layout-tool.mjs';
export { snapAnchor } from './ui/settings.mjs';
