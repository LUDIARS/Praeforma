// @spec PF-LR §8.1 保存量
import type { fitImagesToStorage } from '../src/lib/revision-task-images.ts';
import type { ContractOf } from './contract-types.ts';

/** C-23: keep every image when the project stays within the limit, otherwise keep none and report the drop. */
export default {
  post: (result, images, usedBytes, limitBytes) => {
    const incoming = images.reduce((sum, image) => sum + image.byteLength, 0);
    if (usedBytes + incoming <= limitBytes) {
      return result.images === images && !result.dropped ? true : 'images within the limit were dropped';
    }
    return result.images.length === 0 && result.dropped === images.length > 0 ? true : 'images over the limit were kept';
  },
} satisfies ContractOf<typeof fitImagesToStorage>;
