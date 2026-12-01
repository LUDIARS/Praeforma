import { isDeepStrictEqual } from 'node:util';

export default {
  post: (result: boolean, before: unknown, after: unknown): boolean => {
    const oldLock = before as { packages: Record<string, { dependencies?: Record<string, string> }> };
    const newLock = after as typeof oldLock;
    const expected = structuredClone(oldLock);
    const dompurifyPackage = expected.packages['node_modules/dompurify'];
    if (!dompurifyPackage || oldLock.packages['node_modules/mermaid']?.dependencies?.['dompurify'] !== '^3.3.3') {
      return result === false;
    }
    Object.assign(dompurifyPackage, {
      version: '3.4.18',
      resolved: 'https://registry.npmjs.org/dompurify/-/dompurify-3.4.18.tgz',
      integrity: 'sha512-ofe3wI/uNm68HInABYFJYqQxRw1EaKAjNdrFVKqjUY+UZurvNd2L/HuQe097s/4RivWiZyP6tT7aoT8atjfhwg==',
    });
    return result === isDeepStrictEqual(expected, newLock);
  },
};
