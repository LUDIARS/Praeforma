// C++ に移したルートを praeforma-native へ転送する middleware (lib/native-forward.ts)。
// 個人用モードの Origin 検査と CORS の後ろに置く: Origin は Node 版が確かめ済みなので転送しない。
// C++ に繋がらないときは Node 版の実装で応える (移した読み取りは Node 側にも残っている)。

import type { MiddlewareHandler } from 'hono';
import { isNativeRoute, nativeQuery } from '../lib/native-forward.ts';

const FORWARD_TIMEOUT_MS = 30_000;

export function nativeForward(nativeOrigin: string): MiddlewareHandler {
  return async (c, next) => {
    if (!isNativeRoute(c.req.method, c.req.path)) {
      await next();
      return;
    }
    let res: Response;
    try {
      res = await fetch(`${nativeOrigin}${c.req.path}${nativeQuery(c.req.query())}`, {
        method: c.req.method,
        headers: { accept: 'application/json' },
        redirect: 'manual',
        signal: AbortSignal.timeout(FORWARD_TIMEOUT_MS),
      });
    } catch (e) {
      console.warn(`[native-forward] ${c.req.method} ${c.req.path} を Node 版で処理する (C++ に繋がらない: ${e instanceof Error ? e.name : 'error'})`);
      await next();
      return;
    }
    const body = await res.arrayBuffer();
    const headers: Record<string, string> = {};
    const type = res.headers.get('content-type');
    if (type) headers['content-type'] = type;
    return c.newResponse(body, res.status as 200, headers);
  };
}
