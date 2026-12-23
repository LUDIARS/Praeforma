/** 転送するルート。パスは Hono が解いた c.req.path (クエリを除く) に当てる。 */
export interface NativeRoute {
  method: string;
  path: RegExp;
  /** 転送の打ち切り (ms)。省くと 30 秒。CLI や外部を待つルートだけ、C++ 側の上限より少し長くする。 */
  timeoutMs?: number;
}

/** Node 版と C++ 版で同時に動かしてはいけない背景処理。 */
export type BackgroundJob = 'concept-sheet-auto-update' | 'notion-sync' | 'cc-sync';

/** 担当 1 つ分の転送の表。 */
export interface NativeArea {
  area: string;
  routes: readonly NativeRoute[];
  /** C++ が受け持つ背景処理。転送する構成の Node 版は、ここに載ったものを始めない。 */
  background?: readonly BackgroundJob[];
}
