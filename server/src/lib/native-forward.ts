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
];

export function isNativeRoute(method: string, path: string): boolean {
  return NATIVE_ROUTES.some((route) => route.method === method && route.path.test(path));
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
