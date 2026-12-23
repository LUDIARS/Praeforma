// Node 版の起動時に --import で読ませ、固定の外部ホスト (api.notion.com など) への fetch を代役へ向ける。
// C++ 側は同じ環境変数を pf/net/outbound が読む。形は PRAEFORMA_TEST_ORIGIN_MAP="https://api.example=http://127.0.0.1:1234,…"
const map = new Map((process.env.PRAEFORMA_TEST_ORIGIN_MAP ?? '').split(',').filter(Boolean).map((entry) => entry.split('=')));
const original = globalThis.fetch;
globalThis.fetch = (input, init) => {
  const url = new URL(input instanceof Request ? input.url : String(input));
  const to = map.get(url.origin);
  if (!to) return original(input, init);
  return original(new URL(url.pathname + url.search, to), init);
};
