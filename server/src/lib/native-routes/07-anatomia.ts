import type { NativeArea } from './types.ts';

// Anatomia を待つのは C++ 側で 15 秒まで。転送の既定 (30 秒) に収まるので timeoutMs は要らない
export const anatomia: NativeArea = {
  area: '07-anatomia',
  routes: [
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/anatomia\/(?:domains|scene-proposals)$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/anatomia\/match$/ },
    { method: 'PUT', path: /^\/api\/projects\/[^/]+\/domain-definitions\/[^/]+$/ },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/unity-scene-specs\/[^/]+$/ },
    { method: 'PUT', path: /^\/api\/projects\/[^/]+\/unity-scene-specs\/[^/]+\/[^/]+$/ },
    { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/unity-scene-specs\/[^/]+\/[^/]+$/ },
  ],
};
