// native/tests/fixtures/09-references.json を Node (new URL) と Node 版の実装 (lib/confluence-*.ts) から作る。
//   (cd server && node --import tsx ../native/tools/gen-09-references.mjs > ../native/tests/fixtures/09-references.json)
// C++ の areas/a09_references が、同じ入力で同じ結果を出すことを ctest で確かめる。
import { fetchConfluence } from '../../server/src/lib/confluence-content.ts';
import { buildConfluenceRequest } from '../../server/src/lib/confluence-request.ts';

let seed = 9;
const rand = (n) => { seed = (Math.imul(seed, 1103515245) + 12345) >>> 0; return (seed >>> 8) % n; };
const pick = (list) => list[rand(list.length)];

// ── new URL ─────────────────────────────────────────────────────────────
const urlInputs = [
  '', ' ', 'a', 'abc', '/path', '//host/x', '?q', '#f', ':', '1http://x', 'http', 'http:', 'http:/', 'http://', 'http:///', 'http://?', 'http://#',
  'https://example.test', ' https://example.test/a \n', 'ht\ntps://exa\tmple.test/', 'HTTPS://EXAMPLE.TEST/A', 'https:example.test/x', 'https:/example.test', 'https:\\\\example.test\\a\\b',
  'https:////example.test//a', 'https://example.test:443/', 'https://example.test:8443/a', 'https://example.test:/', 'https://example.test:0443/', 'https://example.test:65535', 'https://example.test:65536',
  'https://example.test:8a/', 'https://example.test:-1', 'https://:443/', 'https://u:p@example.test/', 'https://u@example.test', 'https://@example.test', 'https://u:p@', 'https://u:p@/x', 'https://a@b@c.test/',
  'https://u%20:p:q@example.test', 'https://exa mple.test', 'https://exa%20mple.test', 'https://exa%41mple.test', 'https://exa%zz.test', 'https://ex%.test', 'https://a<b.test', 'https://a|b.test', 'https://a^b', 'https://a_b.test', 'https://a%00b',
  'https://127.0.0.1/', 'https://0x7f.1/', 'https://127.1', 'https://2130706433', 'https://256.1.1.1', 'https://1.2.3.4.5', 'https://1.2.3.0x', 'https://0x', 'https://0xfffffffffff', 'https://a.0xfffffffffffffffffff', 'https://1.2.3.', 'https://09.1', 'https://a.1', 'https://a.1.', 'https://1..2', 'https://a..b', 'https://.', 'https://..', 'https://a.',
  'https://[::1]/', 'https://[::1', 'https://[1::0:0:1]:8080/', 'https://[1:2:3:4:5:6:7:8]', 'https://[1:2:3]', 'https://[::1.2.3.4]', 'https://[::g]', 'https://[]', 'https://[::1]x', 'https://x[::1]',
  'https://日本語.jp/パス?質問=答え#断片', 'https://bücher.example/', 'https://faß.de', 'https://xn--bcher-kva.example', 'https://xn--a', 'https://xn--', 'https://xn--ls8h.la/', 'https://☃.net', 'https://ＡＢＣ.test', 'https://a。b.test', 'https://a\u00adb.test', 'https://\u00ad', 'https://a\u200db', 'https://ا1.test', 'https://1ا.test', 'https://-a-.test', 'https://ab--cd.test', 'https://é--x.test', 'https://\u0301a.test', 'https://%E3%81%82.test', 'https://%FF.test', 'https://K.test', 'https://a\u2024b', 'https://١.test', 'https://aا.test', 'https://ا-.test', 'https://ا1٣.test', 'https://1a.אב', 'https://ا\u0301.test', 'https://+ا', `https://${'a'.repeat(70)}.test`,
  'https://example.test/a/../b/./c/%2e%2E/d', 'https://example.test/..', 'https://example.test/.', 'https://example.test/a b"<>`{}^|', "https://example.test/?a='b\"<> c", 'https://example.test/?', 'https://example.test/#', 'https://example.test/?#x', 'https://example.test?a?b#c#d', 'https://example.test/%zz%4', 'https://example.test/\u0000\u0001\u007f',
  'javascript:alert(1)', 'mailto:a@b', 'data:,x y', 'foo:', 'foo:/', 'foo://', 'foo:///x', 'foo://host', 'foo://HoSt:80/A/../b?q\'#f', 'foo://ho st/', 'foo://ho%20st/', 'foo://ho<st', 'foo://日本/', 'foo://:80', 'foo://u@', 'foo://u@h:99999', 'foo://[::1]/x', 'foo://[x]', 'foo:/a/../b', 'foo:a/../b?c', 'foo:\\\\a', 'foo://a\\b', 'a+b-c.d:x', 'a_b:x', 'notion:abc',
  'file:', 'file:/', 'file://', 'file:///', 'file:///C:/a/../..', 'file:///C|/a', 'file://C:/x', 'file:C:/x', 'file://host/share', 'file://localhost/x', 'file://ho st/x', 'file://a:80/x', 'file:x/../y', 'file:\\\\host\\x', 'file://[::1]/x', 'file://u@h/',
  'blob:https://docs.example.test/pages/1', 'blob: https://docs.example.test/pages/1', 'blob:http://a.test:8080/x', 'blob:ftp://a.test/', 'blob:foo', 'blob:blob:https://a.test/', 'BLOB:HTTPS://A.TEST/x', 'blob:httpx://a',
  'ws://a.test:80/', 'wss://a.test:80/', 'ftp://a.test:21/', 'ftp://a.test:22/',
];
const urlParts = {
  scheme: ['https:', 'http:', 'HTTPS:', 'foo:', 'file:', 'ws:', 'blob:https:', '', 'x'],
  slash: ['//', '//', '//', '/', '', '///', '\\\\', '/\\'],
  user: ['', '', '', 'u@', 'u:p@', ':@', '@', 'a%b:é@'],
  host: ['a.test', 'A.Test', '', '1.2.3.4', '0x1.2', '1.2.3.999', '[::]', '[::ffff:1.2.3.4]', '[1::', 'é.test', 'xn--9ca.test', 'xn--é', 'a%2eb', 'a%2fb', 'a b', 'a..b', 'あ。い', 'a*b!$&\'()+,;=', '%', 'a%25b', 'C:', 'C|', 'localhost', 'ﬀ.test', 'aُb', 'אב.test', 'א1.a1'],
  port: ['', '', '', ':', ':80', ':443', ':0', ':99999', ':8x', ':080'],
  path: ['', '/', '/a', '/a/../../b', '/./', '\\x\\..\\y', '/a%2e/%2e%2e', '/pages/12', '/é ', '/C:/..', '/a//b/'],
  tail: ['', '', '?q=1', '?', '#', '#f', '?a#b', '?é\'"', '#é`'],
};
for (let i = 0; i < 700; i++) urlInputs.push(Object.values(urlParts).map(pick).join(''));
const parse = (input) => {
  try {
    const u = new URL(input);
    return [u.protocol, u.username, u.password, u.hostname, u.port, u.pathname, u.search, u.hash, u.origin];
  } catch { return null; }
};
const urls = [...new Set(urlInputs)].map((input) => [input, parse(input)]);

// ── Confluence ──────────────────────────────────────────────────────────
const origin = 'https://docs.example.test';
const requestCases = [
  ...['/wiki/spaces/P/pages/123/title', '/wiki/spaces/P/pages/123', '/wiki/viewpage.action?pageId=45', '/wiki/viewpage.action?pageId=4+5', '/wiki/viewpage.action?pageId=%34%35', '/wiki/viewpage.action?pageid=45', '/wiki/viewpage.action?pageId=', '/wiki/x?pageId=a&pageId=2', '/pages/12a/pages/34/', '/pages/12a?pageId=9', '/pages//pages/7', '/PAGES/1', '/', '', '/pages/１２', '/x/../pages/3/#f', '/pages/00012']
    .map((path) => [origin + path, origin]),
  ...['https://evil.test/pages/1', 'http://docs.example.test/pages/1', 'https://docs.example.test.evil.test/pages/1', 'https://docs.example.test:8443/pages/1', 'https://docs.example.test:443/pages/1', 'https://DOCS.example.test/pages/1',
    'https://u:p@docs.example.test/pages/1', 'https://u@docs.example.test/pages/1', 'https://:@docs.example.test/pages/1', 'file:///pages/1', 'invalid', 'blob:https://docs.example.test/pages/1', 'https:docs.example.test/pages/1', 'https://docs.example.test\\pages\\1', 'https://docs。example.test/pages/1']
    .map((url) => [url, origin]),
  ...['http://docs.example.test', `${origin}/`, `${origin}/wiki`, `${origin}?x=y`, `${origin}?`, `${origin}#x`, `${origin}#`, `${origin}# `, 'invalid', '', 'https://u@docs.example.test', 'https://docs.example.test:443', ' https://docs.example.test ', 'HTTPS://DOCS.EXAMPLE.TEST', 'https://other.test', 'foo://docs.example.test/']
    .map((o) => [`${origin}/pages/1`, o]),
];
const confluenceRequests = requestCases.map(([url, o]) => {
  try { return [url, o, { url: buildConfluenceRequest(url, o).url }]; } catch (e) { return [url, o, { status: e.status, error: e.message }]; }
});
const storage = ['', '<p>hello</p>', '<p>a</p><p>b<br/>c<br>d<BR>e</P></p>', '<p class="x\ny">a&nbsp;&amp;lt;&lt;b&gt;&amp;nbsp;</p>', '1 < 2 && 3 > 2', '<>', '<<a>>', '<br', '<br<br>x', '<bread>x</bread>', 'a<b', '< >', '\u3000 a \u00a0\n', '<ac:structured-macro ac:name="code"><![CDATA[x > y]]></ac:structured-macro>', '</p', '&amp;amp;', '日本<b>語</b>', '<p>\n</p>', '>a<', '<><i>x'];
const tags = ['<p>', '</p>', '<br>', '<br/>', '<', '>', '<>', '&amp;', '&lt;', '&nbsp;', 'a', ' ', '\n', '<b x="y">'];
for (let i = 0; i < 150; i++) storage.push(Array.from({ length: 1 + rand(8) }, () => pick(tags)).join(''));
const confluenceText = [];
for (const value of storage) {
  const result = await fetchConfluence(`${origin}/pages/1`, { origin, user: 'u', token: 't' }, async () => Response.json({ body: { storage: { value } } }));
  confluenceText.push([value, result.markdown]);
}

process.stdout.write(`${JSON.stringify({ urls, confluenceRequests, confluenceText }).replaceAll('],["', '],\n["')}\n`);
