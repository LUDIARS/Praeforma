import type { NativeArea } from './types.ts';

/** `claude -p` は C++ 側で 120 秒、Anatomia の読み取りは 1 回 15 秒で打ち切る。転送はそれより少し長く待つ。 */
const CLAUDE_TIMEOUT_MS = 130_000;

export const studio: NativeArea = {
  area: '05-studio',
  routes: [
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/studio\/(ingest|suggest)$/, timeoutMs: CLAUDE_TIMEOUT_MS },
    // グラフと domain-view の 2 回
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/studio\/anatomia-link$/, timeoutMs: 40_000 },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/studio\/graph$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/studio\/graph\/nodes$/ },
    { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/studio\/graph\/nodes\/[^/]+$/ },
    { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/studio\/graph\/nodes\/[^/]+$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/studio\/graph\/edges$/ },
    { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/studio\/graph\/edges\/[^/]+$/ },
    // グラフ・domain-view・domain-organization の 3 回
    {
      method: 'POST',
      path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/proposals\/[^/]+\/anatomia-evidence$/,
      timeoutMs: 55_000,
    },
  ],
};
