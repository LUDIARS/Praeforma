// 受け入れの run の event・評価・終了 (/acceptance/runs/:rid) と、ブランチの写し (/branch-snapshot)。
// 写しは手元に作った git リポジトリから読む。写しの中身には ULID が入り、コミットの id は構成ごとに違うので記号にする。
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdirSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';

const REPO = '見本 アプリ';

/** 使い捨ての git リポジトリ。日付を固定し、手元の git の設定を読まない。 */
class Repo {
  constructor(dir, kit) {
    this.dir = dir;
    this.kit = kit;
    this.count = 0;
    mkdirSync(dir, { recursive: true });
    this.git(['init', '-q', '-b', 'main']);
  }

  git(args, time = 0) {
    const date = `${1_780_000_000 + time} +0900`;
    return execFileSync('git', ['-C', this.dir, ...args], {
      encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'],
      env: { PATH: process.env.PATH, GIT_CONFIG_GLOBAL: '/dev/null', GIT_CONFIG_NOSYSTEM: '1', GIT_AUTHOR_NAME: 'a', GIT_AUTHOR_EMAIL: 'a@example.test',
        GIT_COMMITTER_NAME: 'a', GIT_COMMITTER_EMAIL: 'a@example.test', GIT_AUTHOR_DATE: date, GIT_COMMITTER_DATE: date },
    }).trim();
  }

  /** 空のツリーから files だけを持つ枝を作る。time が大きいほど新しい。 */
  branch(name, files, time) {
    this.git(['checkout', '-q', '--orphan', name]);
    this.git(['rm', '-rfq', '--ignore-unmatch', '.']);
    rmSync(join(this.dir, '.praeforma'), { recursive: true, force: true });
    for (const [path, content] of Object.entries(files)) {
      mkdirSync(dirname(join(this.dir, path)), { recursive: true });
      writeFileSync(join(this.dir, path), content);
    }
    this.git(['add', '-A']);
    this.git(['commit', '-q', '--allow-empty', '-m', name], time);
    const commit = this.git(['rev-parse', 'HEAD']);
    this.kit.hashes.set(commit, `<commit ${name}>`);
    return commit;
  }
}

function nameHashes(kit) {
  kit.hashes = new Map();
  const normalize = kit.normalize;
  kit.normalize = (text) => normalize([...kit.hashes].reduce((out, [hash, name]) => out.split(hash).join(name), text));
}

const EVENT_ITEMS = [
  ['sequence pass', '{"sequence":[{"name":"spawn"},{"name":"hit"}],"within_ms":500}'],
  ['sequence late', '{"sequence":[{"name":"spawn"},{"name":"hit"}],"within_ms":499}'],
  ['sequence partial', '{"sequence":[{"name":"spawn"},{"name":"clear"}]}'],
  ['count ge', '{"count":{"name":"hit"},"ge":2}'],
  ['count window edge', '{"count":{"name":"hit"},"ge":2,"within_ms":1000}'],
  ['count window short', '{"count":{"name":"hit"},"ge":2,"within_ms":999}'],
  ['count eq and null window', '{"count":{"name":"敵が出る"},"eq":0,"within_ms":null}'],
  ['within pass', '{"within_ms":500,"must_emit":{"name":"hit"}}'],
  ['within late', '{"within_ms":499,"must_emit":{"name":"hit"}}'],
  ['within without a limit', '{"must_emit":{"name":"hit"}}'],
  ['unknown kind', '{"never":{"name":"hit"}}'],
  ['array', '[{"sequence":[]}]'],
  ['broken: truncated', '{"sequence":[{"name":"spawn"}'],
  ['broken: line and column', '{\n  "count": {"name":"hit"},\r\n  "ge": 3,\n}'],
  ['broken: words', '敵が出てから当たるまで 😀 5 秒以内であること'],
  ['broken: cut inside an emoji', '[1234567890, 😀😀😀😀😀😀😀😀]'],
  ['broken: escape', '{"count":{"name":"\\hit"}}'],
  ['broken: js', 'events.length > 3'],
  ['disabled', '{"count":{"name":"hit"}}', { enabled: false }],
  ['empty', 'x'],	// 口は空の式を断るので、登録してから DB で空にする
];

async function acceptance(kit, { auth = {}, people = [] }) {
  const project = (await kit.seed('POST', '/api/projects', { name: '受け入れ', org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  await addMembers(kit, P, people);
  const layout = (await kit.seed('POST', `${P}/layouts`, { name: 'Main' })).layout;
  const domain = (await kit.seed('POST', `${P}/domains`, { name: 'Core' })).domain;
  const send = (label, method, path, status, body, headers = auth) => kit.request(label, { method, path, status, headers, ...(typeof body === 'string' ? { raw: body } : { body }) });
  const startRun = async () => (await kit.seed('POST', `${P}/acceptance/runs`, { layout_id: layout.id, platform: 'web' })).run.id;
  const rid = await startRun();
  const R = `${P}/acceptance/runs/${rid}`;

  // event の受け入れ条件がまだ無い
  await send('evaluate without any criteria', 'POST', `${R}/evaluate-events`, 200);
  await kit.seed('POST', `${P}/specs`, { code: 'EV-1', title: 'event', targets: [{ kind: 'domain', ref_id: domain.id }], acceptance: [
    ...EVENT_ITEMS.map(([text, expression, extra]) => ({ text, level: 'event', expression, ...extra })),
    { text: '手で見る', level: 'manual' }, { text: '式', level: 'assertion', expression: 'x > 1' },
  ] });
  await kit.db.query("UPDATE spec_acceptance SET expression = '' WHERE text = 'empty'");

  // 受け取りの検査
  const post = (label, status, body) => send(`events: ${label}`, 'POST', `${R}/events`, status, body);
  await post('not json', 400, '{');
  await post('no body', 400, '');
  await post('missing', 400, {});
  await post('not an array', 400, { events: {} });
  await post('bad items', 400, { events: [{ name: '', ts: 0 }, { name: 'x'.repeat(121), ts: 1.5 }, { name: 1, ts: '1' }, {}, null, { name: 'a', ts: 1, payload: [] }, { name: 'a', ts: -1, payload: null }] });
  await post('empty', 200, { events: [] });
  await send('evaluate with no events', 'POST', `${R}/evaluate-events`, 200);
  await kit.dump('results with no events', 'SELECT status, observed, error_message, log_excerpt, duration_ms, run_id, acceptance_id FROM acceptance_results ORDER BY id');

  await post('two batches: 1', 200, { events: [{ name: 'spawn', ts: 1000, payload: { x: 1, deep: [{}] } }, { name: 'move', ts: 1200, extra: 1 }], more: 1 });
  await post('two batches: 2', 200, { events: [{ name: 'hit', ts: 1500 }, { name: 'hit', ts: 2000 }, { name: 'end', ts: 9e15 }] });
  await send('evaluate', 'POST', `${R}/evaluate-events`, 200, {});
  await send('evaluate again', 'POST', `${R}/evaluate-events`, 200, 'the body is ignored');
  await send('results of the run', 'GET', R, 200);

  // 別の run の event とは混ざらない。5000 件を超えると古いものから捨てる
  const second = `${P}/acceptance/runs/${await startRun()}`;
  await send('evaluate another run', 'POST', `${second}/evaluate-events`, 200);
  const many = (from, count, name) => ({ events: Array.from({ length: count }, (_, i) => ({ name, ts: from + i })) });
  await send('4999 events', 'POST', `${second}/events`, 200, many(1, 4999, 'spawn'));
  await send('the 5000th event', 'POST', `${second}/events`, 200, many(5000, 1, 'spawn'));
  await send('the oldest events are dropped', 'POST', `${second}/events`, 200, many(5001, 3, 'hit'));
  await send('evaluate 5000 events', 'POST', `${second}/evaluate-events`, 200);
  await send('more than 5000 at once', 'POST', `${second}/events`, 200, many(1, 5010, 'hit'));
  await send('evaluate after the overflow', 'POST', `${second}/evaluate-events`, 200);

  // 評価が例外になる式。保存した結果は前のまま
  for (const expression of ['null', '[1', '5', '"sequence"', '{"sequence":null}', '{"count":null}', '{"must_emit":null}']) {
    await kit.db.query("UPDATE spec_acceptance SET expression = $1 WHERE text = 'array'", [expression]);
    await send(`evaluate ${expression}`, 'POST', `${R}/evaluate-events`, expression === '[1' ? 200 : 500);
  }
  await kit.dump('results after a failure', 'SELECT status, observed, error_message, run_id, acceptance_id FROM acceptance_results ORDER BY id');
  await kit.db.query("UPDATE spec_acceptance SET expression = '{\"sequence\":\"ab\"}' WHERE text = 'array'");

  // 終了
  const finish = (label, status, body, target = R) => send(`finish: ${label}`, 'POST', `${target}/finish`, status, body);
  await finish('not json', 400, 'x');
  await finish('bad status', 400, { status: 'running' });
  await finish('bad summary', 400, { status: 'passed', summary: { pass: '1', fail: null } });
  await finish('summary is an array', 400, { status: 'passed', summary: [] });
  await finish('passed', 200, { status: 'passed', summary: { pass: 3, 2: 1, 1: 0.5, '敵': -1, __proto: 0 }, extra: 1 });
  await send('evaluate after finish (the events are gone)', 'POST', `${R}/evaluate-events`, 200);
  await post('after finish', 200, { events: [{ name: 'hit', ts: 5 }] });
  await finish('again without a summary', 200, { status: 'aborted' });
  await finish('empty summary', 200, { status: 'error', summary: {} }, second);

  // 無い run と、別の project の run。どちらも 404 で、何も変わらない
  const other = (await kit.seed('POST', '/api/projects', { name: '別の受け入れ', org_id: 'org' })).project;
  const O = `/api/projects/${other.id}`;
  const otherLayout = (await kit.seed('POST', `${O}/layouts`, { name: 'Main' })).layout;
  const otherDomain = (await kit.seed('POST', `${O}/domains`, { name: 'Core' })).domain;
  await kit.seed('POST', `${O}/specs`, { code: 'EV-1', title: 'other', targets: [{ kind: 'domain', ref_id: otherDomain.id }],
    acceptance: [{ text: '別の条件', level: 'event', expression: '{"count":{"name":"hit"},"ge":1}' }] });
  const otherRun = (await kit.seed('POST', `${O}/acceptance/runs`, { layout_id: otherLayout.id, platform: 'web' })).run.id;
  const { rows: [foreign] } = await kit.db.query("SELECT id FROM spec_acceptance WHERE text = '別の条件'");
  const { rows: [own] } = await kit.db.query("SELECT id FROM spec_acceptance WHERE text = '手で見る'");
  const result = (id) => ({ results: [{ acceptance_id: id, status: 'pass' }] });
  for (const [label, target] of [['missing run', `${P}/acceptance/runs/no-such-run`], ['run of another project', `${P}/acceptance/runs/${otherRun}`]]) {
    await send(`${label}: get`, 'GET', target, 404);
    await send(`${label}: events`, 'POST', `${target}/events`, 404, { events: [{ name: 'hit', ts: 1 }] });
    await send(`${label}: evaluate`, 'POST', `${target}/evaluate-events`, 404);
    await send(`${label}: results`, 'POST', `${target}/results`, 404, result(own.id));
    await finish(label, 404, { status: 'failed' }, target);
  }
  await send('results of another project', 'POST', `${R}/results`, 400, result(foreign.id));
  await send('results of a missing criterion', 'POST', `${R}/results`, 400, result('none'));
  await send('results', 'POST', `${R}/results`, 200, result(own.id));
  await send('start on the layout of another project', 'POST', `${P}/acceptance/runs`, 400, { layout_id: otherLayout.id, platform: 'web' });
  // 評価するのは自分の project の条件だけ。削除した仕様の条件も見ない
  await send('evaluate in the other project', 'POST', `${O}/acceptance/runs/${otherRun}/evaluate-events`, 200);
  await kit.db.query('UPDATE specs SET deleted_at = now() WHERE project_id = $1', [other.id]);
  await send('evaluate without live specs', 'POST', `${O}/acceptance/runs/${otherRun}/evaluate-events`, 200);

  // project が無い・役割
  await send('missing project', 'POST', `/api/projects/none/acceptance/runs/${rid}/events`, 403, { events: [] });
  for (const { name, headers, role } of people) {
    const expect = (ok) => denied(role, ['owner', 'planner', 'designer', 'programmer']) ?? ok;
    await send(`${name}: events`, 'POST', `${R}/events`, expect(200), { events: [{ name: 'spawn', ts: 7 }] }, headers);
    await send(`${name}: bad events`, 'POST', `${R}/events`, expect(400), '{', headers);
    await send(`${name}: evaluate`, 'POST', `${R}/evaluate-events`, expect(200), undefined, headers);
    await send(`${name}: finish`, 'POST', `${R}/finish`, expect(200), { status: 'failed' }, headers);
  }
  await kit.dump('results', 'SELECT status, observed, error_message, log_excerpt, duration_ms, run_id, acceptance_id FROM acceptance_results ORDER BY id');
  await kit.dump('runs', 'SELECT id, status, summary, finished_at IS NULL AS open, triggered_by FROM acceptance_runs ORDER BY id');
  await kit.dump('audit', "SELECT project_id, actor_user_id, actor_display_name, action, target_kind, target_id, meta FROM audit_log WHERE action LIKE 'acceptance.%' ORDER BY id");
}

async function snapshots(kit, { auth = {}, people = [] }) {
  nameHashes(kit);
  const root = kit.setup.root;
  const project = (await kit.seed('POST', '/api/projects', { name: REPO, org_id: 'org' })).project;
  const P = `/api/projects/${project.id}`;
  const S = `${P}/branch-snapshot`;
  await addMembers(kit, P, people);
  const get = (label, path, status, headers = auth) => kit.request(label, { method: 'GET', path, status, headers });
  const put = (label, status, body, headers = auth) => kit.request(label, { method: 'PUT', path: `${S}/binding`, status, headers, ...(typeof body === 'string' ? { raw: body } : { body }) });

  // 中身の無い project と、リポジトリの無い置き場
  await get('empty project', S, 200);
  await get('no repository', `${S}/branches`, 409);

  const domain = (await kit.seed('POST', `${P}/domains`, { name: '戦闘 | 核', anatomia_domain: 'battle' })).domain;
  const layouts = [];
  for (const name of ['タイトル', 'バトル "1"', 'あ\n画面']) layouts.push((await kit.seed('POST', `${P}/layouts`, { name, description: '説明\r\n2 行目' })).layout);
  await kit.seed('POST', `${P}/specs`, { code: 'S-2', title: 'HP', description: '減る\n増える', targets: [{ kind: 'layout', ref_id: layouts[0].id }, { kind: 'domain', ref_id: domain.id }],
    acceptance: [{ text: '0 で終わる' }, { text: '使わない', enabled: false }] });
  await kit.seed('POST', `${P}/transitions`, { from_layout_id: layouts[0].id, to_layout_id: layouts[1].id, trigger: 'tap', condition: 'HP > 0' });
  const current = JSON.parse((await get('snapshot', S, 200)).body).files;
  assert.equal(current.length, 4);
  const files = Object.fromEntries(current.map((f) => [f.path, f.content]));

  // リポジトリ
  const repo = new Repo(join(root, REPO), kit);
  await get('a repository without branches', `${S}/branches`, 200);
  repo.branch('main', { 'README.md': '写しなし' }, 0);
  repo.branch('same', { ...files, 'src/あ.txt': 'x' }, 100);
  repo.branch('機能/手で変えた写し', { ...files, '.praeforma/spec.md': `${files['.praeforma/spec.md']}人の追記\n`, '.praeforma/メモ.md': 'm', '.praeforma/notes.md': 'n' }, 90);
  const old = JSON.parse(files['.praeforma/manifest.json']);
  repo.branch('old', { ...files, '.praeforma/manifest.json': JSON.stringify({ ...old, specVersion: '0.0.1', files: [...old.files, '.praeforma/gone.json', '.praeforma/a/b.md'] }),
    '.praeforma/gone.json': '{}', '.praeforma/a/b.md': '1', '.praeforma/a/human.md': '2' }, 80);
  const { '.praeforma/flow.mmd': _, ...withoutFlow } = files;
  repo.branch('missing-file', withoutFlow, 70);
  repo.branch('no-manifest', { '.praeforma/notes.md': 'だけ' }, 60);
  repo.branch('broken-manifest', { ...files, '.praeforma/manifest.json': '{' }, 50);
  repo.branch('bom-manifest', { ...files, '.praeforma/manifest.json': `\ufeff${files['.praeforma/manifest.json']}` }, 40);
  repo.branch('crlf', Object.fromEntries(Object.entries(files).map(([path, text]) => [path, text.replaceAll('\n', '\r\n')])), 30);
  repo.branch('bytes', { ...files, '.praeforma/spec.md': Buffer.from([0xff, 0xfe, 0x41, 0x0a]) }, 20);
  const listed = JSON.parse((await get('branches', `${S}/branches`, 200)).body).items;
  // 日付は決めた値なので、記号 (<ts>) にせずに比べる
  kit.record('branch dates', listed.map((b) => b.updatedAt.replaceAll(':', '.')));

  // 写しを比べる相手は今の DB
  await kit.seed('PATCH', `${P}/layouts/${layouts[0].id}`, { name: '題' });
  await get('branches after a change', `${S}/branches`, 200);

  // 50 本を超える枝。日付が同じものは名前の順
  const base = repo.branch('many', { x: '1' }, 200);
  for (let i = 0; i < 55; i += 1) repo.git(['branch', `n/${String(i).padStart(2, '0')}`, base]);
  await get('50 of 65 branches', `${S}/branches`, 200);

  // 結び付け
  for (const name of ['Other', 'Bound Repo', 'broken']) mkdirSync(join(root, name, '.git'), { recursive: true });
  mkdirSync(join(root, 'plain'));
  symlinkSync(join(root, 'Other'), join(root, 'link'));
  new Repo(join(root, 'Other'), kit).branch('trunk2', {}, 0);
  const other = new Repo(join(root, 'Bound Repo'), kit);
  // 64 件を超える写しは、名前の順に先の 64 件だけを読む (spec.md などが範囲の外になる)。1 件ごとに git を起動するので別のリポジトリに分ける
  other.branch('trunk', { ...files, ...Object.fromEntries(Array.from({ length: 70 }, (_, i) => [`.praeforma/f${String(i).padStart(2, '0')}.md`, 'x'])) }, 0);
  for (const [name, body] of Object.entries({ 'not json': 'x', missing: {}, empty: { repoDir: '  ' }, long: { repoDir: 'x'.repeat(256) }, number: { repoDir: 1 },
    'unknown key': { repoDir: 'Other', path: '/etc' }, array: [], 'not a repository': { repoDir: 'plain' }, link: { repoDir: 'link' }, unknown: { repoDir: 'none' },
    parent: { repoDir: '..' }, path: { repoDir: `./${REPO}` }, absolute: { repoDir: '/etc' } })) await put(`bind: ${name}`, 400, body);
  await put('bind', 200, { repoDir: ' BOUND repo ' });
  await get('the bound repository', `${S}/branches`, 200);
  await put('bind a repository that git cannot read', 200, { repoDir: 'broken' });
  await get('git fails', `${S}/branches`, 500);
  rmSync(join(root, 'broken'), { recursive: true });
  await get('the bound folder is gone', `${S}/branches`, 409);
  await kit.dump('project', 'SELECT id, name, repo_data_dir FROM projects ORDER BY id');
  await kit.db.query("UPDATE projects SET repo_data_dir = NULL, name = 'x', anatomia_repo = ' bound REPO ' WHERE id = $1", [project.id]);
  await get('found by the anatomia repository', `${S}/branches`, 200);

  await put('bind a small repository', 200, { repoDir: 'other' });
  await get('missing project', '/api/projects/none/branch-snapshot', 403);
  for (const { name, headers, role } of people) {
    const view = denied(role, ROLES) ?? 200;
    await get(`${name}: snapshot`, S, view, headers);
    await get(`${name}: branches`, `${S}/branches`, view, headers);
    await put(`${name}: bind`, denied(role, ['owner']) ?? 200, { repoDir: 'Other' }, headers);
    await put(`${name}: bad bind`, denied(role, ['owner']) ?? 400, {}, headers);
  }
  await kit.dump('project after', 'SELECT id, repo_data_dir FROM projects ORDER BY id');
  await kit.db.query('UPDATE projects SET deleted_at = now() WHERE id = $1', [project.id]);
  await get('deleted project: snapshot', S, 404);
  await get('deleted project: branches', `${S}/branches`, 404);
  await put('deleted project: bind', 404, { repoDir: 'Other' });
}

const setup = ({ work }) => {
  const root = join(work, 'リポジトリ 置き場');
  mkdirSync(root, { recursive: true });
  return { root, env: { PRAEFORMA_GIT_REPOS_ROOT: root } };
};

const ROLES = ['owner', 'planner', 'designer', 'programmer', 'reviewer', 'viewer'];

/** 役割の足りない人への status。足りていれば undefined。 */
function denied(role, allowed) {
  if (role === 'no token') return 401;
  return allowed.includes(role) ? undefined : 403;
}

async function addMembers(kit, P, people) {
  for (const { userId, role } of people) if (ROLES.includes(role)) await kit.seed('POST', `${P}/members`, { user_id: userId, role });
}

/** 複数人モードの利用者: 作った人 (auth) と、役割ごとの人・メンバーでない人・token の無い人。 */
async function signIn(kit) {
  const bearer = async (...args) => ({ authorization: `Bearer ${await kit.cernere.token(...args)}` });
  const auth = await bearer('user-creator', { displayName: '作った人' });
  kit.seedHeaders = auth;
  const people = [{ name: 'no token', role: 'no token', headers: {} }];
  for (const role of ['outsider', ...ROLES]) people.push({ name: role, role, userId: `user-${role}`, headers: await bearer(`user-${role}`) });
  return { auth, people };
}

export default [
  { name: '10-acceptance-local', run: (kit) => acceptance(kit, {}) },
  { name: '10-branch-snapshot-local', setup, run: (kit) => snapshots(kit, {}) },
  { name: '10-acceptance-multi-user', multiUser: true, run: async (kit) => acceptance(kit, await signIn(kit)) },
  { name: '10-branch-snapshot-multi-user', multiUser: true, setup, run: async (kit) => snapshots(kit, await signIn(kit)) },
];
