import type { NativeArea } from './types.ts';

export const management: NativeArea = {
  area: '08-management',
  routes: [
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/cc\/status$/ },
    // Cc の応答を 30 秒まで待つ (cc-client.ts の DEFAULT_TIMEOUT_MS)
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/cc\/send$/, timeoutMs: 35_000 },
    // 終わっていない run を 1 件ずつ、それぞれ 30 秒まで待つ。件数で延びるので、fetch が応答の頭を待つ上限 (300 秒) まで待つ
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/cc\/sync$/, timeoutMs: 300_000 },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/events$/ },
  ],
  background: ['cc-sync'],
};
