// 担当09: 参照資料 (/references と本文の取得)・指摘 (/feedback)・アセット (/assets)。
// Notion・Google Docs・Confluence はすべてプロセス内の代役。Unity (Packages/jp.ludiars.praeforma の PraeformaApi.cs) が送る形も通す。
import { fakeUpstream, replyJson } from '../kit.mjs';

const NONE = '01J00000000000000000000000'; // どこにも無い id
const CONFLUENCE = 'https://docs.example.test';
// 同じ ms に作った行は ULID の乱数で並ぶので、作成を ms ずつずらす
const tick = () => new Promise((ok) => setTimeout(ok, 3));
const REFERENCES = 'SELECT * FROM external_references ORDER BY created_at, id';
const FEEDBACK = 'SELECT * FROM object_feedback ORDER BY created_at, id';
const COMMENTS = 'SELECT * FROM feedback_comments ORDER BY created_at, id';
const ASSETS = 'SELECT * FROM assets ORDER BY created_at, id';
const LINKS = 'SELECT object_id, platform, asset_id, transform_override FROM object_assets ORDER BY object_id, platform';
const AUDIT = 'SELECT * FROM audit_log ORDER BY id';

/** 2 つの project と、結び付ける先 (domain・object・layout・配置・spec)。 */
async function world(kit) {
  const make = async (name) => {
    const project = (await kit.seed('POST', '/api/projects', { name, org_id: 'org' })).project;
    const P = `/api/projects/${project.id}`;
    const domain = (await kit.seed('POST', `${P}/domains`, { name: 'Core' })).domain;
    const object = (await kit.seed('POST', `${P}/objects`, { domain_id: domain.id, label: 'HP' })).object;
    const layout = (await kit.seed('POST', `${P}/layouts`, { name: 'Main' })).layout;
    const spec = (await kit.seed('POST', `${P}/specs`, { code: 'S-1', title: 'HP', targets: [{ kind: 'domain', ref_id: domain.id }] })).spec;
    return { P, project, domain, object, layout, spec };
  };
  return { a: await make('A'), b: await make('B') };
}

/** 記録して送る短い形。 */
function sender(kit, headers = {}) {
  const request = async (label, method, path, status, body, extra = {}) => {
    const res = await kit.request(label, { method, path, status, ...(body === undefined ? {} : { body }), headers, ...extra });
    try { return JSON.parse(res.body); } catch { return null; }
  };
  return request;
}

async function references(kit, { a, b }) {
  const send = sender(kit);
  const R = `${a.P}/references`;
  const create = async (label, body, status = 201) => { await tick(); return (await send(label, 'POST', R, status, body))?.reference; };
  const base = { target_kind: 'project', target_id: a.project.id, url: 'https://example.test/doc', title: '資料' };
  const first = await create('minimal', base);
  await create('all fields', { ...base, description: '説明\n2 行目', kind: 'figma', display_mode: 'markdown', ordinal: 5, unknown: 1 });
  await create('null description', { ...base, title: '先頭', description: null, ordinal: 0 });
  for (const [kind, id] of [['domain', a.domain.id], ['object', a.object.id], ['spec', a.spec.id]]) {
    await create(`target ${kind}`, { ...base, target_kind: kind, target_id: id });
    await create(`target ${kind} of another project`, { ...base, target_kind: kind, target_id: b[kind].id }, 404);
    await send(`list ${kind}`, 'GET', `${R}?target_kind=${kind}&target_id=${id}`, 200);
    await send(`list ${kind} of another project`, 'GET', `${R}?target_kind=${kind}&target_id=${b[kind].id}`, 404);
  }
  await create('another project', { ...base, target_id: b.project.id }, 404);
  await create('missing target', { ...base, target_kind: 'domain', target_id: NONE }, 404);
  // 種類の推定 (大文字・全角・K (ケルビン) を含む)
  for (const url of ['https://www.NOTION.so/x', 'https://a.notion.site/x', 'https://x.atlassian.net/wiki/x', 'https://x.atlassian.net/WI\u212aI/x', 'https://confluence.example.test/', 'https://docs.google.com/spreadsheets/d/1',
    'https://docs.google.com/document/d/1', 'https://www.figma.com/file/1', 'https://GitHub.com/a/b', 'https://example.test/?u=github.com', 'https://例え.test/資料', 'mailto:a@b.test', 'notion:x', ' https://example.test/a b ']) {
    await create(`infer ${url}`, { ...base, url });
  }
  for (const [label, patch] of Object.entries({
    'empty object': null, 'url without a scheme': { url: 'example.test/doc' }, 'url empty': { url: '' }, 'url bad port': { url: 'https://a.test:99999' }, 'url bad host': { url: 'https://a b.test' }, 'url number': { url: 1 },
    'title empty': { title: '' }, 'title long': { title: 'あ'.repeat(201) }, 'title surrogate pairs': { title: '😀'.repeat(101) }, 'description long': { description: 'x'.repeat(2001) }, 'kind unknown': { kind: 'wiki' }, 'kind null': { kind: null },
    'display_mode unknown': { display_mode: 'iframe' }, 'ordinal negative': { ordinal: -1 }, 'ordinal fraction': { ordinal: 1.5 }, 'ordinal text': { ordinal: '1' }, 'target_kind unknown': { target_kind: 'layout' }, 'target_id empty': { target_id: '' }, 'target_id null': { target_id: null },
  })) await create(`bad body: ${label}`, patch ? { ...base, ...patch } : {}, 400);
  await send('bad body: not json', 'POST', R, 400, undefined, { raw: '{"a":' });
  await send('bad body: array', 'POST', R, 400, []);
  await send('bad body: none', 'POST', R, 400);
  await create('ordinal overflow', { ...base, ordinal: 2147483648 }, 500);
  await create('nul in the title', { ...base, title: 'a\u0000b' }, 500);

  await send('list', 'GET', `${R}?target_kind=project&target_id=${a.project.id}`, 200);
  await send('list repeated keys', 'GET', `${R}?target_kind=project&target_kind=domain&target_id=${a.project.id}`, 200);
  await send('list without a query', 'GET', R, 400);
  await send('list empty target', 'GET', `${R}?target_kind=project&target_id=`, 400);
  await send('list bad kind', 'GET', `${R}?target_kind=layout&target_id=x`, 400);
  await send('list of a missing project', 'GET', `/api/projects/${NONE}/references?target_kind=project&target_id=${NONE}`, 403);
  await send('delete from another project', 'DELETE', `${b.P}/references/${first.id}`, 404);
  await send('delete', 'DELETE', `${R}/${first.id}`, 200);
  await send('delete again', 'DELETE', `${R}/${first.id}`, 404);
  await send('get one (no such route)', 'POST', `${R}/${first.id}`, 404, {});
  // 削除した対象
  await create('before the object is deleted', { ...base, target_kind: 'object', target_id: a.object.id });
  const gone = (await kit.seed('POST', `${a.P}/objects`, { domain_id: a.domain.id, label: '消す' })).object;
  await kit.seed('DELETE', `${a.P}/objects/${gone.id}`);
  await create('deleted object', { ...base, target_kind: 'object', target_id: gone.id }, 404);
  await kit.dump('references', REFERENCES);
  await kit.dump('audit', AUDIT);
}

async function feedback(kit, { a, b }) {
  const send = sender(kit);
  const F = `${a.P}/feedback`;
  const create = async (label, body, status = 201) => { await tick(); return (await send(label, 'POST', F, status, body))?.feedback; };
  const first = await create('minimal', { title: 'HP が見えない' });
  await create('all fields', { layout_id: a.layout.id, object_id: a.object.id, layout_object_id: null, scene_path: '/Root/HP', world_position: [1.5, -0, 1e21], screen_position: [0.1, 2],
    title: '位置', body: '本文\n"引用"', priority: 'critical', category: 'bug', labels: ['ui', 'あ', ''], extra: true });
  await create('nulls', { title: 'null', layout_id: null, object_id: null, scene_path: null, world_position: null, screen_position: null, body: null });
  const placed = (await kit.seed('PUT', `${a.P}/layouts/${a.layout.id}/objects`, { items: [{ object_id: a.object.id }] })).layout_objects[0].id;
  const foreign = (await kit.seed('PUT', `${b.P}/layouts/${b.layout.id}/objects`, { items: [{ object_id: b.object.id }] })).layout_objects[0].id;
  await create('placement', { title: '配置', layout_object_id: placed });
  for (const [label, target] of Object.entries({ layout: { layout_id: b.layout.id }, object: { object_id: b.object.id }, placement: { layout_object_id: foreign } }))
    await create(`${label} of another project`, { title: '他', ...target }, 400);
  for (const [label, patch] of Object.entries({
    'no title': { title: undefined }, 'title empty': { title: '' }, 'title long': { title: 'x'.repeat(201) }, 'body long': { body: 'x'.repeat(20001) }, 'world short': { world_position: [1, 2] }, 'world text': { world_position: [1, '2', 3] },
    'screen long': { screen_position: [1, 2, 3] }, 'priority': { priority: 'urgent' }, 'category': { category: 'idea' }, 'labels': { labels: [1] }, 'labels null': { labels: null }, 'layout number': { layout_id: 1 },
  })) await create(`bad body: ${label}`, { title: 'x', ...patch }, 400);
  await send('bad body: not json', 'POST', F, 400, undefined, { raw: 'x' });
  await create('missing layout', { title: 'x', layout_id: NONE }, 400);
  await create('empty layout', { title: 'x', layout_id: '' }, 400);
  await create('nul in the labels', { title: 'x', labels: ['\u0000'] }, 500);

  await send('list', 'GET', F, 200);
  for (const query of ['limit=2&offset=1', 'limit=1000', 'limit=0', 'limit=-1', 'limit=x', 'offset=-1', 'limit=1.5', 'limit=1e1', 'offset=100', `layout=${a.layout.id}`, `object=${a.object.id}`, `layout=${a.layout.id}&object=${b.object.id}`,
    'layout_object=x', 'state=open', 'state=closed', 'state=', 'state=open&state=closed']) {
    const status = /limit=(0|-1|x)$|offset=-1/.test(query) ? 400 : query === 'limit=1.5' ? 500 : 200;
    await send(`list ${query}`, 'GET', `${F}?${query}`, status);
  }
  await send('list of another project', 'GET', `${b.P}/feedback`, 200);

  const one = `${F}/${first.id}`;
  await send('get', 'GET', one, 200);
  await send('get missing', 'GET', `${F}/${NONE}`, 404);
  for (const body of ['一つ目', '二つ目']) { await tick(); await send(`comment ${body}`, 'POST', `${one}/comments`, 201, { body }); }
  await send('comment empty', 'POST', `${one}/comments`, 400, { body: '' });
  await send('comment long', 'POST', `${one}/comments`, 400, { body: 'x'.repeat(20001) });
  await send('comment none', 'POST', `${one}/comments`, 400);
  await send('comment on a missing one', 'POST', `${F}/${NONE}/comments`, 404, { body: 'x' });
  const elsewhere = `${b.P}/feedback/${first.id}`;
  await send('get through another project', 'GET', elsewhere, 404);
  await send('patch through another project', 'PATCH', elsewhere, 404, { title: '他から' });
  await send('comment through another project', 'POST', `${elsewhere}/comments`, 404, { body: '他から' });
  await send('get with comments', 'GET', one, 200);

  const patch = (label, body, status = 200) => send(`patch ${label}`, 'PATCH', one, status, body);
  await patch('nothing', {});
  await patch('fields', { title: '直した', body: null, priority: 'low', category: 'improvement', labels: ['a', 'b'], assignee_user_id: 'u1' });
  for (const state of ['in-progress', 'resolved', 'resolved', 'open', 'wont-fix', 'in-progress']) await patch(`state ${state}`, { state });
  await patch('state resolved for the record', { state: 'resolved', assignee_user_id: null });
  await patch('bad state', { state: 'done' }, 400);
  await patch('bad title', { title: '', labels: 'x' }, 400);
  await patch('null title', { title: null }, 400);
  await send('patch not json', 'PATCH', one, 400, undefined, { raw: '' });
  await send('patch missing', 'PATCH', `${F}/${NONE}`, 404, { title: 'x' });
  await kit.dump('feedback', FEEDBACK);
  await kit.dump('comments', COMMENTS);
  await kit.dump('audit', AUDIT);
}

async function assets(kit, { a, b }) {
  const send = sender(kit);
  const A = `${a.P}/assets`;
  const create = async (label, body, status = 201) => { await tick(); return (await send(label, 'POST', A, status, body))?.asset; };
  const image = await create('minimal', { name: 'b.png', kind: 'image' });
  const model = await create('all fields', { name: 'A 模型', kind: 'model-3d', mime_type: 'model/gltf-binary', meta: { b: [1, { x: null }], a: '文字', 1: true }, extra: 1 });
  await create('null mime', { name: 'a.png', kind: 'sprite', mime_type: null, meta: {} });
  for (const [label, body] of Object.entries({
    'empty': {}, 'name empty': { name: '', kind: 'image' }, 'name long': { name: 'x'.repeat(201), kind: 'image' }, 'kind': { name: 'x', kind: 'audio' }, 'mime long': { name: 'x', kind: 'image', mime_type: 'x'.repeat(201) },
    'meta array': { name: 'x', kind: 'image', meta: [] }, 'meta null': { name: 'x', kind: 'image', meta: null }, 'not an object': 'x',
  })) await create(`bad body: ${label}`, body, 400);
  await send('list', 'GET', A, 200);
  await send('list kind', 'GET', `${A}?kind=image`, 200);
  await send('list unknown kind', 'GET', `${A}?kind=x`, 200);
  await send('list empty kind', 'GET', `${A}?kind=`, 200);

  // 期限は 1 時間後 (時刻は記号になるので、差を別に確かめて記録する)
  const presigned = await send('presign', 'POST', `${A}/${image.id}/presign`, 200, { filename: "絵 (1)/a'b*.png", content_type: 'image/png' });
  kit.record('presign expires in an hour', Math.abs(Date.parse(presigned.expires_at) - Date.now() - 3_600_000) < 10_000);
  await send('presign for a missing asset', 'POST', `${A}/${encodeURIComponent('無い/id')}/presign`, 404, { filename: 'a', content_type: 'x' });
  for (const body of [{}, { filename: '', content_type: '' }, { filename: 'x'.repeat(256), content_type: 'x'.repeat(201) }]) await send('presign bad body', 'POST', `${A}/${image.id}/presign`, 400, body);
  await send('upload stub', 'PUT', `${A}/${image.id}/upload-stub`, 501, undefined, { raw: 'bytes' });

  const finalize = (label, body, status = 200, id = image.id) => send(`finalize ${label}`, 'PATCH', `${A}/${id}`, status, body);
  await finalize('all', { storage_url: 's3://bucket/b.png', size_bytes: 123, checksum_sha256: 'abc' });
  await finalize('url only', { storage_url: 's3://bucket/c.png' });
  await finalize('null size', { storage_url: 's3://bucket/c.png', size_bytes: null });
  // 本文の形は検査しないので、node-postgres の文字列化がそのまま出る
  await finalize('size as text', { storage_url: 's3://x', size_bytes: '42' });
  await finalize('large size', { storage_url: 's3://x', size_bytes: 9007199254740991 });
  await finalize('fraction size', { storage_url: 's3://x', size_bytes: 1.5 }, 500);
  await finalize('object size', { storage_url: 's3://x', size_bytes: {} }, 500);
  for (const value of [5, true, ['a', null, 'q"\\', [1, true], { x: 'y"' }], {}, []]) await finalize(`url ${JSON.stringify(value)}`, { storage_url: value, checksum_sha256: value });
  for (const body of [{}, { storage_url: '' }, { storage_url: 0 }, { storage_url: false }, { storage_url: null }, 'text', 7, true, null, []]) await finalize(`no url ${JSON.stringify(body)}`, body, 400);
  await send('finalize not json', 'PATCH', `${A}/${image.id}`, 400, undefined, { raw: '{' });
  await finalize('missing asset', { storage_url: 's3://x' }, 404, NONE);
  const foreign = (await kit.seed('POST', `${b.P}/assets`, { name: '他', kind: 'image' })).asset;
  await finalize('asset of another project', { storage_url: 's3://x' }, 404, foreign.id);
  await send('presign for another project', 'POST', `${A}/${foreign.id}/presign`, 404, { filename: 'a', content_type: 'x' });
  await send('delete an asset of another project', 'DELETE', `${A}/${foreign.id}`, 404);

  const link = (label, body, status = 200) => send(`link ${label}`, 'PUT', `${A}/links`, status, body);
  const web = { object_id: a.object.id, platform: 'web', asset_id: image.id };
  await link('new', web);
  await link('replace', { ...web, asset_id: model.id, transform_override: { scale: [1, 2, 3], pos: null } });
  await link('another platform', { ...web, platform: 'unity', transform_override: null });
  await link('empty transform', { ...web, platform: '2d-web', transform_override: {} });
  await kit.dump('links', LINKS);
  await link('missing asset', { ...web, asset_id: NONE }, 400);
  await link('missing object', { ...web, object_id: NONE }, 400);
  await link('asset of another project', { ...web, asset_id: foreign.id }, 400);
  await link('object of another project', { ...web, object_id: b.object.id }, 400);
  for (const [label, body] of Object.entries({ 'empty': {}, 'empty ids': { object_id: '', platform: 'web', asset_id: '' }, 'platform': { ...web, platform: 'ios' }, 'transform array': { ...web, transform_override: [] } })) await link(`bad body: ${label}`, body, 400);
  await kit.dump('links after the failures', LINKS);

  await send('delete', 'DELETE', `${A}/${model.id}`, 200);
  await send('delete again', 'DELETE', `${A}/${model.id}`, 200);
  await send('delete missing', 'DELETE', `${A}/${NONE}`, 404);
  await send('list after the delete', 'GET', A, 200);
  await finalize('deleted asset', { storage_url: 's3://y' }, 200, model.id);
  await link('deleted asset', { ...web, asset_id: model.id });
  await send('list of another project', 'GET', `${b.P}/assets`, 200);
  await send('missing project', 'GET', `/api/projects/${NONE}/assets`, 403);
  await kit.dump('assets', ASSETS);
  await kit.dump('links at the end', LINKS);
  await kit.dump('audit', AUDIT);
}

// ── 本文の取得 ─────────────────────────────────────────────────────────

const rich = (...texts) => ({ rich_text: texts.map((plain_text) => ({ plain_text })) });
const block = (type, ...texts) => ({ type, [type]: rich(...texts) });
const json = (value, status = 200) => (req, res) => replyJson(res, status, value);
const raw = (text, status = 200) => (req, res) => { res.writeHead(status, { 'content-type': 'text/html' }); res.end(text); };
const redirect = (status, location) => (req, res) => { res.writeHead(status, { location: typeof location === 'function' ? location() : location }); res.end(); };
const drop = (req) => req.socket.destroy();

/** 相手ごとの応答。[名前, 代役の答え方, 期待する status] */
function upstreamCases(other) {
  const broken = [
    ['400', json({ message: 'secret detail' }, 400), 502], ['401', json({}, 401), 502], ['404', raw('no', 404), 502], ['429', raw('', 429), 502], ['500', raw('', 500), 502],
    ['304', (req, res) => { res.writeHead(304); res.end(); }, 502], ['204', (req, res) => { res.writeHead(204); res.end(); }, 502],
    ['html', raw('<!DOCTYPE html>\n<html><body>Sign in</body></html>'), 502], ['empty body', raw(''), 502], ['emoji first', raw('😀 x'), 502], ['emoji cut', raw(`[1,"${'😀'.repeat(8)}",x]`), 502], ['cut json', raw('{"results":[1,2'), 502], ['two values', raw('{} {}'), 502], ['bom', raw('\ufeff{}'), 200],
    ['dropped', drop, 502], ['null', json(null), 502], ['number', json(5), 200], ['array', json([1]), 200], ['201', json({}, 201), 200],
  ];
  const redirects = [
    ['302 relative', redirect(302, '/moved'), 200], ['307 with a query', redirect(307, '/moved?a=1#x'), 200], ['301 to another host', redirect(301, () => `${other()}/elsewhere`), 200],
    ['303 without a location', (req, res) => { res.writeHead(303); res.end('{}'); }, 502], ['302 loop', redirect(302, '/loop'), 502], ['302 to a file', redirect(302, 'file:///etc/hostname'), 502],
  ];
  const notion = [
    ['blocks', json({ results: [block('heading_1', '題', '名'), block('heading_2', 'b'), block('heading_3', 'c'), block('paragraph', '段落 ', '続き'), block('paragraph'), block('bulleted_list_item', 'x'), block('numbered_list_item', 'y'),
      block('quote', '引用\n2'), block('code', 'a\nb'), { type: 'divider', divider: {} }, block('to_do', 'やること'), block('callout'), { type: 'image', image: { url: 'x' } }, block('heading_1'), { type: 'code' }] }), 200],
    ['no results', json({}), 200], ['null results', json({ results: null }), 200], ['results object', json({ results: {} }), 502], ['results text', json({ results: 'x' }), 502], ['results false', json({ results: false }), 502],
    ['null block', json({ results: [block('paragraph', 'a'), null] }), 502], ['odd blocks', json({ results: ['text', 5, [], {}, { type: null, null: rich('n') }, { type: 5, 5: rich('five') }, { type: 'paragraph', paragraph: 'text' }, { type: 'toString' }, { type: 'quote', quote: null }] }), 200],
    ['rich_text object', json({ results: [{ type: 'paragraph', paragraph: { rich_text: {} } }] }), 502], ['null text', json({ results: [{ type: 'paragraph', paragraph: { rich_text: [null] } }] }), 502],
    ['odd text', json({ results: [{ type: 'paragraph', paragraph: { rich_text: [{ plain_text: 1.50 }, {}, { plain_text: null }, { plain_text: false }, { plain_text: ['a', null, ['b', 1e21]] }, { plain_text: {} }, 'x'] } }] }), 200],
    ...broken, ...redirects,
  ];
  const paragraph = (...texts) => ({ paragraph: { elements: texts.map((content) => ({ textRun: { content } })) } });
  const google = [
    ['document', json({ title: '設計書', body: { content: [{ sectionBreak: {} }, paragraph('見出し\n'), paragraph('  本文 ', '続き \u3000\n'), paragraph('\n'), paragraph(), { paragraph: { elements: [{ inlineObjectElement: {} }, { textRun: {} }, { textRun: null }] } }, { table: {} }, paragraph('終わり')] } }), 200],
    ['no body', json({ title: 't' }), 200], ['no title', json({ body: {} }), 200], ['null title', json({ title: null, body: null }), 200], ['empty title', json({ title: '' }), 200], ['number title', json({ title: 5 }), 200], ['object title', json({ title: { b: 1, a: [null] } }), 200],
    ['content object', json({ body: { content: {} } }), 502], ['content number', json({ body: { content: 1 } }), 502], ['content text', json({ body: { content: 'abc' } }), 200], ['body text', json({ body: 'abc' }), 200], ['null element', json({ body: { content: [null] } }), 502],
    ['elements text', json({ body: { content: [{ paragraph: { elements: 'x' } }] } }), 502], ['null run', json({ body: { content: [{ paragraph: { elements: [null] } }] } }), 502],
    ['odd paragraphs', json({ body: { content: [{ paragraph: 0 }, { paragraph: '' }, { paragraph: 'x' }, { paragraph: {} }, 5, 'x', { paragraph: { elements: [{ textRun: { content: 7 } }, { textRun: 'x' }] } }] } }), 200],
    ...broken, ...redirects,
  ];
  const page = (value, title) => json({ title, body: { storage: { value } } });
  const confluence = [
    ['page', page('<h1>題</h1><p>一<br/>二&nbsp;&amp;&lt;三&gt;</p><p class="x">四</p><ac:x a="1">五</ac:x>', '手順'), 200], ['no title', page('<p>x</p>'), 200], ['number title', page('', 5), 200], ['no storage', json({ body: {} }), 200], ['null value', page(null, 'x'), 200], ['number value', page(5, 'x'), 502],
    ...broken.map(([name, handler, status]) => [name, handler, status]), ...redirects.map(([name, handler]) => [name, handler, 502]),
  ];
  return { notion, 'google-docs': google, confluence };
}

const FAKE_ENV = {
  NOTION_INTEGRATION_TOKEN: 'fake-notion', GOOGLE_DOCS_TOKEN: 'fake-google', CONFLUENCE_ORIGIN: CONFLUENCE, CONFLUENCE_USER: 'fake-user@example.test', CONFLUENCE_TOKEN: 'fake-confluence',
};

async function contentSetup() {
  const HEADERS = ['authorization', 'accept', 'notion-version', 'content-type'];
  const other = await fakeUpstream((req, res) => replyJson(res, 200, { title: '別の場所', results: [block('paragraph', '別の場所')] }), { headers: HEADERS });
  const cases = upstreamCases(() => other.url);
  // どの場合かは、要求の path に入れた番号で決める
  const answer = (kind, pattern) => async (req, res) => {
    if (req.url.startsWith('/moved')) return replyJson(res, 200, { title: '移動先', results: [block('paragraph', '移動先')] });
    if (req.url === '/loop') return redirect(302, '/loop')(req, res);
    return cases[kind][Number(pattern.exec(req.url)[1])][1](req, res);
  };
  const notion = await fakeUpstream(answer('notion', /^\/v1\/blocks\/[^/]*?0*(\d+)\/children/), { headers: HEADERS });
  const google = await fakeUpstream(answer('google-docs', /^\/v1\/documents\/doc-(\d+)_x$/), { headers: HEADERS });
  const confluence = await fakeUpstream(answer('confluence', /^\/wiki\/rest\/api\/content\/1(\d+)\?/), { headers: HEADERS });
  const all = { notion, google, confluence, other };
  return {
    env: FAKE_ENV,
    originMap: { 'https://api.notion.com': notion.url, 'https://docs.googleapis.com': google.url, [CONFLUENCE]: confluence.url },
    replace: new Map(Object.entries(all).map(([name, fake]) => [fake.url, `<${name}>`])),
    cleanup: () => { for (const fake of Object.values(all)) fake.close(); },
    cases, all,
  };
}

function urlFor(kind, index) {
  if (kind === 'notion') return `https://www.notion.so/team/Page-${String(index).padStart(32, '0')}?v=1`;
  if (kind === 'google-docs') return `https://docs.google.com/document/d/doc-${index}_x/edit#heading`;
  return `${CONFLUENCE}/wiki/spaces/P/pages/1${index}/title`;
}

async function contentRun(kit) {
  const { a, b } = await world(kit);
  const send = sender(kit);
  const add = async (kind, url, title = '保存した題') => (await kit.seed('POST', `${a.P}/references`, { target_kind: 'project', target_id: a.project.id, url, title, kind })).reference.id;
  const content = async (label, kind, url, status) => send(label, 'GET', `${a.P}/references/${await add(kind, url)}/content`, status);

  for (const [kind, list] of Object.entries(kit.setup.cases)) {
    for (const [index, [name, , status]] of list.entries()) await content(`${kind}: ${name}`, kind, urlFor(kind, index), status);
  }
  // URL から id を読む
  await content('notion: no page id', 'notion', 'https://www.notion.so/team/Page', 502);
  await content('notion: dashed id', 'notion', 'https://www.notion.so/00000000-0000-0000-0000-000000000000', 502);
  await content('notion: long hex', 'notion', `https://www.notion.so/${'0'.repeat(32)}ABCDEF`, 200);
  await content('notion: letters before the id', 'notion', `https://www.notion.so/xyzABCD${'0'.repeat(28)}`, 200);
  await content('google: no document id', 'google-docs', 'https://docs.google.com/document/u/0/', 502);
  await content('google: second match', 'google-docs', 'https://docs.google.com/document/d/?next=/document/d/doc-0_x', 200);
  for (const [label, url, status] of [
    ['query page id', `${CONFLUENCE}/wiki/viewpage.action?pageId=10`, 200], ['no page id', `${CONFLUENCE}/wiki/display/P/Title`, 400], ['bad page id', `${CONFLUENCE}/wiki?pageId=1a`, 400], ['another host', 'https://evil.example.test/pages/10', 403],
    ['http', 'http://docs.example.test/pages/10', 403], ['another port', `${CONFLUENCE}:8443/pages/10`, 403], ['credentials', 'https://u:p@docs.example.test/pages/10', 403], ['default port', `${CONFLUENCE}:443/pages/10`, 200], ['host suffix', `${CONFLUENCE}.evil.test/pages/10`, 403],
  ]) await content(`confluence: ${label}`, 'confluence', url, status);
  for (const kind of ['web', 'figma', 'github', 'google-sheet']) await content(`unsupported ${kind}`, kind, 'https://example.test/資料?q=1', 501);

  const id = await add('notion', urlFor('notion', 0));
  await send('another project', 'GET', `${b.P}/references/${id}/content`, 404);
  await send('missing reference', 'GET', `${a.P}/references/${NONE}/content`, 404);
  await send('missing project', 'GET', `/api/projects/${NONE}/references/${id}/content`, 403);
  for (const [name, fake] of Object.entries(kit.setup.all)) for (const request of fake.requests) kit.record(`-- ${name} received`, request);
  await kit.dump('audit', AUDIT);
}

// 設定が無い・読めないとき。外へは 1 つも繋がない
function unconfigured(name, env, statuses) {
  return {
    name, modes: ['node', 'native'],
    async setup() {
      const fake = await fakeUpstream((req, res) => replyJson(res, 200, {}));
      return { env, originMap: { 'https://api.notion.com': fake.url, 'https://docs.googleapis.com': fake.url, [CONFLUENCE]: fake.url }, cleanup: () => fake.close(), fake };
    },
    async run(kit) {
      const { a } = await world(kit);
      for (const [kind, url, status] of [['notion', urlFor('notion', 0), statuses[0]], ['google-docs', urlFor('google-docs', 0), statuses[1]], ['confluence', urlFor('confluence', 0), statuses[2]], ['confluence', 'https://evil.example.test/', statuses[2]]]) {
        const id = (await kit.seed('POST', `${a.P}/references`, { target_kind: 'project', target_id: a.project.id, url, title: 't', kind })).reference.id;
        await kit.request(`${kind} ${url}`, { method: 'GET', path: `${a.P}/references/${id}/content`, status });
      }
      kit.record('upstream requests', kit.setup.fake.requests);
    },
  };
}

// ── Unity (PraeformaApi.cs) ─────────────────────────────────────────────

/**
 * Unity のエディタが送る形。Content-Type と Accept を付け、書き込みにも Origin を付けない。
 * 本文は JsonUtility.ToJson の形: 全部の欄が出て、入れていない文字列は ""、配列は [] になる。
 */
async function unity(kit, { a }, auth = {}) {
  const local = !kit.multiUser;
  const headers = { ...auth, origin: undefined, accept: 'application/json' };
  const send = sender(kit, headers);
  const get = (label, path, status = 200) => kit.request(`unity ${label}`, { method: 'GET', path, status, headers: { ...headers, 'content-type': undefined } });
  const refs = `${a.P}/references`;
  const list = `${refs}?target_kind=domain&target_id=${a.domain.id}`;
  const reference = { target_kind: 'domain', target_id: a.domain.id, url: 'https://github.com/x/y', title: 'リポジトリ', description: '', kind: '', display_mode: 'link', ordinal: 0 };
  await get('list references', list);
  // 個人用モードは Origin の無い書き込みを受けない (今の Node 版と同じ)
  await send('unity create reference as sent (kind is "")', 'POST', refs, local ? 403 : 400, reference);
  const { kind: _kind, ...withoutKind } = reference;
  const created = await send('unity create reference without kind', 'POST', refs, local ? 403 : 201, withoutKind);
  await get('list references after', list);
  await send('unity delete reference', 'DELETE', `${refs}/${created?.reference?.id ?? NONE}`, local ? 403 : 200, undefined, { headers: { ...headers, 'content-type': undefined } });

  const F = `${a.P}/feedback`;
  await get('list feedback', `${F}?limit=50&offset=0`);
  await get('list feedback filtered', `${F}?limit=10&offset=0&layout=${a.layout.id}&object=${a.object.id}&layout_object=x&state=open`);
  const feedbackBody = { layout_id: '', object_id: '', layout_object_id: '', scene_path: '', world_position: [], screen_position: [], title: 'HP', body: '本文', priority: 'medium', category: 'question', labels: [] };
  await send('unity create feedback as sent (no position)', 'POST', F, local ? 403 : 400, feedbackBody);
  await send('unity create feedback as sent (empty ids)', 'POST', F, local ? 403 : 400, { ...feedbackBody, world_position: [1.25, 0, -3], screen_position: [0, 0] });
  const made = await send('unity create feedback with ids', 'POST', F, local ? 403 : 201, { title: 'HP', body: '本文', priority: 'medium', category: 'question', labels: [], object_id: a.object.id, scene_path: 'Root/HP', world_position: [1.25, 0, -3.5] });
  await get('get feedback', `${F}/${made?.feedback?.id ?? NONE}`, local ? 404 : 200);
  await kit.dump('references', REFERENCES);
  await kit.dump('feedback', FEEDBACK);
}

export default [
  { name: '09-references', async run(kit) { await references(kit, await world(kit)); } },
  { name: '09-feedback', async run(kit) { await feedback(kit, await world(kit)); } },
  { name: '09-assets', async run(kit) { await assets(kit, await world(kit)); } },
  { name: '09-reference-content', setup: contentSetup, run: contentRun },
  unconfigured('09-content-unconfigured', Object.fromEntries(Object.keys(FAKE_ENV).map((name) => [name, undefined])), [502, 502, 502]),
  unconfigured('09-content-bad-settings', { ...FAKE_ENV, NOTION_INTEGRATION_TOKEN: '', GOOGLE_DOCS_TOKEN: '', CONFLUENCE_ORIGIN: `${CONFLUENCE}/wiki` }, [502, 502, 400]),
  { name: '09-unity-local', async run(kit) { await unity(kit, await world(kit)); } },
  {
    name: '09-multi-user',
    multiUser: true,
    setup: () => ({ env: Object.fromEntries(Object.keys(FAKE_ENV).map((name) => [name, undefined])) }),
    async run(kit) {
      const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
      const owner = await bearer('user-owner', { displayName: 'オーナー' });
      kit.seedHeaders = owner;
      const places = await world(kit);
      const { a } = places;
      const people = { nobody: {}, outsider: await bearer('user-outsider'), owner };
      for (const role of ['viewer', 'reviewer', 'programmer', 'designer', 'planner']) {
        await kit.seed('POST', `${a.P}/members`, { user_id: `user-${role}`, role });
        people[role] = await bearer(`user-${role}`);
      }
      const target = { target_kind: 'project', target_id: a.project.id };
      const ref = (await kit.seed('POST', `${a.P}/references`, { ...target, url: 'https://example.test', title: '元' })).reference.id;
      const fid = (await kit.seed('POST', `${a.P}/feedback`, { title: '元' })).feedback.id;
      const asset = (await kit.seed('POST', `${a.P}/assets`, { name: '元', kind: 'image' })).asset.id;
      for (const [who, headers] of Object.entries(people)) {
        const send = sender(kit, headers);
        const member = !['nobody', 'outsider'].includes(who);
        // 期待: token が無ければ 401、役割が足りなければ 403
        const gate = (roles, ok) => (who === 'nobody' ? 401 : roles.includes(who) ? ok : 403);
        const all = member ? [who] : [];
        const step = (label, method, path, status, body) => send(`${who}: ${label}`, method, a.P + path, status, body);
        await tick();
        await step('list references', 'GET', `/references?target_kind=project&target_id=${a.project.id}`, gate(all, 200));
        const made = await step('create reference', 'POST', '/references', gate(['owner', 'planner'], 201), { ...target, url: 'https://example.test', title: who });
        await step('reference content', 'GET', `/references/${ref}/content`, gate(all, 501));
        await step('delete reference', 'DELETE', `/references/${made?.reference?.id ?? ref}`, gate(['owner', 'planner'], 200));
        await step('list assets', 'GET', '/assets', gate(all, 200));
        const uploaders = ['owner', 'planner', 'designer'];
        await step('create asset', 'POST', '/assets', gate(uploaders, 201), { name: who, kind: 'image' });
        await step('presign', 'POST', `/assets/${asset}/presign`, gate(uploaders, 200), { filename: 'a.png', content_type: 'image/png' });
        await step('finalize', 'PATCH', `/assets/${asset}`, gate(uploaders, 200), { storage_url: `s3://${who}` });
        await step('link', 'PUT', '/assets/links', gate(uploaders, 200), { object_id: a.object.id, platform: 'web', asset_id: asset });
        await step('upload stub', 'PUT', `/assets/${asset}/upload-stub`, gate(uploaders, 501));
        // 検査の順番: 本文が壊れていても認証と役割が先
        await step('bad body', 'POST', '/assets', gate(uploaders, 400), {});
        await step('bad reference body', 'POST', '/references', gate(['owner', 'planner'], 400), {});
        // 指摘 (spec/data/schema/feedback.md の「権限」)。fid は owner が書いた物
        const writers = ['owner', 'planner', 'designer', 'programmer', 'reviewer'], closers = ['owner', 'planner'];
        await step('bad feedback body', 'POST', '/feedback', gate(writers, 400), {});
        await step('list feedback', 'GET', '/feedback', gate(all, 200));
        const own = (await step('create feedback', 'POST', '/feedback', gate(writers, 201), { title: who }))?.feedback?.id ?? fid;
        await step('get feedback', 'GET', `/feedback/${fid}`, gate(all, 200));
        await step('comment', 'POST', `/feedback/${fid}/comments`, gate(writers, 201), { body: who });
        await step('close feedback', 'PATCH', `/feedback/${fid}`, gate(closers, 200), { state: 'resolved' });
        await step('start feedback', 'PATCH', `/feedback/${fid}`, gate([...closers, 'programmer'], 200), { state: 'in-progress' });
        await step('start and assign feedback', 'PATCH', `/feedback/${fid}`, gate(closers, 200), { state: 'open', assignee_user_id: 'x' });
        await step('edit feedback', 'PATCH', `/feedback/${fid}`, gate(closers, 200), { title: who });
        await step('empty patch', 'PATCH', `/feedback/${fid}`, gate(closers, 200), {});
        await step('edit own feedback', 'PATCH', `/feedback/${own}`, gate(writers, 200), { title: `${who} 2`, state: 'open' });
        await step('close own feedback', 'PATCH', `/feedback/${own}`, gate(closers, 200), { state: 'wont-fix' });
        await step('patch a missing feedback', 'PATCH', `/feedback/${NONE}`, gate(writers, 404), { title: who });
      }
      await unity(kit, places, owner);
      await kit.dump('comments', COMMENTS);
      await kit.dump('assets', ASSETS);
      await kit.dump('links', LINKS);
      await kit.dump('audit', AUDIT);
    },
  },
];
