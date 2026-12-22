/** Decode and budget the images of a live review submission (spec/feature/live-review.md §1, §2). */
import { LIVE_REVIEW_LIMITS, type LiveReviewImageType, type LiveReviewShot } from '../../../shared/live-review.ts';
import { imageSignatureMatches } from './revision-task-image-signature.ts';
import { AppError } from './errors.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:10c2c87c */
import augurContract_32a26452 from '../../contracts/revision-task-images.contract.ts'; /* augur-inject:contract-predicate:82593fbe */
import augurContract_18e155f7 from '../../contracts/revision-task-storage.contract.ts'; /* augur-inject:contract-predicate:467618c3 */

export interface DecodedShotImage { shotId: string; contentType: LiveReviewImageType; dataBase64: string; byteLength: number }

const invalid = (code: string, shotId?: string): AppError =>
  AppError.badRequest('invalid_live_review', { code, ...(shotId ? { shotId } : {}) });

/** Decodes each shot image, checks the leading bytes and the decoded sizes. Throws 400 on a violation. */
export function decodeSubmissionImages(shots: readonly LiveReviewShot[]): DecodedShotImage[] {
  const images: DecodedShotImage[] = [];
  let total = 0;
  for (const shot of shots) {
    if (!shot.image) continue;
    const bytes = Buffer.from(shot.image.dataBase64, 'base64');
    if (bytes.length > LIVE_REVIEW_LIMITS.imageBytes) throw invalid('image_too_large', shot.id);
    if (!imageSignatureMatches(shot.image.contentType, bytes)) throw invalid('image_signature_mismatch', shot.id);
    total += bytes.length;
    images.push({ shotId: shot.id, contentType: shot.image.contentType, dataBase64: shot.image.dataBase64, byteLength: bytes.length });
  }
  if (total > LIVE_REVIEW_LIMITS.imagesBytesPerSubmission) throw invalid('images_too_large');
  return images;
}
// @ts-expect-error augur-inject
decodeSubmissionImages = contract(decodeSubmissionImages, { ...augurContract_32a26452, contractId: 'C-22', mode: 'observe', sample: 1, where: 'server/src/lib/revision-task-images.ts:12', rule: 'contract-wrap', id: '32a26452' }); /* augur-inject:contract-wrap:32a26452 */

/** Keeps every image when the project stays within its storage limit; otherwise keeps none so the annotations still register. */
export function fitImagesToStorage(images: DecodedShotImage[], usedBytes: number, limitBytes: number):
  { images: DecodedShotImage[]; dropped: boolean } {
  const incoming = images.reduce((sum, image) => sum + image.byteLength, 0);
  if (usedBytes + incoming <= limitBytes) return { images, dropped: false };
  return { images: [], dropped: images.length > 0 };
}
// @ts-expect-error augur-inject
fitImagesToStorage = contract(fitImagesToStorage, { ...augurContract_18e155f7, contractId: 'C-23', mode: 'observe', sample: 1, where: 'server/src/lib/revision-task-images.ts:28', rule: 'contract-wrap', id: '18e155f7' }); /* augur-inject:contract-wrap:18e155f7 */
