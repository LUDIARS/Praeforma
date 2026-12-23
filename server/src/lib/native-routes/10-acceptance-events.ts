import type { NativeArea } from './types.ts';

export const acceptanceEvents: NativeArea = {
  area: '10-acceptance-events',
  routes: [
    // event は受けたプロセスのメモリに貯まる。3 本は必ず一緒に転送する (分けると評価が空の置き場を見る)
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/acceptance\/runs\/[^/]+\/events$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/acceptance\/runs\/[^/]+\/evaluate-events$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/acceptance\/runs\/[^/]+\/finish$/ },
    // ブランチの写し
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/branch-snapshot$/ },
    // git を枝とファイルの数だけ順に起動するので、長く待つ
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/branch-snapshot\/branches$/, timeoutMs: 300_000 },
    { method: 'PUT', path: /^\/api\/projects\/[^/]+\/branch-snapshot\/binding$/ },
  ],
};
