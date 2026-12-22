// @spec PF-LR §7 image
import type { decodeSubmissionImages } from '../src/lib/revision-task-images.ts';
import { imageSignatureMatches } from '../src/lib/revision-task-image-signature.ts';
import type { ContractOf } from './contract-types.ts';

const MIB = 1024 * 1024;

/** C-22: one decoded image per shot with an image, signature matches, each ≤ 1 MiB and total ≤ 4 MiB. */
export default {
  post: (images, shots) => {
    const withImage = shots.filter((shot) => shot.image);
    if (images.length !== withImage.length) return 'image count differs from shots with an image';
    let total = 0;
    for (const image of images) {
      const shot = withImage.find((item) => item.id === image.shotId);
      if (!shot || shot.image?.contentType !== image.contentType) return `image ${image.shotId} does not match its shot`;
      const bytes = Buffer.from(image.dataBase64, 'base64');
      if (bytes.length !== image.byteLength) return `byteLength of ${image.shotId} is wrong`;
      if (bytes.length > MIB) return `image ${image.shotId} exceeds 1 MiB`;
      if (!imageSignatureMatches(image.contentType, bytes)) return `signature of ${image.shotId} does not match`;
      total += bytes.length;
    }
    return total <= 4 * MIB ? true : 'images exceed 4 MiB in total';
  },
} satisfies ContractOf<typeof decodeSubmissionImages>;
