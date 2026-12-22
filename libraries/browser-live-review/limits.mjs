/**
 * Limits of the `pf-live-review/1` contract (design §7) and of the client (§6.3, §5.3, §11).
 *
 * LIMITS mirrors `LIVE_REVIEW_LIMITS` in shared/live-review.ts (the server validation). This library is
 * loaded without a build, so it cannot import the TypeScript file; the server test
 * `browser-live-review-pure.test.ts` checks that every key here has the same value there.
 */
export const LIMITS = Object.freeze({
  shots: 8,
  annotations: 64,
  coordMax: 10000,
  strokesPerAnnotation: 32,
  strokeLengthMin: 4,
  strokeLengthMax: 1024,
  strokesPerSubmission: 256,
  pointsPerSubmission: 16384,
  noteChars: 2000,
  targetTextChars: 512,
  targetAttrsBytes: 2048,
  imageBytes: 1024 * 1024,
  imagesBytesPerSubmission: 4 * 1024 * 1024,
  bodyBytes: 8 * 1024 * 1024,
});

/** Client-only limits. Sources: §6.3 (images, strokes), §5.3 EG-LR-3 (outbox, retry), §5.2 (capture), §11 (network), §7 (DOM attrs). */
export const CLIENT_LIMITS = Object.freeze({
  strokePointsMax: LIMITS.strokeLengthMax / 2,
  simplifyTolerancePx: 1.5,
  imageLongEdge: 1280,
  jpegQuality: 0.8,
  captureTimeoutMs: 2000,
  outboxEntries: 20,
  outboxBytes: 64 * 1024 * 1024,
  retryInitialMs: 5000,
  retryMaxMs: 60 * 60 * 1000,
  requestTimeoutMs: 10000,
  responseBytes: 64 * 1024,
  domTextChars: 80,
  domClasses: 8,
});
