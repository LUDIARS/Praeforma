// C++ に移したルートを praeforma-native へ転送する middleware (lib/native-forward.ts)。
// 個人用モードの Origin 検査と CORS の後ろに置く。Origin は Node 版が確かめ済みなので、
// 書き込みは C++ 自身の origin を付けて渡す (C++ も Origin を検査するが、待ち受けのポートが Node と違うため)。
// C++ に繋がらないときは Node 版の実装で応える (移したルートは Node 側にも残っている)。
// ただし書き込みは、C++ に届いていないと分かるとき (接続を断られた) だけ Node で応える。
// 届いたかもしれない (時間切れなど) ときに Node でもう一度書くと二重になるので 502 を返す。
// 企画概要書の自動更新の予約は Node 版が持つので、材料が変わる書き込みが C++ で成功したらここで知らせる。

import type { MiddlewareHandler } from 'hono';
import { isNativeRoute, materialChangeProject, nativeQuery, nativeTimeoutMs, shouldForward } from '../lib/native-forward.ts';
import type { MaterialChangeListener } from '../lib/concept-sheet-auto-update.ts';
import { isManagementEventsEnabled } from '../lib/management-events.ts';

function refused(e: unknown): boolean {
  const cause = e instanceof Error ? (e as Error & { cause?: { code?: string } }).cause : undefined;
  return cause?.code === 'ECONNREFUSED';
}

export function nativeForward(nativeOrigin: string, onMaterialChange?: MaterialChangeListener): MiddlewareHandler {
  return async (c, next) => {
    const method = c.req.method;
    if (!isNativeRoute(method, c.req.path) || !shouldForward(method, isManagementEventsEnabled())) {
      await next();
      return;
    }
    const write = method !== 'GET';
    const headers: Record<string, string> = { accept: 'application/json' };
    let body: ArrayBuffer | undefined;
    if (write) {
      headers.origin = nativeOrigin;
      const type = c.req.header('content-type');
      if (type) headers['content-type'] = type;
      body = await c.req.arrayBuffer();
    }
    let res: Response;
    try {
      // c.req.path は解いた後なので、末尾の %20 や %00 が落ちて別の id になる。元のパスのまま渡す
      res = await fetch(`${nativeOrigin}${new URL(c.req.url).pathname}${nativeQuery(c.req.query())}`, {
        method,
        headers,
        body,
        redirect: 'manual',
        signal: AbortSignal.timeout(nativeTimeoutMs(method, c.req.path)),
      });
    } catch (e) {
      if (write && !refused(e)) {
        console.warn(`[native-forward] ${method} ${c.req.path} の結果が C++ から返らない (${e instanceof Error ? e.name : 'error'})。二重に書かないよう Node 版では処理しない`);
        return c.json({ error: 'native_unavailable' }, 502);
      }
      console.warn(`[native-forward] ${method} ${c.req.path} を Node 版で処理する (C++ に繋がらない: ${e instanceof Error ? e.name : 'error'})`);
      await next();
      return;
    }
    const resBody = await res.arrayBuffer();
    if (res.ok && onMaterialChange) {
      const projectId = materialChangeProject(method, c.req.path);
      if (projectId) onMaterialChange(projectId);
    }
    const resHeaders: Record<string, string> = {};
    const type = res.headers.get('content-type');
    if (type) resHeaders['content-type'] = type;
    const disposition = res.headers.get('content-disposition');
    if (disposition) resHeaders['content-disposition'] = disposition;
    // 仕様修正タスクの画像: 種類を推測させず、文書として動かさない (C++ が付けたものをそのまま返す)
    for (const name of ['x-content-type-options', 'content-security-policy']) {
      const value = res.headers.get(name);
      if (value) resHeaders[name] = value;
    }
    return c.newResponse(resBody, res.status as 200, resHeaders);
  };
}
