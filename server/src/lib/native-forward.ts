// C++ 移行中の振り分け (spec/plan/native-migration.md §0 の 5)。
// Node 版が前段で受け、C++ (praeforma-native) に移したルートだけを転送する。
// 移したルートの表はここが正本。C++ 側 (native/src/pf/routes/) にルートを足したら、ここにも足す。

/** 転送するルート。パスは Hono が解いた c.req.path (クエリを除く) に当てる。 */
export const NATIVE_ROUTES: readonly { method: string; path: RegExp }[] = [
  { method: 'GET', path: /^\/api\/auth\/me$/ },
  { method: 'GET', path: /^\/api\/projects$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/members$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/domains$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/domains\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/objects$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/objects\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/layouts$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/transitions$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/transitions\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/specs$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/specs\/[^/]+$/ },
  // 段2: 書き込み
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/domains$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/domains\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/domains\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/objects$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/objects\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/objects\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/objects\/[^/]+\/attrs$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/layouts$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/objects$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/cameras$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/cameras\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/cameras\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/specs$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/specs\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/specs\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/specs\/[^/]+\/targets$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/specs\/[^/]+\/acceptance$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/transitions$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/transitions\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/transitions\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/widgets$/ },
  // 段3: 仕様・設計の群
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/constraints$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/constraints$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/constraints\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/constraints\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/ux-goal$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/ux-goal$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/spec-fragments$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/spec-fragments\/(cleanup-todo|counts)$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/spec-fragments$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/spec-fragments\/[^/]+\/implementation$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/spec-sprints$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/spec-sprints\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/spec-sprints$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/spec-sprints\/[^/]+\/fragments$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/spec-sprints\/[^/]+\/fragments\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/data-design$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/data-design$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/visuals$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/visuals$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/visuals\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/visuals\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/visuals\/[^/]+$/ },
  // UX 設計。Anatomia の根拠は Node に残す
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/workspace$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/use-cases$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/use-cases\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/canvas$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/proposals\/[^/]+\/decisions$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/evidence$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/canvas\/image-analysis\/[^/]+\/apply$/ },
  // ドメインの定義のうち Anatomia を呼ばないもの。定義の保存 (PUT /:did) は Node に残す
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/domain-definitions$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/domain-definitions\/[^/]+\/business-domains$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/domain-definitions\/[^/]+\/business-domains\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/domain-definitions\/[^/]+\/requirements\/[^/]+$/ },
  // 機能マニュアル
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/manuals$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/manuals\/[^/]+$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/manuals\/[^/]+$/ },
  // 受け入れの run と要約。event の受け取り・評価・終了は Node のメモリの event buffer を使うので Node に残す
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/acceptance\/summary$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/acceptance\/runs$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/acceptance\/runs\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/acceptance\/runs$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/acceptance\/runs\/[^/]+\/results$/ },
  // 仕様の版
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/spec-versions$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/spec-versions\/reconstructions$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/spec-versions\/reconstructions\/[^/]+\/(confirm|decide)$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/spec-versions\/releases$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/scene-map$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/scene-map\/scenes\/[^/]+\/capture$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/scene-map\/positions$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/export\/flow.mmd$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/export\/spec.md$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/export\/model.json$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/ux-design\/definition-todos$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/scene-editor$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/scene-editor\/required-parts$/ },
  { method: 'PUT', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/scene-editor$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/review-overlay$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/review-overlay\/manifest$/ },
  // 段4。多重実行を防ぐ印を共有する POST は一緒に転送する。
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/scene-editor\/suggest-parts$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/layouts\/[^/]+\/scene-editor\/analyze$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/analysis$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/ux-design\/scenarios\/[^/]+\/canvas\/image-analysis$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/manuals\/generate$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/spec-versions\/reconstructions$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/spec-versions\/reconstructions\/external$/ },
  // 仕様修正タスク (ライブレビュー)。「シーンに反映」はシーンの書き込みと同じトランザクションで行う
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/revision-tasks$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/revision-tasks$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/revision-tasks\/[^/]+$/ },
  { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/revision-tasks\/[^/]+$/ },
  { method: 'GET', path: /^\/api\/projects\/[^/]+\/revision-tasks\/[^/]+\/images\/[^/]+$/ },
  { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/revision-tasks\/[^/]+\/images\/[^/]+$/ },
  { method: 'POST', path: /^\/api\/projects\/[^/]+\/revision-tasks\/[^/]+\/annotations\/[^/]+\/apply-to-scene$/ },
];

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
