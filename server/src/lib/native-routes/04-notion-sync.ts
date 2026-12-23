import type { NativeArea } from './types.ts';

// Notion を待つ同期は全体の長さに上限が無い (1 要求 15 秒 × 件数)。Node の fetch が応答の頭を待つのは 5 分までなので、そこに合わせる。
// 超えたら 502 native_unavailable になるが、C++ 側の同期は続き、結果は lastStatus に残る。
const RUN_TIMEOUT_MS = 300_000;

export const notionSync: NativeArea = {
  area: '04-notion-sync',
  routes: [
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/notion-sync$/ },
    { method: 'PUT', path: /^\/api\/projects\/[^/]+\/notion-sync$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/notion-sync\/run$/, timeoutMs: RUN_TIMEOUT_MS },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/notion-sync\/retry-confirmed-absent$/ },
  ],
  background: ['notion-sync'],
};
