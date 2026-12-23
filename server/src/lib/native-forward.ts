// C++ 移行中の振り分け (spec/plan/native-migration.md §0 の 5)。
// Node 版が前段で受け、C++ (praeforma-native) に移したルートだけを転送する。
// 移したルートの表は native-routes/ が正本。C++ 側 (native/src/pf/) にルートを足したら、同じ PR でそこにも足す。

import { NATIVE_AREAS } from './native-routes/index.ts';
import type { BackgroundJob, NativeRoute } from './native-routes/types.ts';

/** 転送するルート。正本は native-routes/ の担当ごとの表。 */
export const NATIVE_ROUTES: readonly NativeRoute[] = NATIVE_AREAS.flatMap((area) => area.routes);

const DEFAULT_FORWARD_TIMEOUT_MS = 30_000;

/** その要求を C++ へ渡すときの打ち切り (ms)。 */
export function nativeTimeoutMs(method: string, path: string): number {
  return NATIVE_ROUTES.find((route) => route.method === method && route.path.test(path))?.timeoutMs ?? DEFAULT_FORWARD_TIMEOUT_MS;
}

/** 転送する構成で、その背景処理を C++ が受け持つか (両方で動かすと二重に送る・二重に作る)。 */
export function nativeOwnsBackground(forwarding: boolean, job: BackgroundJob): boolean {
  return forwarding && NATIVE_AREAS.some((area) => area.background?.includes(job));
}

/**
 * 企画概要書の自動更新 (PF-CS-11) の材料が変わる書き込み。Node 版の specs・constraints・ux-goal・visuals (更新・削除) ルートは成功時に onChange(pid) を呼ぶ。
 * 自動更新の予約は Node 版が持つので、C++ へ転送して 2xx が返ったら Node 版がこの pid で知らせる。
 */
const MATERIAL_CHANGE_ROUTES: readonly { method: string; path: RegExp }[] = [
  { method: 'POST', path: /^\/api\/projects\/([^/]+)\/specs$/ },
  { method: 'PATCH', path: /^\/api\/projects\/([^/]+)\/specs\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/([^/]+)\/specs\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/([^/]+)\/constraints$/ },
  { method: 'PUT', path: /^\/api\/projects\/([^/]+)\/constraints\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/([^/]+)\/constraints\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/([^/]+)\/ux-goal$/ },
  { method: 'PUT', path: /^\/api\/projects\/([^/]+)\/visuals\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/([^/]+)\/visuals\/[^/]+$/ },
];

/** 材料が変わる書き込みならその project id、違えば null。 */
export function materialChangeProject(method: string, path: string): string | null {
  for (const route of MATERIAL_CHANGE_ROUTES) {
    if (route.method !== method) continue;
    const m = route.path.exec(path);
    if (m) return m[1]!;
  }
  return null;
}

export function isNativeRoute(method: string, path: string): boolean {
  return NATIVE_ROUTES.some((route) => route.method === method && route.path.test(path));
}

/** シーンの保存のルート (PUT …/layouts/:lid/scene-editor) の代表のパス。 */
const SCENE_WRITE_PATH = '/api/projects/_/layouts/_/scene-editor';

/**
 * シーンの書き込みが C++ へ転送される構成か (forwarding は転送の middleware が有効か)。
 * この構成では、ライブレビューの「シーンに反映」をシーンの書き込みと同じトランザクションにできないので
 * C++ 版へ移すまで 409 revision_layout_apply_unavailable で断る (spec/feature/live-review.md §6)。
 */
export function sceneWritesForwarded(forwarding: boolean, managementEventsEnabled: boolean): boolean {
  return forwarding && isNativeRoute('PUT', SCENE_WRITE_PATH) && shouldForward('PUT', managementEventsEnabled);
}

/**
 * 書き込みを C++ へ渡してよいか。C++ はまだ Concordia への管理イベントを送らないので、
 * 送信が有効なとき (CONCORDIA の送り先がある) は書き込みを Node 版で処理する。読み取りは常に渡す。
 */
export function shouldForward(method: string, managementEventsEnabled: boolean): boolean {
  return method === 'GET' || !managementEventsEnabled;
}

/**
 * PRAEFORMA_NATIVE_URL を読む。未設定なら null (転送しない)。
 * 転送先は同じ機械の C++ だけにする (http・loopback・パス無し)。それ以外は起動を止める。
 */
export function parseNativeUrl(value: string | undefined): string | null {
  if (value === undefined || value.trim() === '') return null;
  try {
    const url = new URL(value.trim());
    const loopback = url.hostname === '127.0.0.1' || url.hostname === 'localhost' || url.hostname === '[::1]';
    if (url.protocol === 'http:' && loopback && url.port !== '' && (url.pathname === '/' || url.pathname === '')
      && url.search === '' && url.hash === '' && url.username === '' && url.password === '') {
      return url.origin;
    }
  } catch { /* 下で同じ文言にする (値は出さない) */ }
  throw new Error('PRAEFORMA_NATIVE_URL must be http://127.0.0.1:<port> (or localhost / [::1]) without a path');
}

/**
 * 転送するクエリ。Hono の c.req.query() と同じく同じキーは最初の値だけを使い、エンコードし直す。
 * (C++ 側の Portus は同じキーを後勝ちで読み、生のクエリを見られないため、ここで 1 つにそろえる。)
 */
export function nativeQuery(query: Record<string, string>): string {
  const params = new URLSearchParams();
  for (const [key, value] of Object.entries(query)) params.append(key, value);
  const text = params.toString();
  return text ? `?${text}` : '';
}
