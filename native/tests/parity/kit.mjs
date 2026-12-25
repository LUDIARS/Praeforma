// 担当ごとの突き合わせ (suites/NN-*.mjs) が使う道具。実際の外部サービスには繋がない:
// 相手はすべてこのプロセスの中の代役 (127.0.0.1) か、使い捨ての偽 CLI。
import assert from 'node:assert/strict';
import { generateKeyPairSync } from 'node:crypto';
import { readFileSync, writeFileSync, existsSync } from 'node:fs';
import { createServer } from 'node:http';
import { join } from 'node:path';
import { cliFile, send, serverRequire } from './lib.mjs';

export const PUBLIC_URL = 'https://pf.example.test';
export const JSON_HEADERS = { origin: PUBLIC_URL, 'content-type': 'application/json' };

// 応答のヘッダで必ず比べるもの。ほかに比べたいものは step.headersToCompare に足す
const COMPARED_HEADERS = ['content-type', 'cache-control', 'cdn-cache-control', 'cloudflare-cdn-cache-control', 'pragma', 'expires', 'vary',
  'access-control-allow-origin', 'access-control-allow-methods', 'access-control-allow-headers', 'content-disposition',
  'x-content-type-options', 'content-security-policy', 'location', 'www-authenticate'];

/** ULID と時刻を、出てきた順の記号にする。replace は構成ごとに変わる値 (ポートなど) → 記号。 */
export function makeNormalizer(replace = new Map()) {
  const ids = new Map();
  return (text) => {
    let out = text;
    for (const [value, name] of replace) out = out.split(value).join(name);
    return out
      .replace(/(?:\b|(?<=_))[0-9A-HJKMNP-TV-Z]{26}\b/g, (id) => {
        if (!ids.has(id)) ids.set(id, `<id${ids.size + 1}>`);
        return ids.get(id);
      })
      .replace(/\d{4}-\d\d-\d\d[T ]\d\d:\d\d:\d\d(\.\d+)?(Z|[+-]\d\d(:\d\d)?)/g, '<ts>');
  };
}

/** 外部サービスの代役。受けた要求を記録し、transcript に残せる形 (requests) で持つ。handler(req, res, body) が答える。 */
export async function fakeUpstream(handler, { headers = ['authorization', 'content-type', 'accept', 'user-agent'] } = {}) {
  const requests = [];
  const server = createServer((req, res) => {
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', async () => {
      const body = Buffer.concat(chunks).toString('utf8');
      requests.push({ method: req.method, url: req.url, headers: Object.fromEntries(headers.map((h) => [h, req.headers[h] ?? null])), body });
      try {
        await handler(req, res, body);
      } catch (e) {
        requests.push({ handlerError: String(e) });
        if (!res.headersSent) res.writeHead(500);
        res.end();
      }
    });
  });
  await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
  return {
    url: `http://127.0.0.1:${server.address().port}`,
    requests,
    close: () => { server.closeAllConnections(); server.close(); },
  };
}

export function replyJson(res, status, value) {
  res.writeHead(status, { 'content-type': 'application/json' });
  res.end(JSON.stringify(value));
}

/**
 * 偽 CLI (claude / codex の代わり)。behavior(args, stdin) は別プロセスで動く自己完結の関数で、標準出力に出す文字列か
 * { out, err, code } を返す。引数と標準入力は calls() で読める。bin は設定に渡すパス、file は実体 (Windows では違う)。ANTHROPIC_API_KEY が渡っていたら終了コード 9 で落ちる。
 */
export function fakeCli(work, name, behavior) {
  const bin = join(work, name);
  const log = `${bin}.calls`;
  const file = cliFile(bin);
  // behavior は process.argv[1] の隣に合図のファイルを置くので、置き場所が違っても bin に見せる
  writeFileSync(file, `#!/usr/bin/env node
process.argv[1] = ${JSON.stringify(bin)};
const behavior = ${behavior.toString()};
(async () => {
  const fs = require('node:fs');
  process.stdin.setEncoding('utf8');
  let text = '';
  for await (const chunk of process.stdin) text += chunk;
  if (process.env.ANTHROPIC_API_KEY || process.env.OPENAI_API_KEY) process.exit(9);
  const args = process.argv.slice(2);
  fs.appendFileSync(${JSON.stringify(log)}, JSON.stringify({ args, text }) + '\\n');
  const result = await behavior(args, text);
  const { out = '', err = '', code = 0 } = typeof result === 'string' ? { out: result } : result;
  fs.writeSync(2, err);
  fs.writeSync(1, out);
  process.exit(code);
})();
`, { mode: 0o700 });
  // 書いている途中で読むと最後の行が切れているので、改行まで書き終えた行だけを読む
  return { bin, file, calls: () => (existsSync(log) ? readFileSync(log, 'utf8').split('\n').slice(0, -1).map((line) => JSON.parse(line)) : []) };
}

/** 複数人モードの Cernere の代役: 公開鍵の配布と、PASETO v4.public の token の発行。鍵はその場で作って捨てる。 */
export async function fakeCernere() {
  const { V4 } = serverRequire('paseto');
  const { publicKey, privateKey } = generateKeyPairSync('ed25519');
  const raw = publicKey.export({ format: 'der', type: 'spki' }).subarray(-32);
  const upstream = await fakeUpstream((req, res) => {
    if (req.url !== '/.well-known/cernere-public-key') return replyJson(res, 404, { error: 'not_found' });
    return replyJson(res, 200, { keys: [{ kid: 'broken', public_key: 'AAAA' }, { kid: 'k1', public_key: raw.toString('base64') }] });
  });
  // 発行の時刻は少し前にする。Windows では、プロセスごとに時計が数十 ms ずれることがあり、
  // 今の時刻で発行すると、サーバから見て「まだ来ていない時刻の token」になって 401 で断られる
  const issued = (options) => ({ audience: PUBLIC_URL, expiresIn: '10m', now: new Date(Date.now() - 30_000), ...options });
  return {
    ...upstream,
    /** token(userId, claims, options) — claims で kind・role・displayName・projectKey を、options で audience・expiresIn を変えられる。 */
    token: (sub, claims = {}, options = {}) => V4.sign({ kind: 'user_for_project', role: 'general', ...claims, sub }, privateKey, issued(options)),
    /** 配布していない鍵で署名した token。 */
    foreignToken: (sub) => V4.sign({ kind: 'user_for_project', sub }, generateKeyPairSync('ed25519').privateKey, issued()),
  };
}

/** 1 構成分の記録と要求の送り口。 */
export class Kit {
  constructor({ mode, multiUser, nodePort, targetPort, db, databaseUrl, work, normalize, headers }) {
    Object.assign(this, { mode, multiUser, nodePort, targetPort, db, databaseUrl, work, normalize });
    this.defaultHeaders = headers;
    this.ctx = {};
    this.transcript = [];
    this.count = 0;
    /** 下ごしらえの要求に付けるヘッダ (複数人モードの Authorization など)。 */
    this.seedHeaders = {};
  }

  /** 下ごしらえ。どの構成でも Node 版へ送る (移植前のルートでも使え、比べる対象の実装の違いが混ざらない)。 */
  async seed(method, path, body, headers = {}) {
    const res = await send(this.nodePort, method, path, { ...this.defaultHeaders, ...this.seedHeaders, ...headers }, body === undefined ? undefined : JSON.stringify(body));
    if (res.status >= 300) throw new Error(`seed ${method} ${path} -> ${res.status} ${res.body}`);
    this.normalize(res.body);
    return res.body ? JSON.parse(res.body) : null;
  }

  /**
   * 比べる要求を 1 つ送って記録する。status は必ず書く (両方が同じ 500 でも「一致」に見えるのを防ぐ)。
   * body は JSON にして、raw はそのまま送る。bytes: true なら本文をバイト列で比べる。
   */
  async request(label, { method, path, status, body, raw, headers, headersToCompare = [], bytes = false, check }) {
    assert.ok(Number.isInteger(status), `step "${label}": status is required`);
    // 値を undefined にした見出しは送らない (Origin 無しの要求など)
    const sent = Object.fromEntries(Object.entries({ ...this.defaultHeaders, ...headers }).filter(([, v]) => v !== undefined));
    const res = await send(this.targetPort, method, path, sent,
      raw !== undefined ? raw : body === undefined ? undefined : JSON.stringify(body))
      .catch((e) => { throw new Error(`step "${label}" (${this.mode}): ${e.message}`); });
    this.count += 1;
    assert.equal(res.status, status, `step "${label}" (${this.mode}): ${res.body.slice(0, 300)}`);
    const picked = [...COMPARED_HEADERS, ...headersToCompare].filter((h) => res.headers[h] !== undefined).map((h) => `${h}=${res.headers[h]}`);
    this.record(label, `${res.status} ${picked.join('; ')} ${bytes ? res.bytes.toString('base64') : res.body}`);
    if (check) check(res, this.ctx);
    return res;
  }

  /** 要求以外 (WebSocket のやりとり・代役が受けた要求・CLI の引数など) を記録する。 */
  record(label, value) {
    this.transcript.push(this.normalize(`${label}: ${typeof value === 'string' ? value : JSON.stringify(value)}`));
  }

  /** 表の中身を記録する。順序が決まる ORDER BY を付けること。 */
  async dump(label, sql) {
    const { rows } = await this.db.query(`SELECT row_to_json(t) AS row FROM (${sql}) t`);
    for (const row of rows) this.record(`-- ${label}`, JSON.stringify(row.row));
  }

  /** 条件が満たされるまで待つ (背景処理の結果など)。固定の sleep の代わりに使う。 */
  async until(label, probe, timeoutMs = 10_000) {
    const end = Date.now() + timeoutMs;
    for (;;) {
      const value = await probe();
      if (value) return value;
      if (Date.now() > end) throw new Error(`"${label}" (${this.mode}) did not happen within ${timeoutMs} ms`);
      await new Promise((ok) => setTimeout(ok, 25));
    }
  }
}
