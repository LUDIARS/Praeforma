/** Test helpers for pf-live-review/1 submissions (not a test file itself). */
import type { LiveReviewSubmission } from '../../../../shared/live-review.ts';

export const JPEG_HEAD = [0xff, 0xd8, 0xff, 0xe0];
export const PNG_HEAD = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a];
export const WEBP_HEAD = [0x52, 0x49, 0x46, 0x46, 0, 0, 0, 0, 0x57, 0x45, 0x42, 0x50];

/** base64 of `size` bytes that start with `head`. */
export function imageBase64(head: number[], size = 64): string {
  const bytes = Buffer.alloc(size, 0x11);
  Buffer.from(head).copy(bytes);
  return bytes.toString('base64');
}

export function submission(over: Partial<LiveReviewSubmission> = {}): LiveReviewSubmission {
  return {
    schema: 'pf-live-review/1',
    clientSubmissionId: '0b6f8a52-1c2d-4e3f-8a9b-0c1d2e3f4a5b',
    createdAt: '2026-12-22T05:00:00.000Z',
    app: { name: 'AdventureCube', build: '1.4.0+abc123', platform: 'windows', engine: 'ergo' },
    shots: [{
      id: 's1', scene: { name: 'ホーム' }, viewport: { width: 1920, height: 1080, scale: 1 },
      frame: 12345, worldTime: 12.34, paused: true,
      image: { contentType: 'image/jpeg', dataBase64: imageBase64(JPEG_HEAD) },
    }],
    annotations: [
      { id: 'a1', shotId: 's1', kind: 'select', note: 'HP バーをもう少し左へ', rect: [120, 80, 2400, 300],
        target: { kind: 'ui', id: 'hud/hp_bar', path: 'hud/hp_bar', label: 'HP Bar', attrs: {} } },
      { id: 'a2', shotId: 's1', kind: 'pen', note: 'ここの余白を詰める', strokes: [[100, 200, 180, 260, 300, 240]] },
    ],
    ...over,
  };
}

/** UUID v4 with a numbered tail, for distinct submissions. */
export const submissionId = (n: number): string => `0b6f8a52-1c2d-4e3f-8a9b-${String(n).padStart(12, '0')}`;
