import type { NativeArea } from './types.ts';

// 本文の取得は Notion・Google を待つ。C++ は 300 秒 (undici の既定と同じ) で打ち切るので、転送はそれより少し長く待つ
// (先に打ち切ると Node 版が外部へもう一度取りに行く)
const CONTENT_TIMEOUT_MS = 310_000;

export const references: NativeArea = {
  area: '09-references',
  routes: [
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/references$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/references$/ },
    { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/references\/[^/]+$/ },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/references\/[^/]+\/content$/, timeoutMs: CONTENT_TIMEOUT_MS },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/feedback$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/feedback$/ },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/feedback\/[^/]+$/ },
    { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/feedback\/[^/]+$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/feedback\/[^/]+\/comments$/ },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/assets$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/assets$/ },
    { method: 'PUT', path: /^\/api\/projects\/[^/]+\/assets\/links$/ },
    { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/assets\/[^/]+$/ },
    { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/assets\/[^/]+$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/assets\/[^/]+\/presign$/ },
    { method: 'PUT', path: /^\/api\/projects\/[^/]+\/assets\/[^/]+\/upload-stub$/ },
  ],
};
