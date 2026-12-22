/** Leading-byte checks for live review images (spec/feature/live-review.md §1 image). */
import type { LiveReviewImageType } from '../../../shared/live-review.ts';

const startsWith = (bytes: Uint8Array, prefix: readonly number[], at = 0): boolean =>
  bytes.length >= at + prefix.length && prefix.every((value, index) => bytes[at + index] === value);

const JPEG = [0xff, 0xd8, 0xff];
const PNG = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a];
const RIFF = [0x52, 0x49, 0x46, 0x46];
const WEBP = [0x57, 0x45, 0x42, 0x50];

export function imageSignatureMatches(contentType: LiveReviewImageType, bytes: Uint8Array): boolean {
  if (contentType === 'image/jpeg') return startsWith(bytes, JPEG);
  if (contentType === 'image/png') return startsWith(bytes, PNG);
  return startsWith(bytes, RIFF) && startsWith(bytes, WEBP, 8);
}
