// @spec live-review §7 送信先の決まり
import type { validateEndpoint } from '../src/lib/browser-live-review.ts';
import type { ContractOf } from './contract-types.ts';

/** C-40: an accepted URL is https, or http on loopback, without credentials, query or fragment. */
export default {
  post: (href) => {
    const url = new URL(href);
    if (url.username || url.password || url.search || url.hash) return 'credentials, query or fragment accepted';
    if (url.protocol === 'https:') return true;
    return url.protocol === 'http:' && /^(localhost|127(?:\.\d{1,3}){3}|\[::1\])$/i.test(url.hostname) ? true : 'non-loopback http accepted';
  },
} satisfies ContractOf<typeof validateEndpoint>;
