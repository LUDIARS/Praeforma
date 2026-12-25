#!/usr/bin/env node
// 段2の書き込みを Node 版と praeforma-native で突き合わせる。
// 同じ手順を 3 つの構成で、それぞれ空の DB に流し、応答と最後の DB の行を比べる:
//   node   = Node 版だけ
//   native = praeforma-native に直接 (下ごしらえのプロジェクトだけ同じ DB の Node 版で作る)
//   fwd    = PRAEFORMA_NATIVE_URL で native へ転送する Node 版 (移行中の実際の構成)
// ULID と時刻は毎回変わるので、出てきた順の記号 (<id1> …) と <ts> に置き換えてから比べる。
//
//   node native/tests/parity/write-parity.mjs --native <praeforma-native の実行ファイル> [--pg-bindir <dir>]
import { generationParity } from './generation-parity.mjs';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { freePort, migrate, repoRoot, send, serverRequire, start, startPostgres, waitHealthy } from './lib.mjs';

const { values } = parseArgs({ options: { native: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.native) {
  console.error('usage: write-parity.mjs --native <path to praeforma-native> [--pg-bindir <PostgreSQL bin dir>]');
  process.exit(2);
}

const PUBLIC_URL = 'https://pf.example.test';
const JSON_HEADERS = { origin: PUBLIC_URL, 'content-type': 'application/json' };

// 手順。各手順は前の手順の応答から id を拾える (ctx)。raw は JSON にせずそのまま送る本文
// 画像の先頭 (署名) と、data URL を作る。pad で末尾の '=' を出す長さに、size で中身の大きさを決める
const PNG = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 1];
const JPEG = [0xff, 0xd8, 0xff, 0xe0, 0, 0x10, 0x4a, 0x46, 0x49];
const WEBP = [...Buffer.from('RIFF'), 4, 0, 0, 0, ...Buffer.from('WEBP'), 0x56, 0x50, 0x38];
function img(type, pad = 0, size = 0) {
  const head = { png: PNG, jpeg: JPEG, webp: WEBP }[type];
  const bytes = Buffer.alloc(Math.max(size, head.length + pad));
  Buffer.from(head).copy(bytes);
  return `data:image/${type};base64,${bytes.toString('base64')}`;
}

function editorInput(c, expected_revision = 0, extra = {}) {
  return { canvas: uxCanvas(c, 'ok', expected_revision),
    sources: [{ id: 'src', frameId: 'f1', fingerprint: null, image: img('webp'), runtime: null, notes: [] }],
    layers: [{ id: 'layer', frameId: 'f1', layoutId: c.uxScene, layoutFrameId: 'f0' }],
    web: { version: 1, variants: [{ frameId: 'f1', nodes: [] }],
      styles: [{ className: 'example', device: 'mobile', declarations: { color: ' red ' } }] }, ...extra };
}
const editorPath = c => `${c.U}/layouts/${c.uxLegacy}/scene-editor`;
const steps = [
  { label: 'create root', method: 'POST', path: (c) => `${c.P}/domains`, save: 'root',
    body: { name: 'Root', color: '#112233', required_attrs: [{ name: 'hp', type: 'number', default: 1e21, extra: 1 }, { name: 'kind', type: 'enum', enum: ['a', 'b'] }],
      definition: { kind: 'core', value: '  核  ' }, unknown: true } },
  { label: 'create child', method: 'POST', path: (c) => `${c.P}/domains`, save: 'child',
    body: (c) => ({ name: 'Child', parent_id: c.root, max_count: 3, description: null, icon: 'i', anatomia_domain: 'anat' }) },
  { label: 'create plain', method: 'POST', path: (c) => `${c.P}/domains`, save: 'plain', body: { name: '平文 😀' } },
  { label: 'duplicate name', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'Root' } },
  { label: 'parent in other project', method: 'POST', path: (c) => `${c.P}/domains`, body: (c) => ({ name: 'Stray', parent_id: c.otherDomain }) },
  { label: 'empty parent is ignored', method: 'POST', path: (c) => `${c.P}/domains`, save: 'emptyParent', body: { name: 'Empty parent', parent_id: '' } },
  { label: 'not json', method: 'POST', path: (c) => `${c.P}/domains`, raw: 'name=x' },
  // NUL は Postgres が text に受けない。途中で切って保存しないこと
  { label: 'nul in name', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'a\u0000b' } },
  { label: 'nul after project id', method: 'GET', path: (c) => `${c.P}%00x/domains` },
  { label: 'trailing nul in project id', method: 'POST', path: (c) => `${c.P}%00/domains`, body: { name: 'NUL' } },
  { label: 'trailing space in id', method: 'PATCH', path: (c) => `${c.P}/domains/${c.root}%20`, body: { icon: 'x' } },
  { label: 'trailing nul in id', method: 'DELETE', path: (c) => `${c.P}/domains/${c.root}%00` },
  { label: 'empty body', method: 'POST', path: (c) => `${c.P}/domains`, raw: '' },
  { label: 'array body', method: 'POST', path: (c) => `${c.P}/domains`, body: [] },
  { label: 'bad fields', method: 'POST', path: (c) => `${c.P}/domains`,
    body: { name: '', color: 'red', max_count: 1.5, required_attrs: [{ name: '', type: 'x' }], definition: { kind: 'core', value: ' ' } } },
  { label: 'int overflow', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'Huge', max_count: 1e300 } },
  { label: 'duplicate keys and bom', method: 'POST', path: (c) => `${c.P}/domains`, save: 'dupKeys',
    raw: '\ufeff{"name":"first","name":"Dup keys","max_count":2,"max_count":5}' },
  { label: 'query does not leak into body', method: 'POST', path: (c) => `${c.P}/domains?name=FromQuery`, body: { name: 'FromBody' }, save: 'fromBody' },
  { label: 'no origin', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'No origin' }, headers: { 'content-type': 'application/json' } },
  { label: 'other origin', method: 'POST', path: (c) => `${c.P}/domains`, body: { name: 'Other origin' }, headers: { origin: 'https://evil.example.test', 'content-type': 'application/json' } },
  { label: 'project not mine', method: 'POST', path: () => '/api/projects/missing/domains', body: { name: 'x' } },
  { label: 'update child', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`,
    body: { name: 'Child 2', parent_id: null, required_attrs: [], max_count: null, color: '#AbCdEf', unknown: 1 } },
  { label: 'update self parent', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`, body: (c) => ({ parent_id: c.child }) },
  { label: 'update foreign parent', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`, body: (c) => ({ parent_id: c.otherDomain }) },
  { label: 'update parent', method: 'PATCH', path: (c) => `${c.P}/domains/${c.plain}`, body: (c) => ({ parent_id: c.root, description: 'd' }) },
  { label: 'update missing', method: 'PATCH', path: (c) => `${c.P}/domains/missing`, body: { name: 'x' } },
  { label: 'update other project', method: 'PATCH', path: (c) => `${c.P}/domains/${c.otherDomain}`, body: { name: 'hijack' } },
  { label: 'update bad body', method: 'PATCH', path: (c) => `${c.P}/domains/${c.child}`, body: { name: 1, icon: 'x'.repeat(81) } },
  { label: 'update empty', method: 'PATCH', path: (c) => `${c.P}/domains/${c.plain}`, body: {} },
  { label: 'update duplicate name', method: 'PATCH', path: (c) => `${c.P}/domains/${c.plain}`, body: { name: 'Root' } },
  // objects (routes/objects.ts)
  { label: 'object create', method: 'POST', path: (c) => `${c.P}/objects`, save: 'hero',
    body: (c) => ({ domain_id: c.child, label: 'Hero', description: '  trimmed  ', placeholder_color: '#AbCdEf', extra: 1 }) },
  { label: 'object create minimal', method: 'POST', path: (c) => `${c.P}/objects`, save: 'prop',
    body: (c) => ({ domain_id: c.root, label: 'Prop', description: null, parent_object_id: null }) },
  { label: 'object create foreign domain', method: 'POST', path: (c) => `${c.P}/objects`, body: (c) => ({ domain_id: c.otherDomain, label: 'x' }) },
  { label: 'object create bad', method: 'POST', path: (c) => `${c.P}/objects`,
    body: { domain_id: '', label: 'x'.repeat(201), placeholder_shape: 'y'.repeat(41), placeholder_color: 'red', description: 3 } },
  { label: 'object update', method: 'PATCH', path: (c) => `${c.P}/objects/${c.hero}`,
    body: (c) => ({ label: 'Hero 2', parent_object_id: c.prop, placeholder_image_asset_id: 'asset-1', description: null }) },
  { label: 'object update domain', method: 'PATCH', path: (c) => `${c.P}/objects/${c.prop}`, body: (c) => ({ domain_id: c.plain }) },
  { label: 'object update foreign domain', method: 'PATCH', path: (c) => `${c.P}/objects/${c.prop}`, body: (c) => ({ domain_id: c.otherDomain }) },
  { label: 'object update other project', method: 'PATCH', path: (c) => `${c.P}/objects/${c.otherObject}`, body: { label: 'hijack' } },
  { label: 'object update bad', method: 'PATCH', path: (c) => `${c.P}/objects/${c.hero}`, body: { label: '' } },
  { label: 'object update missing', method: 'PATCH', path: (c) => `${c.P}/objects/missing`, body: { label: 'x' } },
  { label: 'attrs replace', method: 'PUT', path: (c) => `${c.P}/objects/${c.hero}/attrs`,
    body: { attrs: [{ key: 'hp', value: 10 }, { key: 'tags', value: ['a', { b: 1.5e21 }] }, { key: 'json text', value: '{"x":1}' }, { key: 'flag', value: false }] } },
  { label: 'attrs replace again', method: 'PUT', path: (c) => `${c.P}/objects/${c.hero}/attrs`, body: { attrs: [{ key: 'hp', value: 11 }] } },
  { label: 'attrs bad', method: 'PUT', path: (c) => `${c.P}/objects/${c.hero}/attrs`, body: { attrs: [{ key: '', value: 1 }, {}] } },
  { label: 'attrs other project', method: 'PUT', path: (c) => `${c.P}/objects/${c.otherObject}/attrs`, body: { attrs: [] } },
  { label: 'attrs null value', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [{ key: 'a', value: 1 }, { key: 'b', value: null }] } },
  { label: 'attrs missing value', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [{ key: 'a' }] } },
  { label: 'attrs duplicate key', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [{ key: 'a', value: 1 }, { key: 'a', value: 2 }] } },
  { label: 'attrs empty', method: 'PUT', path: (c) => `${c.P}/objects/${c.prop}/attrs`, body: { attrs: [] } },
  { label: 'object read', method: 'GET', path: (c) => `${c.P}/objects/${c.hero}` },
  { label: 'object delete other project', method: 'DELETE', path: (c) => `${c.P}/objects/${c.otherObject}` },
  { label: 'object delete', method: 'DELETE', path: (c) => `${c.P}/objects/${c.prop}` },
  { label: 'object delete again', method: 'DELETE', path: (c) => `${c.P}/objects/${c.prop}` },
  { label: 'object update deleted', method: 'PATCH', path: (c) => `${c.P}/objects/${c.prop}`, body: { label: 'x' } },
  { label: 'objects list', method: 'GET', path: (c) => `${c.P}/objects` },
  // layouts (routes/layouts.ts)
  { label: 'layout create', method: 'POST', path: (c) => `${c.P}/layouts`, save: 'main',
    body: { name: 'Main', kind: 'world-2d', description: 'd', extra: 1 } },
  { label: 'layout create scene', method: 'POST', path: (c) => `${c.P}/layouts`, save: 'scene', body: { name: 'Scene', anatomia_scene_id: 'scn-1', is_default: true } },
  { label: 'layout create scene again', method: 'POST', path: (c) => `${c.P}/layouts`, body: { name: 'Scene 2', anatomia_scene_id: 'scn-1' } },
  { label: 'layout create bad', method: 'POST', path: (c) => `${c.P}/layouts`, body: { name: '', kind: 'x', is_default: 'y', anatomia_scene_id: '', description: null } },
  { label: 'layout update', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.main}`, body: { name: 'Main 2', is_default: true, anatomia_scene_id: 'ignored', description: null } },
  { label: 'layout update empty', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.main}`, body: {} },
  { label: 'layout update bad', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.main}`, body: { kind: 'ui-3d', name: 3 } },
  { label: 'layout update other project', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.otherLayout}`, body: { name: 'hijack' } },
  { label: 'placements insert', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`,
    pick: (j) => ({ place1: j.layout_objects[0]?.id, place2: j.layout_objects[1]?.id }),
    body: (c) => ({ items: [
      { object_id: c.hero, position: [1, 2.5, 3], rotation: [0, 0, 0, 1], ordinal: 2, extra: true },
      { object_id: c.prop, scale: [2, 2, 2], lock_transform: true, parent_layout_object_id: null },
    ] }) },
  { label: 'placements remove one', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`, body: (c) => ({ items: [{ id: c.place1, object_id: 'ignored' }] }) },
  { label: 'placements update', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`,
    body: (c) => ({ items: [{ id: c.place1, object_id: 'ignored', position: [9, 9, 9], lock_transform: true, ordinal: 0 }, { id: '', object_id: c.prop }] }) },
  { label: 'placements bad', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`,
    body: { items: [{ object_id: '', position: [1, 2], rotation: 'x', scale: [1, 'a', 3], ordinal: -1 }, { lock_transform: 1 }] } },
  { label: 'placements duplicate object', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`,
    body: (c) => ({ items: [{ object_id: c.hero }] }) },
  { label: 'placements missing object', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`, body: { items: [{ object_id: 'missing' }] } },
  { label: 'placements object of another project', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`,
    body: (c) => ({ items: [{ id: c.place1, object_id: 'ignored', position: [7, 7, 7] }, { object_id: c.otherObject }] }) },
  { label: 'placements parent elsewhere', method: 'PUT', path: (c) => `${c.P}/layouts/${c.main}/objects`,
    body: (c) => ({ items: [{ id: c.place1, object_id: 'ignored', parent_layout_object_id: c.dFree }] }) },
  { label: 'placements other project', method: 'PUT', path: (c) => `${c.P}/layouts/${c.otherLayout}/objects`, body: { items: [] } },
  { label: 'placements read', method: 'GET', path: (c) => `${c.P}/layouts/${c.main}`, pick: (j) => ({ mainPlace: j.layout_objects[0]?.id }) },
  { label: 'designer moves', method: 'PUT', path: (c) => `${c.D}/layouts/${c.dLayout}/objects`,
    body: (c) => ({ items: [{ id: c.dFree, object_id: 'x', position: [5, 5, 5], lock_transform: true, ordinal: 3 }] }) },
  { label: 'designer moves then hits locked', method: 'PUT', path: (c) => `${c.D}/layouts/${c.dLayout}/objects`,
    body: (c) => ({ items: [{ id: c.dFree, object_id: 'x', rotation: [1, 1, 1] }, { id: c.dLocked, object_id: 'x' }] }) },
  { label: 'designer moves locked', method: 'PUT', path: (c) => `${c.D}/layouts/${c.dLayout}/objects`,
    body: (c) => ({ items: [{ id: c.dLocked, object_id: 'x', position: [5, 5, 5] }] }) },
  { label: 'designer inserts', method: 'PUT', path: (c) => `${c.D}/layouts/${c.dLayout}/objects`, body: (c) => ({ items: [{ object_id: c.dObject }] }) },
  { label: 'designer creates layout', method: 'POST', path: (c) => `${c.D}/layouts`, body: { name: 'No' } },
  { label: 'camera create', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/cameras`, save: 'cam', body: { name: 'main' } },
  { label: 'camera create full', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/cameras`, save: 'cam2',
    body: { name: 'ortho', kind: 'orthographic', position: [1, 2, 3], target: [0.1, 0.2, 0.3], up: [0, 0, 1], fov: 0.5, ortho_size: 3.3, near: 1e-7, far: 123456.789, is_default: true } },
  { label: 'camera create duplicate', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/cameras`, body: { name: 'main' } },
  { label: 'camera create bad', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/cameras`, body: { name: 'x'.repeat(81), kind: 'fish', position: [1, 2, 3, 4], fov: 0, near: -1 } },
  { label: 'camera create real overflow', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/cameras`, body: { name: 'far', far: 1e39 } },
  { label: 'camera create other project', method: 'POST', path: (c) => `${c.P}/layouts/${c.otherLayout}/cameras`, body: { name: 'x' } },
  { label: 'camera update', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.main}/cameras/${c.cam}`, body: { fov: 45.5, up: [0, 0, 1], is_default: true } },
  { label: 'camera update empty', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.main}/cameras/${c.cam}`, body: {} },
  { label: 'camera update wrong layout', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.scene}/cameras/${c.cam}`, body: { fov: 1 } },
  { label: 'camera update missing', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.main}/cameras/missing`, body: { fov: 1 } },
  { label: 'camera update bad', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.main}/cameras/${c.cam}`, body: { up: [0, 1] } },
  { label: 'camera delete', method: 'DELETE', path: (c) => `${c.P}/layouts/${c.main}/cameras/${c.cam2}` },
  { label: 'camera delete wrong layout', method: 'DELETE', path: (c) => `${c.P}/layouts/${c.scene}/cameras/${c.cam}` },
  { label: 'layout delete', method: 'DELETE', path: (c) => `${c.P}/layouts/${c.scene}` },
  { label: 'layout delete again', method: 'DELETE', path: (c) => `${c.P}/layouts/${c.scene}` },
  { label: 'layout update deleted', method: 'PATCH', path: (c) => `${c.P}/layouts/${c.scene}`, body: { name: 'Revived name' } },
  { label: 'layout create scene after delete', method: 'POST', path: (c) => `${c.P}/layouts`, save: 'scene3', body: { name: 'Scene 3', anatomia_scene_id: 'scn-1' } },
  { label: 'layout delete other project', method: 'DELETE', path: (c) => `${c.P}/layouts/${c.otherLayout}` },
  { label: 'layout read', method: 'GET', path: (c) => `${c.P}/layouts/${c.main}` },
  // specs (routes/specs.ts): 楽観ロックと targets / acceptance
  { label: 'spec create', method: 'POST', path: (c) => `${c.P}/specs`, save: 'spec',
    body: (c) => ({ code: 'S-1', title: 'Jump', description: 'd', priority: 'must', category: 'data', preconditions: ['a'], postconditions: [],
      measurements: [{ id: ' m1 ', subject: ' FPS ', metric: ' fps ', unit: 'fps', method: '', period: '7d', target: '>= 60', observed: { value: 58.5, unit: 'fps', observedAt: null, ref: 'bench' } }], contracts: [{ id: 'c1', subject: '', condition: 'win', judgement: '', reward: { content: 'coin', amount: 10, unit: null }, grantTiming: '', exceptions: '' }], status: 'review', extra: 1,
      targets: [{ kind: 'domain', ref_id: c.root }, { kind: 'object', ref_id: c.hero }],
      acceptance: [{ text: 't1' }, { text: 't2', ordinal: 5, level: 'assertion', expression: 'x > 1', kind: 'negative', enabled: false, id: 'acc-fixed' }] }) },
  { label: 'spec create minimal', method: 'POST', path: (c) => `${c.P}/specs`, save: 'spec2',
    body: (c) => ({ code: 'S-2', title: 'Run', description: null, targets: [{ kind: 'domain', ref_id: c.child }] }) },
  { label: 'spec create duplicate target', method: 'POST', path: (c) => `${c.P}/specs`,
    body: (c) => ({ code: 'S-4', title: 'Twice', targets: [{ kind: 'domain', ref_id: c.child }, { kind: 'domain', ref_id: c.child }] }) },
  { label: 'spec create no domain', method: 'POST', path: (c) => `${c.P}/specs`, body: (c) => ({ code: 'S-3', title: 'x', targets: [{ kind: 'object', ref_id: c.hero }] }) },
  { label: 'spec create foreign domain', method: 'POST', path: (c) => `${c.P}/specs`, body: (c) => ({ code: 'S-3', title: 'x', targets: [{ kind: 'domain', ref_id: c.otherDomain }] }) },
  { label: 'spec create duplicate code', method: 'POST', path: (c) => `${c.P}/specs`, body: (c) => ({ code: 'S-1', title: 'x', targets: [{ kind: 'domain', ref_id: c.root }] }) },
  { label: 'spec create bad', method: 'POST', path: (c) => `${c.P}/specs`,
    raw: (c) => `{"code":"","title":"t","priority":"may","preconditions":[1],"targets":[{"kind":"scene","ref_id":""}],"acceptance":[{"text":"","ordinal":-1}],` +
      `"measurements":[{"id":"m","metric":"x","unit":"u","b":1,"2":1,"subject":"","method":"","period":"","target":"","observed":null,"10":0},` +
      `{"id":" m","metric":"","unit":"u","subject":"","method":"","period":"","target":"","observed":null}]}` },
  { label: 'spec create infinity', method: 'POST', path: (c) => `${c.P}/specs`,
    raw: (c) => `{"code":"S-9","title":"t","targets":[{"kind":"domain","ref_id":"${c.root}"}],"contracts":[{"id":"c","subject":"","condition":"","judgement":"","reward":{"content":"","amount":1e400,"unit":null},"grantTiming":"","exceptions":""}]}` },
  { label: 'spec update', method: 'PATCH', path: (c) => `${c.P}/specs/${c.spec}`,
    body: { prev_version: 1, title: 'Jump 2', measurements: [], status: 'approved', description: null, code: 'ignored' } },
  { label: 'spec update stale', method: 'PATCH', path: (c) => `${c.P}/specs/${c.spec}`, body: { prev_version: 1, title: 'late' } },
  { label: 'spec update again', method: 'PATCH', path: (c) => `${c.P}/specs/${c.spec}`, body: { prev_version: 2, contracts: [{ id: 'c1', subject: '', condition: 'win', judgement: '', reward: { content: 'coin', amount: 10, unit: null }, grantTiming: '', exceptions: '' }] } },
  { label: 'spec update bad', method: 'PATCH', path: (c) => `${c.P}/specs/${c.spec}`, body: { prev_version: 0, title: '' } },
  { label: 'spec update no version', method: 'PATCH', path: (c) => `${c.P}/specs/${c.spec}`, body: { title: 'x' } },
  { label: 'spec update other project', method: 'PATCH', path: (c) => `${c.P}/specs/${c.otherSpec}`, body: { prev_version: 1, title: 'hijack' } },
  { label: 'spec targets', method: 'PUT', path: (c) => `${c.P}/specs/${c.spec}/targets`,
    body: (c) => ({ targets: [{ kind: 'layout', ref_id: c.main }, { kind: 'domain', ref_id: c.child }, { kind: 'transition', ref_id: 'tr' }] }) },
  { label: 'spec targets foreign domain', method: 'PUT', path: (c) => `${c.P}/specs/${c.spec}/targets`, body: (c) => ({ targets: [{ kind: 'domain', ref_id: c.otherDomain }] }) },
  { label: 'spec targets other project', method: 'PUT', path: (c) => `${c.P}/specs/${c.otherSpec}/targets`, body: { targets: [] } },
  { label: 'spec targets bad', method: 'PUT', path: (c) => `${c.P}/specs/${c.spec}/targets`, body: { targets: [{ kind: 'x', ref_id: '' }] } },
  { label: 'spec acceptance', method: 'PUT', path: (c) => `${c.P}/specs/${c.spec}/acceptance`,
    body: { items: [{ text: 'a', level: 'event', expression: 'e', ordinal: 3 }, { text: 'b', id: 'acc-fixed' }, { text: 'c', expression: null }] } },
  { label: 'spec acceptance no expression', method: 'PUT', path: (c) => `${c.P}/specs/${c.spec}/acceptance`, body: { items: [{ text: 'a', level: 'assertion', expression: '' }] } },
  { label: 'spec acceptance taken id', method: 'PUT', path: (c) => `${c.P}/specs/${c.spec2}/acceptance`, body: { items: [{ text: 'x', id: 'acc-foreign' }] } },
  { label: 'spec acceptance other project', method: 'PUT', path: (c) => `${c.P}/specs/${c.otherSpec}/acceptance`, body: { items: [] } },
  { label: 'spec read', method: 'GET', path: (c) => `${c.P}/specs/${c.spec}` },
  { label: 'spec delete', method: 'DELETE', path: (c) => `${c.P}/specs/${c.spec2}` },
  { label: 'spec delete again', method: 'DELETE', path: (c) => `${c.P}/specs/${c.spec2}` },
  { label: 'spec delete other project', method: 'DELETE', path: (c) => `${c.P}/specs/${c.otherSpec}` },
  { label: 'spec update deleted', method: 'PATCH', path: (c) => `${c.P}/specs/${c.spec2}`, body: { prev_version: 1, title: 'x' } },
  { label: 'spec create deleted code', method: 'POST', path: (c) => `${c.P}/specs`, body: (c) => ({ code: 'S-2', title: 'x', targets: [{ kind: 'domain', ref_id: c.root }] }) },
  { label: 'specs list', method: 'GET', path: (c) => `${c.P}/specs` },
  // transitions (routes/transitions.ts): 参照の検証・一意・楽観ロック
  { label: 'transition create', method: 'POST', path: (c) => `${c.P}/transitions`, save: 'tr',
    body: (c) => ({ from_layout_id: c.main, to_layout_id: c.scene3, source_object_id: c.mainPlace, condition: 'c1', label: 'go', extra: 1 }) },
  { label: 'transition create defaults', method: 'POST', path: (c) => `${c.P}/transitions`, save: 'tr2', body: (c) => ({ from_layout_id: c.main, to_layout_id: c.scene3 }) },
  { label: 'transition create same trigger', method: 'POST', path: (c) => `${c.P}/transitions`, body: (c) => ({ from_layout_id: c.main, to_layout_id: c.main, source_object_id: null }) },
  { label: 'transition create same source', method: 'POST', path: (c) => `${c.P}/transitions`,
    body: (c) => ({ from_layout_id: c.main, to_layout_id: c.main, source_object_id: c.mainPlace, condition: 'c1' }) },
  { label: 'transition create event', method: 'POST', path: (c) => `${c.P}/transitions`,
    body: (c) => ({ from_layout_id: c.main, to_layout_id: c.scene3, trigger: 'event:ok.go-1', ordinal: 2, label: null }) },
  { label: 'transition create bad', method: 'POST', path: (c) => `${c.P}/transitions`,
    body: { from_layout_id: '', to_layout_id: 1, trigger: 'swipe', condition: 'x'.repeat(501), ordinal: -1, source_object_id: '' } },
  { label: 'transition create bad triggers', method: 'POST', path: (c) => `${c.P}/transitions`,
    raw: (c) => `{"from_layout_id":"${c.main}","to_layout_id":"${c.main}","trigger":"tap\\n","condition":"q"}` },
  { label: 'transition create empty event', method: 'POST', path: (c) => `${c.P}/transitions`, body: (c) => ({ from_layout_id: c.main, to_layout_id: c.main, trigger: 'event:' }) },
  { label: 'transition create deleted layout', method: 'POST', path: (c) => `${c.P}/transitions`, body: (c) => ({ from_layout_id: c.main, to_layout_id: c.scene }) },
  { label: 'transition create foreign layout', method: 'POST', path: (c) => `${c.P}/transitions`, body: (c) => ({ from_layout_id: c.otherLayout, to_layout_id: c.main }) },
  { label: 'transition create missing source', method: 'POST', path: (c) => `${c.P}/transitions`,
    body: (c) => ({ from_layout_id: c.main, to_layout_id: c.main, source_object_id: 'missing' }) },
  { label: 'transition create source elsewhere', method: 'POST', path: (c) => `${c.P}/transitions`,
    body: (c) => ({ from_layout_id: c.main, to_layout_id: c.main, source_object_id: c.dFree }) },
  { label: 'transition update', method: 'PATCH', path: (c) => `${c.P}/transitions/${c.tr}`, body: { version: 1, label: null, ordinal: 4, trigger: 'submit' } },
  { label: 'transition update stale', method: 'PATCH', path: (c) => `${c.P}/transitions/${c.tr}`, body: { version: 1, label: 'late' } },
  { label: 'transition update no version', method: 'PATCH', path: (c) => `${c.P}/transitions/${c.tr}`, body: { label: 'x' } },
  { label: 'transition update drop source', method: 'PATCH', path: (c) => `${c.P}/transitions/${c.tr}`, body: { version: 2, source_object_id: null } },
  { label: 'transition update collides', method: 'PATCH', path: (c) => `${c.P}/transitions/${c.tr}`, body: { version: 3, trigger: 'tap', condition: '' } },
  { label: 'transition update deleted layout', method: 'PATCH', path: (c) => `${c.P}/transitions/${c.tr}`, body: (c) => ({ version: 3, from_layout_id: c.scene }) },
  { label: 'transition update missing', method: 'PATCH', path: (c) => `${c.P}/transitions/missing`, body: { version: 1 } },
  { label: 'transition update bad', method: 'PATCH', path: (c) => `${c.P}/transitions/${c.tr}`, body: { version: 1.5, trigger: '', condition: null } },
  { label: 'transition delete', method: 'DELETE', path: (c) => `${c.P}/transitions/${c.tr2}` },
  { label: 'transition delete again', method: 'DELETE', path: (c) => `${c.P}/transitions/${c.tr2}` },
  { label: 'transitions list', method: 'GET', path: (c) => `${c.P}/transitions` },
  // widgets (routes/widgets.ts): object + attrs + 配置を一度に。UI domain は最初の 1 回で作る
  { label: 'widget create', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/widgets`, body: { widget: 'button', label: '  OK  ', extra: 1 } },
  { label: 'widget create blank label', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/widgets`, body: { widget: 'list', label: '   ', action: 'navigate' } },
  { label: 'widget create empty layout', method: 'POST', path: (c) => `${c.P}/layouts/${c.scene3}/widgets`, body: { widget: 'modal', label: 'M' } },
  { label: 'widget create bad', method: 'POST', path: (c) => `${c.P}/layouts/${c.main}/widgets`, body: { widget: 'slider', label: '', action: 'jump' } },
  { label: 'widget create deleted layout', method: 'POST', path: (c) => `${c.P}/layouts/${c.scene}/widgets`, body: { widget: 'button', label: 'x' } },
  { label: 'widget create other project', method: 'POST', path: (c) => `${c.P}/layouts/${c.otherLayout}/widgets`, body: { widget: 'button', label: 'x' } },
  // 段3: プロジェクトの制約 (routes/project-constraints.ts)。種類ごと・作った順、版一致で更新・削除
  { label: 'constraints empty', method: 'GET', path: (c) => `${c.P}/constraints` },
  { label: 'constraint create', method: 'POST', path: (c) => `${c.P}/constraints`, save: 'con1', body: { kind: 'other', title: '  予算  ', detail: '  上限 100  ' } },
  { label: 'constraint create default detail', delay: 5, method: 'POST', path: (c) => `${c.P}/constraints`, save: 'con2', body: { kind: 'technical', title: 'Unity 6' } },
  { label: 'constraint create planning', delay: 5, method: 'POST', path: (c) => `${c.P}/constraints`, save: 'con3', body: { kind: 'planning', title: 'A' } },
  { label: 'constraint create trimmed newline', delay: 5, method: 'POST', path: (c) => `${c.P}/constraints`, save: 'con4', body: { kind: 'planning', title: ' \n B \r\n', detail: '1\n2' } },
  { label: 'constraint create extra key', method: 'POST', path: (c) => `${c.P}/constraints`, body: { kind: 'other', title: 'x', extra: 1 } },
  { label: 'constraint create bad', method: 'POST', path: (c) => `${c.P}/constraints`, body: { kind: 'x', title: 'a\nb', detail: 5 } },
  { label: 'constraint create long', method: 'POST', path: (c) => `${c.P}/constraints`, body: { kind: 'other', title: 'x'.repeat(81), detail: 'y'.repeat(4001) } },
  { label: 'constraint create blank title', method: 'POST', path: (c) => `${c.P}/constraints`, body: { kind: 'other', title: '   ' } },
  { label: 'constraint create not json', method: 'POST', path: (c) => `${c.P}/constraints`, raw: 'kind=other' },
  { label: 'constraints list', method: 'GET', path: (c) => `${c.P}/constraints` },
  { label: 'constraint update', method: 'PUT', path: (c) => `${c.P}/constraints/${c.con1}`, body: { kind: 'technical', title: 'T', detail: 'd', expectedRevision: 1 } },
  { label: 'constraint update stale', method: 'PUT', path: (c) => `${c.P}/constraints/${c.con1}`, body: { kind: 'technical', title: 'T2', expectedRevision: 1 } },
  { label: 'constraint update default detail', method: 'PUT', path: (c) => `${c.P}/constraints/${c.con4}`, body: { kind: 'planning', title: 'B2', expectedRevision: 1 } },
  { label: 'constraint update missing', method: 'PUT', path: (c) => `${c.P}/constraints/missing`, body: { kind: 'other', title: 'x', expectedRevision: 1 } },
  { label: 'constraint update other project', method: 'PUT', path: (c) => `${c.P}/constraints/${c.otherConstraint}`, body: { kind: 'other', title: 'hijack', expectedRevision: 1 } },
  { label: 'constraint update bad revision', method: 'PUT', path: (c) => `${c.P}/constraints/${c.con2}`, body: { kind: 'other', title: 'x', expectedRevision: 0 } },
  { label: 'constraint update missing fields', method: 'PUT', path: (c) => `${c.P}/constraints/${c.con2}`, body: { expectedRevision: 1.5 } },
  { label: 'constraint delete no revision', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con1}` },
  { label: 'constraint delete empty revision', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con1}?expectedRevision=` },
  { label: 'constraint delete text revision', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con1}?expectedRevision=abc` },
  { label: 'constraint delete fraction', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con1}?expectedRevision=1.5` },
  { label: 'constraint delete stale', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con1}?expectedRevision=1` },
  { label: 'constraint delete', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con1}?expectedRevision=2` },
  { label: 'constraint delete again', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con1}?expectedRevision=2` },
  { label: 'constraint delete spaced', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con3}?expectedRevision=%201%20` },
  { label: 'constraint delete hex and first wins', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.con4}?expectedRevision=0x2&expectedRevision=9` },
  { label: 'constraint delete other project', method: 'DELETE', path: (c) => `${c.P}/constraints/${c.otherConstraint}?expectedRevision=1` },
  { label: 'constraints list after', method: 'GET', path: (c) => `${c.P}/constraints` },
  { label: 'constraints project not mine', method: 'GET', path: () => '/api/projects/missing/constraints' },
  { label: 'constraints as viewer', method: 'GET', path: (c) => `${c.V}/constraints` },
  { label: 'constraint create as viewer', method: 'POST', path: (c) => `${c.V}/constraints`, body: { kind: 'other', title: 'x' } },
  { label: 'constraints deleted project', method: 'GET', path: (c) => `${c.G}/constraints` },
  { label: 'constraint create deleted project', method: 'POST', path: (c) => `${c.G}/constraints`, body: { kind: 'bad' } },
  // UX/Goal (routes/project-ux-goal.ts)。省いた欄は保存済みの値を残す。キャッチコピーの origin
  { label: 'ux-goal empty', method: 'GET', path: (c) => `${c.P}/ux-goal` },
  { label: 'ux-goal put', method: 'PUT', path: (c) => `${c.P}/ux-goal`, body: { experience: ' e ', design: 'd', goal: 'g', expectedRevision: 0 } },
  { label: 'ux-goal put all', method: 'PUT', path: (c) => `${c.P}/ux-goal`,
    body: { experience: 'e2', design: 'd2', goal: 'g2', story: 's', emotions: 'em', target: 't', catchcopy: '  コピー  ', expectedRevision: 1 } },
  { label: 'ux-goal keep omitted', method: 'PUT', path: (c) => `${c.P}/ux-goal`, body: { experience: 'e3', design: '', goal: '', expectedRevision: 2 } },
  { label: 'ux-goal same catchcopy', method: 'PUT', path: (c) => `${c.P}/ux-goal`, body: { experience: 'e3', design: '', goal: '', catchcopy: 'コピー', expectedRevision: 3 } },
  { label: 'ux-goal stale', method: 'PUT', path: (c) => `${c.P}/ux-goal`, body: { experience: 'x', design: '', goal: '', expectedRevision: 3 } },
  { label: 'ux-goal multiline catchcopy', method: 'PUT', path: (c) => `${c.P}/ux-goal`, body: { experience: 'x', design: '', goal: '', catchcopy: 'a\nb', expectedRevision: 4 } },
  { label: 'ux-goal bad', method: 'PUT', path: (c) => `${c.P}/ux-goal`,
    body: { experience: 1, design: 'x'.repeat(20001), catchcopy: 'c'.repeat(81), story: null, expectedRevision: -1, extra: true } },
  { label: 'ux-goal not json', method: 'PUT', path: (c) => `${c.P}/ux-goal`, raw: '{' },
  { label: 'ux-goal clear catchcopy', method: 'PUT', path: (c) => `${c.P}/ux-goal`, body: { experience: 'e4', design: 'd4', goal: 'g4', catchcopy: '   ', expectedRevision: 4 } },
  { label: 'ux-goal after', method: 'GET', path: (c) => `${c.P}/ux-goal` },
  { label: 'ux-goal project not mine', method: 'PUT', path: () => '/api/projects/missing/ux-goal', body: {} },
  { label: 'ux-goal as viewer', method: 'GET', path: (c) => `${c.V}/ux-goal` },
  { label: 'ux-goal put as viewer', method: 'PUT', path: (c) => `${c.V}/ux-goal`, body: { experience: '', design: '', goal: '', expectedRevision: 0 } },
  { label: 'ux-goal deleted project', method: 'GET', path: (c) => `${c.G}/ux-goal` },
  { label: 'ux-goal put deleted project', method: 'PUT', path: (c) => `${c.G}/ux-goal`, body: { experience: '', design: '', goal: '', expectedRevision: 0 } },
  { label: 'ux-goal put deleted project catchcopy', method: 'PUT', path: (c) => `${c.G}/ux-goal`, body: { experience: '', design: '', goal: '', catchcopy: 'x', expectedRevision: 0 } },
  // 断片 (routes/spec-fragments.ts)。原文はそのまま、同じ出来事は再送で同じ行、実装の状態は版一致で更新
  { label: 'fragments cleanup-todo', method: 'GET', path: (c) => `${c.P}/spec-fragments/cleanup-todo` },
  { label: 'fragments counts', method: 'GET', path: (c) => `${c.P}/spec-fragments/counts` },
  { label: 'fragments list seeded', method: 'GET', path: (c) => `${c.P}/spec-fragments` },
  { label: 'fragment create', method: 'POST', path: (c) => `${c.P}/spec-fragments`, save: 'fr1', body: { content: '  断片 1\n二行目  ', sourceEventId: '00000000-0000-4000-8000-000000000001' } },
  { label: 'fragment replay', method: 'POST', path: (c) => `${c.P}/spec-fragments`, body: { content: '  断片 1\n二行目  ', sourceEventId: '00000000-0000-4000-8000-000000000001' } },
  { label: 'fragment replay other content', method: 'POST', path: (c) => `${c.P}/spec-fragments`, body: { content: 'changed', sourceEventId: '00000000-0000-4000-8000-000000000001' } },
  { label: 'fragment create 2', delay: 5, method: 'POST', path: (c) => `${c.P}/spec-fragments`, save: 'fr2', body: { content: 'two', sourceEventId: '00000000-0000-4000-8000-000000000002' } },
  { label: 'fragment create 3', delay: 5, method: 'POST', path: (c) => `${c.P}/spec-fragments`, save: 'fr3', body: { content: 'three', sourceEventId: '00000000-0000-4000-8000-000000000003' } },
  { label: 'fragment create upper uuid', delay: 5, method: 'POST', path: (c) => `${c.P}/spec-fragments`, save: 'fr4', body: { content: 'four', sourceEventId: 'ABCDEF01-2345-6789-ABCD-EF0123456789' } },
  { label: 'fragment create blank', method: 'POST', path: (c) => `${c.P}/spec-fragments`, body: { content: '   ', sourceEventId: 'not-a-uuid', extra: 1 } },
  { label: 'fragment create empty', method: 'POST', path: (c) => `${c.P}/spec-fragments`, body: { content: '', sourceEventId: '00000000-0000-4000-8000-000000000004' } },
  { label: 'fragment create wrong types', method: 'POST', path: (c) => `${c.P}/spec-fragments`, body: { content: 5, sourceEventId: null } },
  { label: 'fragment create long', method: 'POST', path: (c) => `${c.P}/spec-fragments`, body: { content: 'x'.repeat(20001), sourceEventId: '00000000-0000-4000-8000-000000000004' } },
  { label: 'fragment create too large', method: 'POST', path: (c) => `${c.P}/spec-fragments`, body: { content: 'x'.repeat(140000), sourceEventId: '00000000-0000-4000-8000-000000000004' } },
  { label: 'fragment create not json', method: 'POST', path: (c) => `${c.P}/spec-fragments`, raw: 'content=x' },
  { label: 'fragments list', method: 'GET', path: (c) => `${c.P}/spec-fragments` },
  { label: 'fragments page', method: 'GET', path: (c) => `${c.P}/spec-fragments?limit=2&offset=1` },
  { label: 'fragments page last', method: 'GET', path: (c) => `${c.P}/spec-fragments?limit=2&offset=6` },
  { label: 'fragments page fraction', method: 'GET', path: (c) => `${c.P}/spec-fragments?limit=2.5` },
  { label: 'fragments page bad', method: 'GET', path: (c) => `${c.P}/spec-fragments?limit=abc` },
  { label: 'fragments page negative', method: 'GET', path: (c) => `${c.P}/spec-fragments?offset=-1` },
  { label: 'fragments pending', method: 'GET', path: (c) => `${c.P}/spec-fragments?disposition=pending&limit=3` },
  { label: 'fragments integrated', method: 'GET', path: (c) => `${c.P}/spec-fragments?disposition=integrated` },
  { label: 'fragments rejected', method: 'GET', path: (c) => `${c.P}/spec-fragments?disposition=rejected&disposition=bogus` },
  { label: 'fragments empty disposition', method: 'GET', path: (c) => `${c.P}/spec-fragments?disposition=&limit=1` },
  { label: 'fragments bad disposition', method: 'GET', path: (c) => `${c.P}/spec-fragments?disposition=bogus` },
  { label: 'fragments counts after', method: 'GET', path: (c) => `${c.P}/spec-fragments/counts` },
  { label: 'fragments cleanup-todo after', method: 'GET', path: (c) => `${c.P}/spec-fragments/cleanup-todo` },
  { label: 'implementation blank evidence', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.fr1}/implementation`,
    body: { expectedRevision: 1, implementationState: 'implemented', implementationEvidence: '  ' } },
  { label: 'implementation', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.fr1}/implementation`,
    body: { expectedRevision: 1, implementationState: 'implemented', implementationEvidence: 'PR #1' } },
  { label: 'implementation stale', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.fr1}/implementation`,
    body: { expectedRevision: 1, implementationState: 'unverified', implementationEvidence: '' } },
  { label: 'implementation missing', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/missing/implementation`,
    body: { expectedRevision: 1, implementationState: 'unverified', implementationEvidence: '' } },
  { label: 'implementation other project', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.otherFragment}/implementation`,
    body: { expectedRevision: 1, implementationState: 'unverified', implementationEvidence: '' } },
  { label: 'implementation bad types', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.fr1}/implementation`,
    body: { expectedRevision: 0, implementationState: 'implemented', implementationEvidence: 5, extra: 1 } },
  { label: 'implementation extra and blank', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.fr1}/implementation`,
    body: { expectedRevision: 2.5, implementationState: 'implemented', implementationEvidence: '', extra: 1 } },
  { label: 'implementation unverified', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.fr2}/implementation`,
    body: { expectedRevision: 1, implementationState: 'unverified', implementationEvidence: 'checking' } },
  { label: 'implementation too large', method: 'PATCH', path: (c) => `${c.P}/spec-fragments/${c.fr2}/implementation`,
    body: { expectedRevision: 2, implementationState: 'unverified', implementationEvidence: 'x'.repeat(40000) } },
  { label: 'fragments as viewer', method: 'GET', path: (c) => `${c.V}/spec-fragments` },
  { label: 'fragment create as viewer', method: 'POST', path: (c) => `${c.V}/spec-fragments`, body: { content: 'x', sourceEventId: '00000000-0000-4000-8000-000000000005' } },
  { label: 'fragments cleanup-todo as viewer', method: 'GET', path: (c) => `${c.V}/spec-fragments/cleanup-todo` },
  { label: 'fragments deleted project', method: 'GET', path: (c) => `${c.G}/spec-fragments/counts` },
  { label: 'fragments project not mine', method: 'GET', path: () => '/api/projects/missing/spec-fragments' },
  // スプリント (routes/spec-sprints.ts)。数と段階は読むたびに断片から出す
  { label: 'sprints empty', method: 'GET', path: (c) => `${c.P}/spec-sprints` },
  { label: 'sprints unassigned', method: 'GET', path: (c) => `${c.P}/spec-sprints/unassigned` },
  { label: 'sprint create', method: 'POST', path: (c) => `${c.P}/spec-sprints`, save: 'sp1', body: (c) => ({ title: '  S1 ', goal: ' g ', fragmentIds: [c.fr1, c.fr2, c.fr1, c.fr3] }) },
  { label: 'sprint create taken fragment', method: 'POST', path: (c) => `${c.P}/spec-sprints`, body: (c) => ({ title: 'x', fragmentIds: [c.fr4, c.fr1] }) },
  { label: 'sprint create foreign fragment', method: 'POST', path: (c) => `${c.P}/spec-sprints`, body: (c) => ({ title: 'x', fragmentIds: [c.otherFragment] }) },
  { label: 'sprint create structured', method: 'POST', path: (c) => `${c.P}/spec-sprints`, save: 'sp2', delay: 5, body: (c) => ({ title: 'S2', fragmentIds: [c.fragA] }) },
  { label: 'sprint create empty', method: 'POST', path: (c) => `${c.P}/spec-sprints`, save: 'sp3', delay: 5, body: { title: 'S3', fragmentIds: [] } },
  { label: 'sprint create bad', method: 'POST', path: (c) => `${c.P}/spec-sprints`, body: { title: ' ', goal: 5, fragmentIds: [''], extra: 1 } },
  { label: 'sprint create too many', method: 'POST', path: (c) => `${c.P}/spec-sprints`, body: { title: 'x', fragmentIds: Array.from({ length: 201 }, (_, i) => `f${i}`) } },
  { label: 'sprint create too large', method: 'POST', path: (c) => `${c.P}/spec-sprints`, body: { title: 'x', goal: 'y'.repeat(40000) } },
  { label: 'sprint create not json', method: 'POST', path: (c) => `${c.P}/spec-sprints`, raw: '' },
  { label: 'sprint get', method: 'GET', path: (c) => `${c.P}/spec-sprints/${c.sp1}` },
  { label: 'sprint get structured', method: 'GET', path: (c) => `${c.P}/spec-sprints/${c.sp2}` },
  { label: 'sprint get missing', method: 'GET', path: (c) => `${c.P}/spec-sprints/missing` },
  { label: 'sprint get other project', method: 'GET', path: (c) => `${c.P}/spec-sprints/${c.otherSprint}` },
  { label: 'sprint add', method: 'POST', path: (c) => `${c.P}/spec-sprints/${c.sp3}/fragments`, body: (c) => ({ fragmentIds: [c.fr4, c.fr4] }) },
  { label: 'sprint add again', method: 'POST', path: (c) => `${c.P}/spec-sprints/${c.sp3}/fragments`, body: (c) => ({ fragmentIds: [c.fr4] }) },
  { label: 'sprint add taken', method: 'POST', path: (c) => `${c.P}/spec-sprints/${c.sp3}/fragments`, body: (c) => ({ fragmentIds: [c.fr2] }) },
  { label: 'sprint add none', method: 'POST', path: (c) => `${c.P}/spec-sprints/${c.sp3}/fragments`, body: { fragmentIds: [] } },
  { label: 'sprint add missing sprint', method: 'POST', path: (c) => `${c.P}/spec-sprints/missing/fragments`, body: (c) => ({ fragmentIds: [c.fr4] }) },
  { label: 'sprint add bad body to missing sprint', method: 'POST', path: (c) => `${c.P}/spec-sprints/missing/fragments`, body: { fragmentIds: 'x' } },
  { label: 'sprint remove', method: 'DELETE', path: (c) => `${c.P}/spec-sprints/${c.sp1}/fragments/${c.fr1}` },
  { label: 'sprint remove again', method: 'DELETE', path: (c) => `${c.P}/spec-sprints/${c.sp1}/fragments/${c.fr1}` },
  { label: 'sprint remove structured', method: 'DELETE', path: (c) => `${c.P}/spec-sprints/${c.sp2}/fragments/${c.fragA}` },
  { label: 'sprint remove missing sprint', method: 'DELETE', path: (c) => `${c.P}/spec-sprints/missing/fragments/${c.fr2}` },
  { label: 'sprint create ready', method: 'POST', path: (c) => `${c.P}/spec-sprints`, save: 'sp4', delay: 5, body: (c) => ({ title: 'S4', fragmentIds: [c.fr1] }) },
  { label: 'sprints list', method: 'GET', path: (c) => `${c.P}/spec-sprints` },
  { label: 'sprints unassigned after', method: 'GET', path: (c) => `${c.P}/spec-sprints/unassigned` },
  { label: 'sprints as viewer', method: 'GET', path: (c) => `${c.V}/spec-sprints` },
  { label: 'sprint create as viewer', method: 'POST', path: (c) => `${c.V}/spec-sprints`, body: { title: 'x' } },
  { label: 'sprints deleted project', method: 'GET', path: (c) => `${c.G}/spec-sprints` },
  { label: 'sprints project not mine', method: 'GET', path: () => '/api/projects/missing/spec-sprints/unassigned' },
  // データ設計 (routes/data-design.ts)。形は zod、意味の決まりは shared/data-design-validation.ts。版一致で置き換える
  { label: 'data-design empty', method: 'GET', path: (c) => `${c.P}/data-design` },
  { label: 'data-design save', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: dataDesign(), expectedRevision: 0 } },
  { label: 'data-design save again first', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: dataDesign(), expectedRevision: 0 } },
  { label: 'data-design save stale', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: dataDesign(), expectedRevision: 5 } },
  { label: 'data-design save warnings', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: dataDesign('warnings'), expectedRevision: 1 } },
  { label: 'data-design save errors', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: dataDesign('errors'), expectedRevision: 2 } },
  { label: 'data-design save empty', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: { datasets: [], schemaVersion: 1 }, expectedRevision: 2 } },
  { label: 'data-design bad shape', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: dataDesign('shape'), expectedRevision: 3, extra: 1 } },
  { label: 'data-design bad storage', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: dataDesign('storage'), expectedRevision: 3 } },
  { label: 'data-design bad version', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { definition: { schemaVersion: '1', datasets: {} }, expectedRevision: -1 } },
  { label: 'data-design no definition', method: 'PUT', path: (c) => `${c.P}/data-design`, body: { expectedRevision: 3 } },
  { label: 'data-design not json', method: 'PUT', path: (c) => `${c.P}/data-design`, raw: '[' },
  { label: 'data-design after', method: 'GET', path: (c) => `${c.P}/data-design` },
  { label: 'data-design as viewer', method: 'GET', path: (c) => `${c.V}/data-design` },
  { label: 'data-design save as viewer', method: 'PUT', path: (c) => `${c.V}/data-design`, body: { definition: dataDesign(), expectedRevision: 0 } },
  { label: 'data-design deleted project', method: 'GET', path: (c) => `${c.G}/data-design` },
  { label: 'data-design save deleted project', method: 'PUT', path: (c) => `${c.G}/data-design`, body: { definition: { schemaVersion: 2 }, expectedRevision: 0 } },
  { label: 'data-design project not mine', method: 'PUT', path: () => '/api/projects/missing/data-design', body: {} },
  { label: 'data-design broken storage', method: 'GET', path: (c) => `${c.D}/data-design` },
  // ビジュアル素材 (routes/project-visuals.ts)。画像は data URL、版一致の更新・削除、版が使ったものは印だけ付けて残す
  { label: 'visuals list empty-ish', method: 'GET', path: (c) => `${c.P}/visuals` },
  { label: 'visual create png', delay: 5, method: 'POST', path: (c) => `${c.P}/visuals`, save: 'vis1', body: { kind: 'key_visual', label: ' Key ', dataUrl: img('png') } },
  { label: 'visual create jpeg', delay: 5, method: 'POST', path: (c) => `${c.P}/visuals`, save: 'vis2', body: { kind: 'screenshot', label: 'Shot', note: ' n \n x ', featured: true, dataUrl: img('jpeg') } },
  { label: 'visual create webp', delay: 5, method: 'POST', path: (c) => `${c.P}/visuals`, save: 'vis3', body: { kind: 'concept_art', label: 'Art', dataUrl: img('webp') } },
  { label: 'visual create base64 remainder', delay: 5, method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'concept_art', label: 'Odd', dataUrl: `${img('png')}A` } },
  { label: 'visual create padded', delay: 5, method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'concept_art', label: 'Pad', dataUrl: img('png', 1) } },
  { label: 'visual bad signature', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: `data:image/png;base64,${Buffer.from(JPEG).toString('base64')}` } },
  { label: 'visual empty image', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: 'data:image/png;base64,' } },
  { label: 'visual only padding', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: 'data:image/png;base64,A==' } },
  { label: 'visual gif', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: 'data:image/gif;base64,R0lGODlh' } },
  { label: 'visual not data url', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: 'https://example.com/a.png' } },
  { label: 'visual too many bytes', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: img('png', 0, 4 * 1024 * 1024 + 1) } },
  { label: 'visual data url too long', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: `data:image/png;base64,${'A'.repeat(5_592_500)}` } },
  // 本文全体の上限超え (413) は比べない。Node 版は読まなかった本文を 500 ms だけ読み捨てて接続を閉じるので、遅い環境では応答の前に切れる
  { label: 'visual bad fields', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'logo', label: 'a\nb', note: 'x'.repeat(1001), featured: 'yes', extra: 1 } },
  { label: 'visual blank label', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: '   ', dataUrl: img('png') } },
  { label: 'visual long label', method: 'POST', path: (c) => `${c.P}/visuals`, body: { kind: 'key_visual', label: 'あ'.repeat(61), dataUrl: img('png') } },
  { label: 'visual not json', method: 'POST', path: (c) => `${c.P}/visuals`, raw: '{' },
  { label: 'visual one', method: 'GET', path: (c) => `${c.P}/visuals/${c.vis2}` },
  { label: 'visual one missing', method: 'GET', path: (c) => `${c.P}/visuals/missing` },
  { label: 'visual one other project', method: 'GET', path: (c) => `${c.P}/visuals/${c.otherVisual}` },
  { label: 'visual update', method: 'PUT', path: (c) => `${c.P}/visuals/${c.vis1}`, body: { kind: 'concept_art', label: 'Key 2', note: ' memo ', featured: true, expectedRevision: 1 } },
  { label: 'visual update stale', method: 'PUT', path: (c) => `${c.P}/visuals/${c.vis1}`, body: { kind: 'concept_art', label: 'Key 3', featured: false, expectedRevision: 1 } },
  { label: 'visual update missing', method: 'PUT', path: (c) => `${c.P}/visuals/missing`, body: { kind: 'concept_art', label: 'K', featured: false, expectedRevision: 1 } },
  { label: 'visual update other project', method: 'PUT', path: (c) => `${c.P}/visuals/${c.otherVisual}`, body: { kind: 'concept_art', label: 'K', featured: false, expectedRevision: 1 } },
  { label: 'visual update no featured', method: 'PUT', path: (c) => `${c.P}/visuals/${c.vis1}`, body: { kind: 'concept_art', label: 'K', expectedRevision: 2 } },
  { label: 'visual update bad revision', method: 'PUT', path: (c) => `${c.P}/visuals/${c.vis1}`, body: { kind: 'concept_art', label: 'K', featured: false, expectedRevision: 0 } },
  { label: 'visual update dataUrl', method: 'PUT', path: (c) => `${c.P}/visuals/${c.vis1}`, body: { kind: 'concept_art', label: 'K', featured: false, expectedRevision: 2, dataUrl: img('png') } },
  { label: 'visual delete no revision', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.vis2}` },
  { label: 'visual delete bad revision', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.vis2}?expectedRevision=1.5` },
  { label: 'visual delete zero revision', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.vis2}?expectedRevision=0` },
  { label: 'visual delete stale', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.vis2}?expectedRevision=4` },
  { label: 'visual delete hex revision', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.vis2}?expectedRevision=0x1&expectedRevision=9` },
  { label: 'visual delete missing', method: 'DELETE', path: (c) => `${c.P}/visuals/missing?expectedRevision=1` },
  { label: 'visual delete used by version', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.usedVisual}?expectedRevision=1` },
  { label: 'visual delete used again', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.usedVisual}?expectedRevision=2` },
  { label: 'visual one soft deleted', method: 'GET', path: (c) => `${c.P}/visuals/${c.usedVisual}` },
  { label: 'visual update soft deleted', method: 'PUT', path: (c) => `${c.P}/visuals/${c.usedVisual}`, body: { kind: 'concept_art', label: 'K', featured: false, expectedRevision: 2 } },
  { label: 'visual delete other project', method: 'DELETE', path: (c) => `${c.P}/visuals/${c.otherVisual}?expectedRevision=1` },
  { label: 'visuals list after', method: 'GET', path: (c) => `${c.P}/visuals` },
  { label: 'visual create as designer (last slot)', method: 'POST', path: (c) => `${c.D}/visuals`, body: { kind: 'key_visual', label: 'Last', dataUrl: img('webp') } },
  { label: 'visual create as designer limit', method: 'POST', path: (c) => `${c.D}/visuals`, body: { kind: 'key_visual', label: 'Over', dataUrl: img('webp') } },
  { label: 'visuals designer list', method: 'GET', path: (c) => `${c.D}/visuals` },
  { label: 'visuals as viewer', method: 'GET', path: (c) => `${c.V}/visuals` },
  { label: 'visual create as viewer', method: 'POST', path: (c) => `${c.V}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: img('png') } },
  { label: 'visual update as viewer', method: 'PUT', path: (c) => `${c.V}/visuals/x`, body: {} },
  { label: 'visual delete as viewer', method: 'DELETE', path: (c) => `${c.V}/visuals/x?expectedRevision=1` },
  { label: 'visuals deleted project', method: 'GET', path: (c) => `${c.G}/visuals` },
  { label: 'visual create deleted project', method: 'POST', path: (c) => `${c.G}/visuals`, body: { kind: 'key_visual', label: 'x', dataUrl: img('png') } },
  { label: 'visual delete deleted project', method: 'DELETE', path: (c) => `${c.G}/visuals/x?expectedRevision=1` },
  { label: 'visuals project not mine', method: 'GET', path: () => '/api/projects/missing/visuals' },
  // UX 設計 (routes/ux-design.ts) のうち外のサービスを呼ばないもの。解析の行と提案は下ごしらえの SQL で入れる
  { label: 'ux scenarios empty', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios` },
  { label: 'ux scenario create', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios`, save: 'sc1',
    body: { name: ' Onboarding ', actor: 'Player', experience: ' Learn ', goal: 'Start', successOutcome: 'Played', sourceProjectKey: ' pk ', sourceRefs: [' a '] } },
  { label: 'ux scenario create expression', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios`, save: 'sc2',
    body: { name: 'Look', actor: 'A', category: 'expression', experience: 'E', visualDirection: 'neon', context: 'ctx', goal: 'G', successOutcome: 'S', sourceProjectKey: null } },
  { label: 'ux scenario expression no direction', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios`,
    body: { name: 'Bare', actor: 'A', category: 'expression', experience: 'E', visualDirection: '  ', goal: 'G', successOutcome: 'S' } },
  { label: 'ux scenario duplicate name', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios`, body: { name: 'Look', actor: 'A', experience: 'E', goal: 'G', successOutcome: 'S' } },
  { label: 'ux scenario bad body', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios`, body: { name: '', category: 'other', sourceRefs: Array(51).fill('x'), extra: 1 } },
  { label: 'ux scenario not json', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios`, raw: 'x' },
  { label: 'ux scenarios list', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios` },
  { label: 'ux workspace fresh', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/workspace` },
  { label: 'ux workspace missing', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios/missing/workspace` },
  { label: 'ux workspace other project', method: 'GET', path: (c) => `${c.P}/ux-design/scenarios/${c.sc1}/workspace` },
  { label: 'ux scenario patch', delay: 5, method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}`, body: { goal: ' Finish ', sourceProjectKey: null, sourceRefs: [], status: 'reviewed', expectedRevision: 1 } },
  { label: 'ux scenario patch stale', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}`, body: { goal: 'x', expectedRevision: 1 } },
  { label: 'ux scenario patch to expression', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}`, body: { category: 'expression', expectedRevision: 2 } },
  { label: 'ux scenario patch blank direction', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc2}`, body: { visualDirection: ' ', expectedRevision: 1 } },
  { label: 'ux scenario patch bad', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}`, body: { status: 'done', expectedRevision: 0 } },
  { label: 'ux scenario patch only revision', delay: 5, method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc2}`, body: { expectedRevision: 1 } },
  { label: 'ux scenario patch missing', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/missing`, body: { expectedRevision: 1 } },
  { label: 'ux scenario patch huge revision', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc2}`, body: { expectedRevision: 1e300 } },
  { label: 'ux use case create', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/use-cases`, save: 'uc1',
    body: { title: ' Tap ', userIntent: 'Go', trigger: 'tap', successOutcome: 'ok', preconditions: [' logged in '], ordinal: 2 } },
  { label: 'ux use case create second', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/use-cases`, save: 'uc2',
    body: { title: 'Swipe', userIntent: 'Go', trigger: 'swipe', successOutcome: 'ok', failureOutcomes: ['lost'], interruptionRecovery: 'retry' } },
  { label: 'ux use case bad', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/use-cases`, body: { title: 'x', ordinal: -1, preconditions: [''] } },
  { label: 'ux use case huge ordinal', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/use-cases`, body: { title: 'x', userIntent: 'u', trigger: 't', successOutcome: 's', ordinal: 1e300 } },
  { label: 'ux use case missing scenario', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/missing/use-cases`, body: {} },
  { label: 'ux use case patch', delay: 5, method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/use-cases/${c.uc2}`, body: { ordinal: 0, failureOutcomes: [], expectedRevision: 1 } },
  { label: 'ux use case patch stale', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/use-cases/${c.uc2}`, body: { ordinal: 1, expectedRevision: 1 } },
  { label: 'ux use case patch missing', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/use-cases/missing`, body: { expectedRevision: 1 } },
  { label: 'ux use case patch wrong scenario', method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.sc2}/use-cases/${c.uc1}`, body: { expectedRevision: 1 } },
  { label: 'ux canvas put', method: 'PUT', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/canvas`, body: (c) => uxCanvas(c, 'ok', 1) },
  { label: 'ux canvas put stale', method: 'PUT', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/canvas`, body: (c) => uxCanvas(c, 'ok', 1) },
  { label: 'ux canvas broken references', method: 'PUT', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/canvas`, body: (c) => uxCanvas(c, 'refs', 2) },
  { label: 'ux canvas bad shape', method: 'PUT', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/canvas`, body: (c) => uxCanvas(c, 'shape', 2) },
  { label: 'ux canvas foreign scene', method: 'PUT', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/canvas`, body: (c) => uxCanvas(c, 'foreign', 2) },
  { label: 'ux evidence on canvas', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/evidence`,
    body: { targetKind: 'scenario', targetId: '', kind: 'manual', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'ref', status: 'ok', expectedScenarioRevision: 3 } },
  { label: 'ux evidence on canvas fixed', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/evidence`,
    body: (c) => ({ targetKind: 'scenario', targetId: ` ${c.sc1} `, kind: 'manual', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'ref', status: 'ok', expectedScenarioRevision: 2, expectedCanvasRevision: 2 }) },
  { label: 'ux workspace with scenes', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/workspace` },
  { label: 'ux canvas without scene revision', method: 'PUT', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/canvas`, body: (c) => uxCanvas(c, 'norev', 2) },
  { label: 'ux workspace scenes stale', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios/${c.sc1}/workspace` },
  { label: 'ux decision accept core', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-1/decisions`,
    body: (c) => ({ action: 'accept', expected_proposal_revision: 1, rationale: ' fine ', result_boundaries: [{ name: 'Core', responsibility: 'r', classification: 'core', rules: [' a '], use_case_ids: [c.seedUc] }] }) },
  { label: 'ux decision again', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-1/decisions`,
    body: { action: 'reject', expected_proposal_revision: 1, rationale: 'no' } },
  { label: 'ux decision revise default class', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-2/decisions`,
    body: { action: 'revise', expected_proposal_revision: 1, rationale: 'r', result_boundaries: [{ name: 'Sup', responsibility: 'r' }, { name: 'Gen', responsibility: 'r', classification: 'generic' }] } },
  { label: 'ux decision reject with boundaries', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-4/decisions`,
    body: { action: 'reject', expected_proposal_revision: 1, rationale: 'r', result_boundaries: [{ name: 'X', responsibility: 'r' }] } },
  { label: 'ux decision accept empty', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-4/decisions`,
    body: { action: 'accept', expected_proposal_revision: 1, rationale: 'r' } },
  { label: 'ux decision bad shape', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-4/decisions`,
    body: { action: 'accept', expected_proposal_revision: 0, rationale: '', result_boundaries: [{ name: 'X' }] } },
  { label: 'ux decision duplicate names', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-4/decisions`,
    body: { action: 'split', expected_proposal_revision: 1, rationale: 'r', result_boundaries: [{ name: 'A', responsibility: 'r' }, { name: 'A', responsibility: 's' }] } },
  { label: 'ux decision unknown use case', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-4/decisions`,
    body: { action: 'merge', expected_proposal_revision: 1, rationale: 'r', result_boundaries: [{ name: 'A', responsibility: 'r', use_case_ids: ['nope'] }] } },
  { label: 'ux decision stale revision', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-4/decisions`,
    body: { action: 'reject', expected_proposal_revision: 2, rationale: 'r' } },
  { label: 'ux decision stale analysis', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-3/decisions`,
    body: { action: 'reject', expected_proposal_revision: 1, rationale: 'r' } },
  { label: 'ux decision missing proposal', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/nope/decisions`,
    body: { action: 'reject', expected_proposal_revision: 1, rationale: 'r' } },
  { label: 'ux decision reject', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-4/decisions`,
    body: { action: 'reject', expected_proposal_revision: 1, rationale: 'r' } },
  { label: 'ux evidence use case', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: (c) => ({ targetKind: 'use_case', targetId: c.seedUc, kind: 'test', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'a', status: 'pass', expectedScenarioRevision: 1, expectedUseCaseRevision: 1, payload: { n: 1, '__proto__': 2, deep: { x: [1, 2] } } }) },
  { label: 'ux evidence use case again', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: (c) => ({ targetKind: 'use_case', targetId: c.seedUc, kind: 'test', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'a', status: 'other', expectedScenarioRevision: 1, expectedUseCaseRevision: 1 }) },
  { label: 'ux evidence use case no revision', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: (c) => ({ targetKind: 'use_case', targetId: c.seedUc, kind: 'test', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'b', status: 'pass', expectedScenarioRevision: 1 }) },
  { label: 'ux evidence missing use case', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: { targetKind: 'use_case', targetId: 'nope', kind: 'test', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'b', status: 'pass', expectedScenarioRevision: 1 } },
  { label: 'ux evidence proposal', delay: 5, method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: { targetKind: 'proposal', targetId: 'pr-2', kind: 'implementation', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'c', status: 'done', expectedScenarioRevision: 1, expectedCanvasRevision: 1 } },
  { label: 'ux evidence missing proposal', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: { targetKind: 'proposal', targetId: 'nope', kind: 'implementation', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'c', status: 'done', expectedScenarioRevision: 1 } },
  { label: 'ux evidence canvas stale', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: { targetKind: 'proposal', targetId: 'pr-2', kind: 'implementation', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'd', status: 'done', expectedScenarioRevision: 1, expectedCanvasRevision: 0 } },
  { label: 'ux evidence scenario stale', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: { targetKind: 'proposal', targetId: 'pr-2', kind: 'implementation', sourceProjectKey: 'k', sourceRevision: 'r', sourceRef: 'd', status: 'done', expectedScenarioRevision: 2 } },
  { label: 'ux evidence bad', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/evidence`,
    body: { targetKind: 'canvas', targetId: ' ', kind: 'test', expectedScenarioRevision: 1, payload: [1] } },
  { label: 'ux workspace decided', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/workspace` },
  { label: 'ux use case bump seeded', delay: 5, method: 'PATCH', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/use-cases/${c.seedUc}`, body: { title: 'Changed', expectedRevision: 1 } },
  { label: 'ux workspace after bump', method: 'GET', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/workspace` },
  { label: 'ux decision after bump', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/proposals/pr-2/decisions`,
    body: { action: 'reject', expected_proposal_revision: 1, rationale: 'r' } },
  { label: 'ux scenario create as designer', delay: 5, method: 'POST', path: (c) => `${c.D}/ux-design/scenarios`, save: 'scD',
    body: { name: 'D', actor: 'A', experience: 'E', goal: 'G', successOutcome: 'S' } },
  { label: 'ux scenario review as designer', method: 'PATCH', path: (c) => `${c.D}/ux-design/scenarios/${c.scD}`, body: { status: 'reviewed', expectedRevision: 1 } },
  { label: 'ux scenario edit as designer', method: 'PATCH', path: (c) => `${c.D}/ux-design/scenarios/${c.scD}`, body: { name: 'D2', expectedRevision: 1 } },
  { label: 'ux evidence as designer', method: 'POST', path: (c) => `${c.D}/ux-design/scenarios/${c.scD}/evidence`, body: {} },
  { label: 'ux scenarios as viewer', method: 'GET', path: (c) => `${c.V}/ux-design/scenarios` },
  { label: 'ux scenario create as viewer', method: 'POST', path: (c) => `${c.V}/ux-design/scenarios`, body: {} },
  { label: 'ux canvas as viewer', method: 'PUT', path: (c) => `${c.V}/ux-design/scenarios/x/canvas`, body: {} },
  { label: 'ux scenarios deleted project', method: 'GET', path: (c) => `${c.G}/ux-design/scenarios` },
  { label: 'ux scenarios project not mine', method: 'GET', path: () => '/api/projects/missing/ux-design/scenarios' },
  // 画像解析の候補の反映 (解析の行は下ごしらえの SQL)。候補を作る解析そのものは Node に残す
  { label: 'ux apply bad body', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: -1, candidate_ids: [] } },
  { label: 'ux apply duplicate candidates', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['c1', ' c1 '] } },
  { label: 'ux apply unknown candidate', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['c1', 'nope'] } },
  { label: 'ux apply running', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-run/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['c1'] } },
  { label: 'ux apply missing', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/nope/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['c1'] } },
  { label: 'ux apply canvas conflict', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 5, candidate_ids: ['c1'] } },
  { label: 'ux apply old analysis', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-old/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['c1'] } },
  { label: 'ux apply broken candidate', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['bad'] } },
  { label: 'ux apply duplicate element ids', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['dup'] } },
  { label: 'ux apply dangling follow', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['dangling'] } },
  { label: 'ux apply', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['c2', 'c1'] } },
  { label: 'ux apply again', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc}/canvas/image-analysis/img-1/apply`, body: { expected_canvas_revision: 2, candidate_ids: ['c1'] } },
  { label: 'ux apply already applied', method: 'POST', path: (c) => `${c.U}/ux-design/scenarios/${c.seedSc2}/canvas/image-analysis/img-x/apply`, body: { expected_canvas_revision: 1, candidate_ids: ['c1'] } },
  { label: 'ux apply as viewer', method: 'POST', path: (c) => `${c.V}/ux-design/scenarios/x/canvas/image-analysis/y/apply`, body: {} },
  // ドメインの定義 (routes/domain-definitions.ts) のうち Anatomia を呼ばないもの。分類は下ごしらえの SQL で入れる
  { label: 'definitions list', method: 'GET', path: (c) => `${c.U}/domain-definitions` },
  { label: 'definitions assign', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains`, body: (c) => ({ businessIds: [c.biz1, c.biz1, c.biz2] }) },
  { label: 'definitions assign again', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains`, body: (c) => ({ businessIds: [c.biz2] }) },
  { label: 'definitions assign one', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core2}/business-domains/${c.biz1}` },
  { label: 'definitions assign cycle', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core3}/business-domains/${c.biz2}` },
  { label: 'definitions assign to business', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.biz1}/business-domains`, body: (c) => ({ businessIds: [c.biz2] }) },
  { label: 'definitions assign unclassified', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains`, body: (c) => ({ businessIds: [c.unclassified] }) },
  { label: 'definitions assign foreign', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains/${c.otherDomain}` },
  { label: 'definitions assign empty', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains`, body: { businessIds: [] } },
  { label: 'definitions assign extra key', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains`, body: { businessIds: ['x'], extra: 1 } },
  { label: 'definitions assign not json', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains`, raw: '{' },
  { label: 'definitions assign too large', method: 'POST', path: (c) => `${c.U}/domain-definitions/${c.core1}/business-domains`, body: { businessIds: ['x'.repeat(20000)] } },
  { label: 'definitions requirement link', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.core1}/requirements/${c.uxSpec}`, body: { linked: true } },
  { label: 'definitions requirement link again', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.core1}/requirements/${c.uxSpec}`, body: { linked: true } },
  { label: 'definitions requirement link business', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.biz1}/requirements/${c.uxSpec}`, body: { linked: true } },
  { label: 'definitions requirement unlink seeded', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.core2}/requirements/${c.uxSpec}`, body: { linked: false } },
  { label: 'definitions requirement unclassified', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.unclassified}/requirements/${c.uxSpec}`, body: { linked: true } },
  { label: 'definitions requirement missing spec', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.core1}/requirements/missing`, body: { linked: true } },
  { label: 'definitions requirement foreign spec', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.core1}/requirements/${c.otherSpec}`, body: { linked: true } },
  { label: 'definitions requirement not boolean', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.core1}/requirements/${c.uxSpec}`, body: { linked: 'yes' } },
  { label: 'definitions requirement array', method: 'PUT', path: (c) => `${c.U}/domain-definitions/${c.core1}/requirements/${c.uxSpec}`, body: [true] },
  { label: 'definitions list after', method: 'GET', path: (c) => `${c.U}/domain-definitions` },
  { label: 'definitions as designer', method: 'GET', path: (c) => `${c.D}/domain-definitions` },
  { label: 'definitions assign as designer', method: 'POST', path: (c) => `${c.D}/domain-definitions/x/business-domains/y` },
  { label: 'definitions link as viewer', method: 'PUT', path: (c) => `${c.V}/domain-definitions/x/requirements/y`, body: { linked: true } },
  { label: 'definitions assign deleted project', method: 'POST', path: (c) => `${c.G}/domain-definitions/x/business-domains/y` },
  { label: 'definitions project not mine', method: 'GET', path: () => '/api/projects/missing/domain-definitions' },
  // 機能マニュアル (生成を除く)。行は下の SQL で入れる (根拠の要約は各構成の DB から計算する)
  { label: 'manuals sources', method: 'GET', path: (c) => `${c.U}/manuals/sources` },
  { label: 'manuals sources page', method: 'GET', path: (c) => `${c.U}/manuals/sources?limit=1&offset=1` },
  { label: 'manuals sources fragment', method: 'GET', path: (c) => `${c.P}/manuals/sources?kind=fragment&kind=x&limit=2` },
  { label: 'manuals sources fragment second', method: 'GET', path: (c) => `${c.P}/manuals/sources?kind=x&kind=fragment` },
  { label: 'manuals sources fractional limit', method: 'GET', path: (c) => `${c.U}/manuals/sources?limit=1.5` },
  { label: 'manuals sources bad offset', method: 'GET', path: (c) => `${c.U}/manuals/sources?offset=abc` },
  { label: 'manuals sources as viewer', method: 'GET', path: (c) => `${c.V}/manuals/sources` },
  { label: 'manuals list', method: 'GET', path: (c) => `${c.U}/manuals` },
  { label: 'manuals list page', method: 'GET', path: (c) => `${c.U}/manuals?limit=2&offset=2` },
  { label: 'manuals list fractional', method: 'GET', path: (c) => `${c.U}/manuals?offset=0.5` },
  { label: 'manuals list as viewer', method: 'GET', path: (c) => `${c.V}/manuals` },
  { label: 'manuals list deleted project', method: 'GET', path: (c) => `${c.G}/manuals` },
  ...['man-cur', 'man-pub', 'man-same', 'man-old', 'man-none', 'man-missing', 'man-skill', 'man-frag', 'nope'].map((id) => (
    { label: `manuals get ${id}`, method: 'GET', path: (c) => `${c.U}/manuals/${id}` })),
  { label: 'manuals get fragment', method: 'GET', path: (c) => `${c.P}/manuals/man-frag` },
  { label: 'manuals get as viewer', method: 'GET', path: (c) => `${c.V}/manuals/man-v-pub` },
  { label: 'manuals get draft as viewer', method: 'GET', path: (c) => `${c.V}/manuals/man-v-draft` },
  { label: 'manuals save proposal', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc(' Saved ') } },
  { label: 'manuals save stale revision', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('Again') } },
  { label: 'manuals save saved basis', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: 2, basis: 'saved', document: manualDoc('Saved twice') } },
  { label: 'manuals get after save', method: 'GET', path: (c) => `${c.U}/manuals/man-cur` },
  { label: 'manuals save fragment', method: 'PUT', path: (c) => `${c.P}/manuals/man-frag`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('Fragment doc') } },
  { label: 'manuals save outdated', method: 'PUT', path: (c) => `${c.U}/manuals/man-old`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('x') } },
  { label: 'manuals save no published', method: 'PUT', path: (c) => `${c.U}/manuals/man-none`, body: { expectedRevision: 1, basis: 'saved', document: manualDoc('x') } },
  { label: 'manuals save no source', method: 'PUT', path: (c) => `${c.U}/manuals/man-none`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('x') } },
  { label: 'manuals save missing', method: 'PUT', path: (c) => `${c.U}/manuals/nope`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('x') } },
  { label: 'manuals save other project', method: 'PUT', path: (c) => `${c.U}/manuals/man-frag`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('x') } },
  { label: 'manuals save jargon', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: 3, basis: 'proposal', document: manualDoc('API と DB',
    'スキーマを見る。api は ſchema と KLI ではない。APIs や myDB は言葉の一部。<b>太字</b> と ``` と < a> と </x', 'API') } },
  { label: 'manuals save invalid', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: 0, basis: 'draft', extra: 1, document: {
    ...manualDoc('t'.repeat(101), '  '), sections: [], diagram: { caption: 'c', steps: [{ label: 'a', branches: Array(5).fill({ condition: 'c', result: 'r' }) }], more: 1 } } } },
  { label: 'manuals save wrong types', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: '3', basis: 'saved', document: { title: 1 } } },
  { label: 'manuals save not json', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, raw: '{' },
  { label: 'manuals save too large', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: 3, basis: 'proposal', document: manualDoc('x'.repeat(100001)) } },
  { label: 'manuals save as viewer', method: 'PUT', path: (c) => `${c.V}/manuals/man-v-pub`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('x') } },
  { label: 'manuals save deleted project', method: 'PUT', path: (c) => `${c.G}/manuals/x`, body: { expectedRevision: 1, basis: 'proposal', document: manualDoc('x') } },
  { label: 'manuals spec changes', method: 'PATCH', path: (c) => `${c.U}/specs/${c.manSpec}`, body: { prev_version: 1, title: 'Manual spec changed' } },
  { label: 'manuals get after spec change', method: 'GET', path: (c) => `${c.U}/manuals/man-cur` },
  { label: 'manuals save after spec change', method: 'PUT', path: (c) => `${c.U}/manuals/man-cur`, body: { expectedRevision: 3, basis: 'saved', document: manualDoc('x') } },
  { label: 'manuals list after', method: 'GET', path: (c) => `${c.U}/manuals` },
  // 受け入れの run と要約 (event の受け取り・評価・終了は Node に残すので手順に入れない)
  { label: 'acceptance summary empty', method: 'GET', path: (c) => `${c.U}/acceptance/summary` },
  { label: 'acceptance start', method: 'POST', path: (c) => `${c.U}/acceptance/runs`, body: (c) => ({ layout_id: c.uxLegacy, platform: 'web' }), save: 'run1' },
  { label: 'acceptance start ci', method: 'POST', path: (c) => `${c.U}/acceptance/runs`, delay: 5, body: (c) => ({ layout_id: c.uxScene, platform: 'unity', trigger: 'ci', seed: 's1' }), save: 'run2' },
  { label: 'acceptance start null seed', method: 'POST', path: (c) => `${c.U}/acceptance/runs`, delay: 5, body: (c) => ({ layout_id: c.uxScene, platform: '2d-web', seed: null, extra: 1 }), save: 'run3' },
  { label: 'acceptance start invalid', method: 'POST', path: (c) => `${c.U}/acceptance/runs`, body: { layout_id: '', platform: 'ios', trigger: 'push', seed: 1 } },
  { label: 'acceptance start not json', method: 'POST', path: (c) => `${c.U}/acceptance/runs`, raw: '{' },
  { label: 'acceptance start missing layout', method: 'POST', path: (c) => `${c.U}/acceptance/runs`, body: { layout_id: 'nope', platform: 'web' } },
  { label: 'acceptance start as viewer', method: 'POST', path: (c) => `${c.V}/acceptance/runs`, body: { layout_id: 'x', platform: 'web' } },
  { label: 'acceptance list', method: 'GET', path: (c) => `${c.U}/acceptance/runs` },
  { label: 'acceptance list filtered', method: 'GET', path: (c) => `${c.U}/acceptance/runs?status=running&layout=${c.uxScene}&layout=x` },
  { label: 'acceptance list empty filter', method: 'GET', path: (c) => `${c.U}/acceptance/runs?status=&layout=` },
  { label: 'acceptance list page', method: 'GET', path: (c) => `${c.U}/acceptance/runs?limit=1&offset=1` },
  { label: 'acceptance list zero limit', method: 'GET', path: (c) => `${c.U}/acceptance/runs?limit=0` },
  { label: 'acceptance list fractional', method: 'GET', path: (c) => `${c.U}/acceptance/runs?limit=1.5` },
  { label: 'acceptance list as viewer', method: 'GET', path: (c) => `${c.V}/acceptance/runs` },
  { label: 'acceptance results', method: 'POST', path: (c) => `${c.U}/acceptance/runs/${c.run1}/results`, body: { results: [
    { acceptance_id: 'acc-r1', status: 'pass', observed: { a: 1 }, duration_ms: 5 },
    { acceptance_id: 'acc-r2', status: 'error', observed: 'text', error_message: 'e', log_excerpt: 'l' },
    { acceptance_id: 'acc-r3', status: 'skip', observed: false, error_message: null }] } },
  { label: 'acceptance results overwrite', method: 'POST', path: (c) => `${c.U}/acceptance/runs/${c.run1}/results`, body: { results: [{ acceptance_id: 'acc-r1', status: 'fail', observed: null }] } },
  { label: 'acceptance results none', method: 'POST', path: (c) => `${c.U}/acceptance/runs/missing/results`, body: { results: [] } },
  { label: 'acceptance results duplicate', method: 'POST', path: (c) => `${c.U}/acceptance/runs/${c.run1}/results`, body: { results: [
    { acceptance_id: 'acc-r2', status: 'pass' }, { acceptance_id: 'acc-r2', status: 'fail' }] } },
  { label: 'acceptance results unknown acceptance', method: 'POST', path: (c) => `${c.U}/acceptance/runs/${c.run1}/results`, body: { results: [{ acceptance_id: 'nope', status: 'pass' }] } },
  { label: 'acceptance results missing run', method: 'POST', path: (c) => `${c.U}/acceptance/runs/missing/results`, body: { results: [{ acceptance_id: 'acc-r1', status: 'pass' }] } },
  { label: 'acceptance results invalid', method: 'POST', path: (c) => `${c.U}/acceptance/runs/${c.run1}/results`, body: { results: [
    { acceptance_id: '', status: 'ok', duration_ms: -1, log_excerpt: 'x'.repeat(4097) }, { status: 'pass', duration_ms: 1.5, error_message: 2 }] } },
  { label: 'acceptance results not array', method: 'POST', path: (c) => `${c.U}/acceptance/runs/${c.run1}/results`, body: { results: {} } },
  { label: 'acceptance results as viewer', method: 'POST', path: (c) => `${c.V}/acceptance/runs/x/results`, body: { results: [] } },
  { label: 'acceptance get', method: 'GET', path: (c) => `${c.U}/acceptance/runs/${c.run1}` },
  { label: 'acceptance get via other project', method: 'GET', path: (c) => `${c.P}/acceptance/runs/${c.run1}` },
  { label: 'acceptance get missing', method: 'GET', path: (c) => `${c.U}/acceptance/runs/missing` },
  { label: 'acceptance summary', method: 'GET', path: (c) => `${c.U}/acceptance/summary` },
  { label: 'acceptance results latest', method: 'POST', path: (c) => `${c.U}/acceptance/runs/${c.run3}/results`, body: { results: [{ acceptance_id: 'acc-r1', status: 'pass' }, { acceptance_id: 'acc-r3', status: 'skip' }, { acceptance_id: 'acc-r2', status: 'error' }] } },
  { label: 'acceptance summary after', method: 'GET', path: (c) => `${c.U}/acceptance/summary` },
  { label: 'acceptance summary other project', method: 'GET', path: (c) => `${c.P}/acceptance/summary` },
  { label: 'acceptance summary as viewer', method: 'GET', path: (c) => `${c.V}/acceptance/summary` },
  { label: 'acceptance summary tie', method: 'GET', path: (c) => `${c.D}/acceptance/summary` },
  { label: 'acceptance summary not mine', method: 'GET', path: () => '/api/projects/missing/acceptance/summary' },
  // 仕様の版。外部案の登録も各構成で実行する。
  { label: 'versions list', method: 'GET', path: (c) => `${c.R}/spec-versions` },
  { label: 'versions list offset', method: 'GET', path: (c) => `${c.R}/spec-versions?offset=1&offset=x` },
  { label: 'versions list empty offset', method: 'GET', path: (c) => `${c.R}/spec-versions?offset=` },
  ...['-1', '1.5', 'abc'].map((o) => ({ label: `versions list offset ${o}`, method: 'GET', path: (c) => `${c.R}/spec-versions?offset=${o}` })),
  { label: 'versions none pending', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions` },
  { label: 'versions propose A', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/external`, save: 'propA', body: (c) => ({
    fragmentIds: [c.rf1, c.rf2], plan: { changes: [
      { specId: c.rs1, domainId: c.rd1, title: 'R-1 updated', description: 'updated', fragmentIds: [c.rf1], rationale: 'r', measurements: [measurement('m2')] },
      { specId: null, domainId: c.rd2, title: 'New from fragment', description: 'new', fragmentIds: [c.rf2], rationale: 'r', contracts: [contract('c1')] }], deferred: [] } }) },
  { label: 'versions pending A', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions` },
  { label: 'versions read A', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propA}`, status: 200 },
  ...['plan', 'material'].map((part) => ({ label: `versions read A ${part}`, method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propA}?part=${part}`, status: 200 })),
  { label: 'versions read A bad part', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propA}?part=`, status: 400 },
  { label: 'versions read missing', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions/missing`, status: 404 },
  { label: 'versions read other project', method: 'GET', path: (c) => `${c.P}/spec-versions/reconstructions/${c.propA}`, status: 404 },
  { label: 'versions read as designer', method: 'GET', path: (c) => `${c.D}/spec-versions/reconstructions/x`, status: 403 },
  { label: 'versions confirm as designer', method: 'POST', path: (c) => `${c.D}/spec-versions/reconstructions/x/confirm` },
  { label: 'versions confirm A', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propA}/confirm` },
  { label: 'versions read confirmed A', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propA}?part=plan`, status: 200 },
  { label: 'versions confirm A again', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propA}/confirm` },
  { label: 'versions confirm missing', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/missing/confirm` },
  { label: 'versions confirm other project', method: 'POST', path: (c) => `${c.P}/spec-versions/reconstructions/${c.propA}/confirm` },
  { label: 'versions propose B', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/external`, save: 'propB', body: (c) => ({
    fragmentIds: [c.rf3, c.rf4], plan: { changes: [
      { specId: null, domainId: c.rd1, title: 'B', description: 'b', fragmentIds: [c.rf3], rationale: 'r' },
      { specId: c.rs1, domainId: c.rd1, title: 'R-1 again', description: 'again', fragmentIds: [c.rf4], rationale: 'r' }], deferred: [] } }) },
  { label: 'versions decide invalid', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propB}/decide`, body: { rejectedChanges: [{ index: -1, reason: ' ' }, { index: 0.5 }], extra: 1 } },
  { label: 'versions decide not json', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propB}/decide`, raw: '{' },
  { label: 'versions decide out of range', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propB}/decide`, body: { rejectedChanges: [{ index: 2, reason: 'no' }] } },
  { label: 'versions decide duplicate', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propB}/decide`, body: { rejectedChanges: [{ index: 0, reason: 'a' }, { index: 0, reason: 'b' }] } },
  { label: 'versions decide missing', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/missing/decide`, body: { rejectedChanges: [] } },
  { label: 'versions decide B', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propB}/decide`, body: { rejectedChanges: [{ index: 0, reason: ' 不要 ' }] } },
  { label: 'versions propose S', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/external`, save: 'propS', body: (c) => ({
    fragmentIds: [c.rf5, c.rf6], plan: { changes: [{ specId: null, domainId: c.rd2, title: 'S', description: 's', fragmentIds: [c.rf5], rationale: 'r' }],
      deferred: [{ fragmentId: c.rf6, reason: 'later' }] } }) },
  { label: 'versions propose D', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/external`, save: 'propD', delay: 5, body: (c) => ({
    fragmentIds: [c.rf7], plan: { changes: [], deferred: [{ fragmentId: c.rf7, reason: 'wait' }] } }) },
  { label: 'versions pending sprint', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions?sprintId=${c.rsp}` },
  { label: 'versions pending sprint missing', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions?sprintId=nope` },
  { label: 'versions pending sprint empty', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions?sprintId=` },
  { label: 'versions pending latest', method: 'GET', path: (c) => `${c.R}/spec-versions/reconstructions` },
  { label: 'versions confirm no changes', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propD}/confirm` },
  { label: 'versions confirm S', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propS}/confirm` },
  { label: 'versions confirm stale', method: 'POST', path: (c) => `${c.R}/spec-versions/reconstructions/${c.propD}/confirm` },
  { label: 'versions release invalid', method: 'POST', path: (c) => `${c.R}/spec-versions/releases`, body: { expectedRevision: -1, note: '' } },
  { label: 'versions release wrong revision', method: 'POST', path: (c) => `${c.R}/spec-versions/releases`, body: { expectedRevision: 0, note: 'n' } },
  { label: 'versions list after', method: 'GET', path: (c) => `${c.R}/spec-versions`, pick: (b) => ({ rRev: b.head.revision }) },
  { label: 'versions release', method: 'POST', path: (c) => `${c.R}/spec-versions/releases`, body: (c) => ({ expectedRevision: c.rRev, note: ' 公開 ' }) },
  { label: 'versions release again', method: 'POST', path: (c) => `${c.R}/spec-versions/releases`, body: (c) => ({ expectedRevision: c.rRev, note: 'again' }) },
  { label: 'versions release as designer', method: 'POST', path: (c) => `${c.D}/spec-versions/releases`, body: { expectedRevision: 0, note: 'n' } },
  { label: 'versions list deleted project', method: 'GET', path: (c) => `${c.G}/spec-versions` },
  { label: 'versions list as viewer', method: 'GET', path: (c) => `${c.V}/spec-versions` },
  { label: 'versions pending as viewer', method: 'GET', path: (c) => `${c.V}/spec-versions/reconstructions` },
  { label: 'versions list final', method: 'GET', path: (c) => `${c.R}/spec-versions` },
  { label: 'delete child', method: 'DELETE', path: (c) => `${c.P}/domains/${c.child}` },
  { label: 'delete missing', method: 'DELETE', path: (c) => `${c.P}/domains/missing` },
  { label: 'delete other project', method: 'DELETE', path: (c) => `${c.P}/domains/${c.otherDomain}` },
  { label: 'delete parent with child', method: 'DELETE', path: (c) => `${c.P}/domains/${c.root}` },
  { label: 'list after', method: 'GET', path: (c) => `${c.P}/domains` },
  { label: 'map overview', method: 'GET', path: c => `${c.P}/scene-map`, status: 200 },
  { label: 'map viewer', method: 'GET', path: c => `${c.V}/scene-map`, status: 200, check: r => assert.equal(JSON.parse(r.body).canEdit, false) },
  { label: 'map gone', method: 'GET', path: c => `${c.G}/scene-map`, status: 404 },
  { label: 'map capture', method: 'GET', path: c => `${c.U}/scene-map/scenes/${c.uxScene}/capture`, status: 200, asset: true,
    check: r => assert.deepEqual(r.bytes, Buffer.from('iVBORw0KGgoA/w==', 'base64')) },
  { label: 'map foreign capture', method: 'GET', path: c => `${c.P}/scene-map/scenes/${c.uxScene}/capture`, status: 404 },
  { label: 'map denied', method: 'PUT', path: c => `${c.D}/scene-map/positions`, body: {}, status: 403 },
  { label: 'map limit', method: 'PUT', path: c => `${c.U}/scene-map/positions`, raw: ' '.repeat(65537), status: 413 },
  { label: 'map invalid', method: 'PUT', path: c => `${c.U}/scene-map/positions`, body: { positions: [{ layoutId: '', x: 100001, y: 0, extra: true }] }, status: 400 },
  { label: 'map duplicate', method: 'PUT', path: c => `${c.U}/scene-map/positions`, body: c => ({ positions: [c.uxScene, ' '+c.uxScene].map(layoutId => ({ layoutId, x: 1, y: 0 })) }), status: 400 },
  { label: 'map save', method: 'PUT', path: c => `${c.U}/scene-map/positions`, status: 200,
    body: c => ({ positions: [c.uxLegacy,c.uxScene].map(layoutId => ({ layoutId, x: -1.25, y: 100000 })) }) },
  { label: 'map update', method: 'PUT', path: c => `${c.U}/scene-map/positions`, status: 200,
    body: c => ({ positions: [{layoutId: c.uxScene, x: 2, y: 3}] }) },
  { label: 'map mixed', method: 'PUT', path: c => `${c.U}/scene-map/positions`, status: 400,
    body: c => ({ positions: [c.uxScene,c.otherLayout].map(layoutId => ({ layoutId, x: 99, y: 88 })) }),
    check: r => assert.equal(JSON.parse(r.body).error, 'unknown_scene') },
  { label: 'map read after mixed', method: 'GET', path: c => `${c.U}/scene-map`, status: 200,
    check: (r,c) => assert.deepEqual(JSON.parse(r.body).scenes.find(l => l.id === c.uxScene).position, {x:2,y:3}) },
  ...['model.json', 'flow.mmd', 'spec.md'].flatMap(exportFile => [
    { label: 'export ' + exportFile, method: 'GET', path: c => `${c.P}/export/${exportFile}`, status: 200, exportFile },
    { label: 'export fixed ' + exportFile, method: 'GET', path: c => `${c.V}/export/${exportFile}?group=domain&direction=TB&download=1&download=0`,
      status: 200, exportFile, download: exportFile !== 'model.json', asset: true },
  ]),
  { label: 'export gone', method: 'GET', path: c => `${c.G}/export/spec.md`, status: 200, exportFile: 'spec.md' },
  ...['P','V','U','G'].map(key => ({
    label: 'definition todos ' + key, method: 'GET', path: c => `${c[key]}/ux-design/definition-todos`, status: 200,
    check: r => {
      const { items } = JSON.parse(r.body);
      if (key === 'V') assert.equal(items[0]?.kind, 'missing-core');
      if (key === 'U') assert.ok(items.some(i => i.kind === 'unclassified-domain'));
    },
  })),
  { label: 'editor inherited', method: 'GET', path: c => `${c.P}/layouts/${c.main}/scene-editor`, status: 200 },
  { label: 'editor required', method: 'GET', path: c => `${c.P}/layouts/${c.main}/scene-editor/required-parts`, status: 200 },
  { label: 'editor foreign', method: 'GET', path: c => `${c.U}/layouts/${c.otherLayout}/scene-editor`, status: 404 },
  { label: 'editor designer', method: 'PUT', path: c => `${c.D}/layouts/${c.dLayout}/scene-editor`, body: {}, status: 403 },
  { label: 'editor invalid', method: 'PUT', path: editorPath, body: { canvas: {}, sources: [{}] }, status: 400 },
  { label: 'editor CSS', method: 'PUT', path: editorPath, status: 400, body: c => {
    const data = editorInput(c);
    data.web.styles[0].declarations = { unknown: 'x', color: 'url(x)' };
    return data;
  } },
  { label: 'editor invalid runtime', method: 'PUT', path: editorPath, status: 400, body: c => {
    const data = editorInput(c);
    data.sources[0].runtime = { version: 1, source: 'test', capturedAt: '2025-02-29T12:00:00Z',
      viewport: { width: 10, height: 10 }, nodes: [{ id: 'a', parentId: 'a', label: 'a', kind: 'box',
        bounds: { x: 0, y: 0, width: 1, height: 1 }, ontologyRef: null, sampleText: null }] };
    return data;
  } },
  { label: 'editor invalid DOM', method: 'PUT', path: editorPath, status: 400, body: c => {
    const data = editorInput(c);
    data.web.variants[0].nodes.push({ id: 'item', parentId: 'item', tag: 'br', text: 'bad', attributes: {}, classes: [] });
    return data;
  } },
  { label: 'editor self', method: 'PUT', path: editorPath, status: 400, body: c => {
    const data = editorInput(c);
    data.layers[0].layoutId = c.uxLegacy;
    return data;
  } },
  { label: 'editor save', method: 'PUT', path: editorPath, status: 200, body: c => editorInput(c) },
  { label: 'editor capture', method: 'GET', path: c => `${c.U}/scene-map/scenes/${c.uxLegacy}/capture`, status: 200, asset: true },
  { label: 'editor stale', method: 'PUT', path: editorPath, status: 409, body: c => editorInput(c) },
  { label: 'editor mixed layers', method: 'PUT', path: editorPath, status: 400, body: c => {
    const data = editorInput(c,1);
    data.layers.push({ ...data.layers[0], id: 'foreign', layoutId: c.otherLayout });
    return data;
  }, check: r => assert.equal(JSON.parse(r.body).error, 'unknown_scene_layer_layout') },
  { label: 'editor read after mixed', method: 'GET', path: editorPath, status: 200, check: r => assert.equal(JSON.parse(r.body).document.canvas.revision, 1) },
  { label: 'editor update', method: 'PUT', path: editorPath, status: 200, body: c => editorInput(c,1,{ layers: [] }) },
  ...['P','U','V'].map(key => ({ label: 'review manifest ' + key, method: 'GET',
    path: c => `${c[key]}/review-overlay/manifest`, status: 200, manifest: true })),
  { label: 'review deleted', method: 'GET', path: c => `${c.G}/review-overlay`, status: 404 },
  { label: 'review deleted manifest', method: 'GET', path: c => `${c.G}/review-overlay/manifest`, status: 404 },
  { label: 'review all', method: 'GET', path: c => `${c.U}/review-overlay`, status: 200 },
  { label: 'review foreign', method: 'GET', path: c => `${c.U}/review-overlay?layout_id=${c.otherLayout}`, status: 404 },
  { label: 'review inherited', method: 'GET', path: c => `${c.P}/review-overlay?layout_id=${c.main}`, status: 200 },
  { label: 'review linked', method: 'GET', path: c => `${c.U}/review-overlay?layout_id=${c.uxLegacy}`, status: 200 },
  { label: 'review tela', method: 'GET', path: c => `${c.U}/review-overlay?format=tela`, status: 200 },
  { label: 'review frame', method: 'GET', path: c => `${c.U}/review-overlay?layout_id=${c.uxLegacy}&format=tela&frame_id=f1`, status: 200 },
  { label: 'review missing frame', method: 'GET', path: c => `${c.U}/review-overlay?format=tela&frame_id=nope`, status: 400 },
  { label: 'manual generate viewer', method: 'POST', path: c => c.V+'/manuals/generate', status: 403, body: {} },
  { label: 'manual generate invalid', method: 'POST', path: c => c.U+'/manuals/generate', status: 400, body: {} },
  { label: 'analysis viewer', method: 'POST', path: c => c.V+'/ux-design/scenarios/x/analysis', status: 403, body: {} },
  { label: 'image analysis viewer', method: 'POST', path: c => c.V+'/ux-design/scenarios/x/canvas/image-analysis', status: 403, body: {} },
  { label: 'scene image missing', method: 'POST', path: c => editorPath(c)+'/analyze', status: 400, body: {} },
  { label: 'scene suggest missing', method: 'POST', path: c => c.U+'/layouts/missing/scene-editor/suggest-parts', status: 404, body: {} },
  { label: 'proposal malformed scope', method: 'POST', path: c => c.R+'/spec-versions/reconstructions', status: 400, raw: '{' },
  { label: 'proposal viewer', method: 'POST', path: c => c.V+'/spec-versions/reconstructions/external', status: 403, body: {} },
  // 仕様修正タスク (ライブレビュー、PF-LR-1〜8)。「UX legacy」の場面は上の editor update で revision 2
  { label: 'revision submit', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 201, save: 'rt', raw: c => liveReview(c) },
  { label: 'revision resend', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 200, raw: c => liveReview(c),
    check: r => assert.equal(JSON.parse(r.body).replayed, true) },
  { label: 'revision resend reformatted', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 409, raw: c => `${liveReview(c)}\n` },
  { label: 'revision submit foreign layout', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 201, delay: 5,
    raw: c => liveReview(c, { id: LR_IDS[1], layoutId: c.otherLayout, image: false }) },
  { label: 'revision submit long note', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 201, delay: 5,
    raw: c => liveReview(c, { id: LR_IDS[2], note: '😀'.repeat(400) }) },
  { label: 'revision submit not json', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 400, raw: '{"schema":' },
  { label: 'revision submit bad utf8', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 400, raw: Buffer.from([0x22, 0xff, 0x22]) },
  { label: 'revision submit invalid', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 400,
    raw: c => liveReview(c, { id: 'not-a-uuid', rect: [9000, 0, 2000, 0] }) },
  { label: 'revision submit signature', method: 'POST', path: c => `${c.U}/revision-tasks`, status: 400,
    raw: c => liveReview(c, { id: LR_IDS[3], contentType: 'image/jpeg' }) },
  { label: 'revision submit viewer', method: 'POST', path: c => `${c.V}/revision-tasks`, status: 403, raw: c => liveReview(c) },
  { label: 'revision submit no origin', method: 'POST', path: c => `${c.U}/revision-tasks`, raw: c => liveReview(c, { id: LR_IDS[4] }),
    headers: { 'content-type': 'application/json' } },
  { label: 'revision list', method: 'GET', path: c => `${c.U}/revision-tasks`, status: 200 },
  { label: 'revision list open page', method: 'GET', path: c => `${c.U}/revision-tasks?status=open&limit=1&offset=1`, status: 200 },
  { label: 'revision list layout', method: 'GET', path: c => `${c.U}/revision-tasks?layout_id=${c.uxLegacy}`, status: 200 },
  { label: 'revision list bad status', method: 'GET', path: c => `${c.U}/revision-tasks?status=done`, status: 400 },
  { label: 'revision list bad page', method: 'GET', path: c => `${c.U}/revision-tasks?limit=1.5`, status: 400 },
  { label: 'revision list viewer', method: 'GET', path: c => `${c.V}/revision-tasks`, status: 200 },
  { label: 'revision list deleted project', method: 'GET', path: c => `${c.G}/revision-tasks`, status: 404 },
  { label: 'revision detail', method: 'GET', path: c => `${c.U}/revision-tasks/${c.rt}`, status: 200 },
  { label: 'revision detail other project', method: 'GET', path: c => `${c.P}/revision-tasks/${c.rt}`, status: 404 },
  { label: 'revision image', method: 'GET', path: c => `${c.U}/revision-tasks/${c.rt}/images/s1`, status: 200, asset: true,
    check: r => { assert.equal(r.headers['x-content-type-options'], 'nosniff'); assert.equal(r.headers['content-security-policy'], "default-src 'none'; sandbox"); } },
  { label: 'revision image other project', method: 'GET', path: c => `${c.P}/revision-tasks/${c.rt}/images/s1`, status: 404 },
  { label: 'revision patch', method: 'PATCH', path: c => `${c.U}/revision-tasks/${c.rt}`, status: 200,
    body: { expectedRevision: 1, status: 'in_progress', assignee: '  neco  ', externalRef: '', resolutionNote: ' n ' } },
  { label: 'revision patch stale', method: 'PATCH', path: c => `${c.U}/revision-tasks/${c.rt}`, status: 409, body: { expectedRevision: 1, status: 'resolved' } },
  { label: 'revision patch invalid', method: 'PATCH', path: c => `${c.U}/revision-tasks/${c.rt}`, status: 400, body: { expectedRevision: 2, status: 'done', x: 1 } },
  { label: 'revision patch viewer', method: 'PATCH', path: c => `${c.V}/revision-tasks/${c.rt}`, status: 403, body: { expectedRevision: 2 } },
  { label: 'revision patch missing', method: 'PATCH', path: c => `${c.U}/revision-tasks/missing`, status: 404, body: { expectedRevision: 1 } },
  { label: 'revision apply select', method: 'POST', path: c => `${c.U}/revision-tasks/${c.rt}/annotations/a1/apply-to-scene`, status: 400,
    body: { expectedRevision: 2, expectedSceneRevision: 2 } },
  { label: 'revision apply missing', method: 'POST', path: c => `${c.U}/revision-tasks/${c.rt}/annotations/zz/apply-to-scene`, status: 404,
    body: { expectedRevision: 2, expectedSceneRevision: 2 } },
  { label: 'revision apply stale scene', method: 'POST', path: c => `${c.U}/revision-tasks/${c.rt}/annotations/a2/apply-to-scene`, status: 409,
    body: { expectedRevision: 2, expectedSceneRevision: 1 } },
  { label: 'revision apply stale task', method: 'POST', path: c => `${c.U}/revision-tasks/${c.rt}/annotations/a2/apply-to-scene`, status: 409,
    body: { expectedRevision: 1, expectedSceneRevision: 2 } },
  { label: 'revision apply bad body', method: 'POST', path: c => `${c.U}/revision-tasks/${c.rt}/annotations/a2/apply-to-scene`, status: 400,
    body: { expectedRevision: 2 } },
  { label: 'revision apply', method: 'POST', path: c => `${c.U}/revision-tasks/${c.rt}/annotations/a2/apply-to-scene`, status: 200,
    body: { expectedRevision: 2, expectedSceneRevision: 2 } },
  { label: 'revision apply again', method: 'POST', path: c => `${c.U}/revision-tasks/${c.rt}/annotations/a2/apply-to-scene`, status: 409,
    body: { expectedRevision: 3, expectedSceneRevision: 3 } },
  { label: 'revision scene after apply', method: 'GET', path: editorPath, status: 200 },
  { label: 'revision detail after apply', method: 'GET', path: c => `${c.U}/revision-tasks/${c.rt}`, status: 200 },
  { label: 'revision image delete viewer', method: 'DELETE', path: c => `${c.V}/revision-tasks/${c.rt}/images/s1`, status: 403 },
  { label: 'revision image delete', method: 'DELETE', path: c => `${c.U}/revision-tasks/${c.rt}/images/s1`, status: 200 },
  { label: 'revision image delete again', method: 'DELETE', path: c => `${c.U}/revision-tasks/${c.rt}/images/s1`, status: 200 },
  { label: 'revision image delete missing', method: 'DELETE', path: c => `${c.U}/revision-tasks/${c.rt}/images/s9`, status: 404 },
  { label: 'revision image after delete', method: 'GET', path: c => `${c.U}/revision-tasks/${c.rt}/images/s1`, status: 404 },
];

// pf-live-review/1 の提出 (shared/live-review.ts)。PF-LR-1 は生のバイト列で比べるので、文字列のまま送る
const LR_IDS = ['0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5b', '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5c', '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5d',
  '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5e', '0b6f2a1e-4c3d-4e5f-8a9b-0c1d2e3f4a5f'];
function liveReview(c, { id = LR_IDS[0], layoutId = c.uxLegacy, image = true, contentType = 'image/png', note = 'HP バーを左上へ', rect = [120, 80, 2400, 300] } = {}) {
  return JSON.stringify({
    schema: 'pf-live-review/1', clientSubmissionId: id, createdAt: '2026-12-22T05:00:00.000Z',
    app: { name: '  Parity App ', build: '1.0.0', platform: 'web', engine: 'web' },
    shots: [{ id: 's1', scene: { layoutId, frameId: 'f1', name: 'UX legacy' }, viewport: { width: 200, height: 400, scale: 2 }, frame: 7, paused: true,
      ...(image ? { image: { contentType, dataBase64: Buffer.from(PNG).toString('base64') } } : {}) }],
    annotations: [
      { id: 'a1', shotId: 's1', kind: 'select', note, rect, target: { kind: 'dom', id: 'api', label: 'Button', attrs: { pfId: 'e1' } } },
      { id: 'a2', shotId: 's1', kind: 'layout', note: '左へ', target: { kind: 'dom', id: 'api', attrs: {} },
        rect: [1000, 1000, 1500, 500], toRect: [500, 750, 1500, 500], host: { unit: 'px', from: [20, 40, 30, 20], to: [10, 30, 30, 20] } },
    ],
  });
}

// 仕様の計測・契約 (shared/spec-terms.ts の形)
function measurement(id) {
  return { id, subject: '', metric: 'fps', unit: 'fps', method: '', period: '', target: '60 以上', observed: null };
}
function contract(id) {
  return { id, subject: '', condition: '達成', judgement: '', reward: { content: '称号', amount: null, unit: null }, grantTiming: '', exceptions: '' };
}

// 機能マニュアルの文書 (形の正しいもの。text で言い換えの検査を、heading で 2 つ目の欄を試す)
function manualDoc(title, text = 'できること', heading = '使い方') {
  return { title, purpose: '目的', sections: [{ heading, text }], diagram: { caption: '流れ', steps: [
    { label: '押す', branches: [] }, { label: '見る', branches: [{ condition: '条件', result: '結果' }] }] } };
}

// UX 設計のキャンバス。variant で参照の誤り・形の誤り・別 project の場面を混ぜる
function uxCanvas(c, variant, expected) {
  const frame = (id, extra = {}) => ({ id, name: ` ${id} `, description: '', states: [], x: 0, y: 0, width: 100, height: 200, viewport: { width: 390, height: 844 }, ...extra });
  const element = (id, frameId, extra = {}) => ({ id, frame_id: frameId, kind: 'box', label: id, x: 1, y: 2, width: 3, height: 4, sample_text: null, dynamic: null, follow: null, ...extra });
  if (variant === 'ok' || variant === 'norev') return { expected_revision: expected,
    frames: [
      frame('f1', { device: 'mobile', states: [{ id: 's1', name: ' Idle ', condition: '', content: 'c' }],
        scene_ref: variant === 'ok' ? { layout_id: c.uxLegacy, frame_id: 'legacy-frame', revision: 0 } : { layout_id: c.uxLegacy, frame_id: 'legacy-frame' } }),
      frame('f2', { x: 150.5, y: -20, scene_ref: { layout_id: c.uxScene, frame_id: 'f1', revision: 3 } }),
      frame('f3'),
    ],
    elements: [
      element('e1', 'f1', { kind: 'button', dynamic: { enabled: true, source: 'api', update_condition: null } }),
      element('e2', 'f1', { kind: 'text', sample_text: 's', follow: { target_element_id: 'e1', condition: ' c ' } }),
    ],
    transitions: [{ id: 't1', from: { frame_id: 'f1', element_id: 'e1' }, to_frame_id: 'f2', trigger: 'tap', label: '' },
      { id: 't2', from: { frame_id: 'f2', element_id: null }, to_frame_id: 'f3', trigger: 'auto', label: 'l' }] };
  if (variant === 'refs') return { expected_revision: expected,
    frames: [frame('f1'), frame('f1'), frame('f2')],
    elements: [
      element('e1', 'zz', { label: 'x'.repeat(301) }),
      element('e2', 'f1', { follow: { target_element_id: 'nope', condition: 'c' } }),
      element('e3', 'f1', { follow: { target_element_id: 'e4', condition: 'c' } }),
      element('e4', 'f1', { follow: { target_element_id: 'e3', condition: 'c' } }),
      element('e5', 'f1', { follow: { target_element_id: 'e6', condition: 'c' } }),
      element('e6', 'f2'),
      element('e6', 'f2', { x: 100001 }),
    ],
    transitions: [
      { id: 't1', from: { frame_id: 'f1', element_id: null }, to_frame_id: 'f9', trigger: 't', label: '' },
      { id: 't1', from: { frame_id: 'f1', element_id: 'ghost' }, to_frame_id: 'f2', trigger: 't', label: '' },
      { id: 't3', from: { frame_id: 'f1', element_id: 'e6' }, to_frame_id: 'f2', trigger: 't', label: '' },
    ] };
  if (variant === 'shape') return { expected_revision: -1, frames: [frame('f1', { width: 0, viewport: { width: 1 }, device: 'tv', extra: 1 }), 3],
    elements: [element('e1', 'f1', { kind: 'blob', x: Infinity, dynamic: { enabled: 'yes' } })], transitions: 'none' };
  // 別 project の場面を指す
  return { expected_revision: expected, frames: [frame('f1', { scene_ref: { layout_id: c.otherLayout, frame_id: 'x' } }), frame('f2', { scene_ref: { layout_id: c.uxLegacy, frame_id: 'x' } })],
    elements: [], transitions: [] };
}

// データ設計の本文。variant で警告・意味の誤り・形の誤りを混ぜる
function dataDesign(variant = 'ok') {
  const uuid = (n) => `00000000-0000-4000-8000-${String(n).padStart(12, '0')}`;
  const field = (n, extra = {}) => ({
    storage: { kind: 'service_db', location: 'main' }, id: uuid(n), name: `f${n}`, type: 'text', required: true, primaryKey: false,
    description: '', referenceFieldId: null, personalData: false, protection: 'not_required',
    protectionNote: '', readAccess: '', writeAccess: '', retention: '', ...extra,
  });
  const dataset = (n, fields, extra = {}) => ({ fields, id: uuid(n), name: `d${n}`, label: `データ ${n}`, purpose: '', kind: 'master',
    authority: 'team', cardinality: 'collection', ...extra });
  if (variant === 'ok') return { schemaVersion: 1, datasets: [dataset(1, [field(11, { primaryKey: true }), field(12, { referenceFieldId: uuid(11) })])] };
  if (variant === 'warnings') return { schemaVersion: 1, datasets: [
    dataset(1, [field(11, { storage: { kind: 'unassigned' }, protection: 'undecided' }), field(12, { storage: { kind: 'local', location: '  ' } })], { authority: ' ' }),
    dataset(2, [], { label: '' }),
    dataset(3, [field(31, { protection: 'required', readAccess: 'x', storage: { location: 'bucket', kind: 'object_storage' } }),
      field(32, { personalData: true, protection: 'required', protectionNote: 'p', readAccess: 'r', writeAccess: 'w', retention: '1y',
        type: 'uuid', storage: { kind: 'cernere_profile', field: 'users.id' } })], { kind: 'user', cardinality: 'per_user' }),
  ] };
  if (variant === 'errors') return { schemaVersion: 1, datasets: [
    dataset(1, [field(11, { name: '1bad', primaryKey: true, required: false }), field(12, { name: '1bad', id: uuid(11) }),
      field(13, { personalData: true, storage: { kind: 'service_db', location: 'x' } }),
      field(14, { storage: { kind: 'cernere_profile', field: 'users.email' }, type: 'json' }),
      field(15, { referenceFieldId: uuid(99) }), field(16, { referenceFieldId: uuid(16) }), field(17, { referenceFieldId: uuid(41), type: 'integer' })]),
    dataset(1, [], { name: 'd1', label: '' }),
    dataset(4, [field(41, { type: 'decimal', primaryKey: true, storage: { kind: 'cernere_project', projectKey: 'x', module: ' ', column: 'User_Id' } }),
      field(42, { name: '', storage: { kind: 'cernere_project', projectKey: 'pk-1', module: 'm', column: 'col' } }),
      field(43, { storage: { kind: 'cernere_project', projectKey: 'pk-1', module: 'n', column: 'col' } })], { name: 'with space', label: '', kind: 'user' }),
  ] };
  if (variant === 'shape') return { schemaVersion: 1, datasets: [dataset(1, [field(11, { id: 'nope', type: 'float', required: 'yes', extra: 1,
    referenceFieldId: 'x', protection: 'maybe' }), 7], { kind: 'other', name: 'x'.repeat(64), cardinality: null })] };
  // storage の判別
  return { schemaVersion: 1, datasets: [dataset(1, [
    field(11, { storage: { kind: 'cloud' } }), field(12, { storage: 'local' }), field(13, { storage: {} }),
    field(14, { storage: { kind: 'cernere_profile', field: 'users.password' } }), field(15, { storage: { kind: 'unassigned', location: 'x' } }),
    field(16, { storage: { kind: 'cernere_project', projectKey: 'k'.repeat(64) } }), field(17, { storage: { kind: 1 } }),
  ])] };
}

// ULID と時刻を出てきた順の記号にする
function normalizer() {
  const ids = new Map();
  return (text) => text
    .replace(/(?:\b|(?<=s_))[0-9A-HJKMNP-TV-Z]{26}\b/g, (id) => {
      if (!ids.has(id)) ids.set(id, `<id${ids.size + 1}>`);
      return ids.get(id);
    })
    .replace(/\d{4}-\d\d-\d\d[T ]\d\d:\d\d:\d\d(\.\d+)?(Z|[+-]\d\d(:\d\d)?)/g, '<ts>')
    // 版の記録の id は DB のトリガーが md5(random()) で作る
    .replace(/"id":"[0-9a-f]{32}"/g, '"id":"<md5>"');
}

async function runMode(mode, pg, work) {
  const url = await pg.createDatabase(`pf_w_${mode}`);
  migrate(url);
  const nodePort = await freePort();
  const nativePort = await freePort();
  const common = {
    PRAEFORMA_CLAUDE_BIN: join(work, 'disabled'), PRAEFORMA_ANATOMIA_URL: '',
    PRAEFORMA_ACTIO_URL: '', PRAEFORMA_ACTIO_CLIENT_ID: '', PRAEFORMA_ACTIO_CLIENT_SECRET: '',
    PRAEFORMA_LOCAL_MODE: '1',
    PRAEFORMA_LOCAL_STORAGE: 'postgres',
    PRAEFORMA_DATABASE_URL: url,
    PRAEFORMA_PUBLIC_URL: PUBLIC_URL,
    PRAEFORMA_GIT_REPOS_ROOT: join(work, 'no-repos'),
    EXCUBITOR_SERVICE_VERSION: '',
    PRAEFORMA_SERVICE_VERSION: '',
    npm_package_version: '',
  };
  const children = [];
  try {
    const nodeEnv = { ...common, PRAEFORMA_PORT: String(nodePort) };
    if (mode === 'fwd') nodeEnv.PRAEFORMA_NATIVE_URL = `http://127.0.0.1:${nativePort}`;
    if (mode !== 'node') {
      const native = start(`native(${mode})`, resolve(values.native), [], { ...common, PRAEFORMA_PORT: String(nativePort), PRAEFORMA_REPO_ROOT: repoRoot });
      children.push(native);
      await waitHealthy(nativePort, native, `native(${mode})`);
    }
    const node = start(`node(${mode})`, process.execPath, ['--import', 'tsx', 'server/src/local.ts'], nodeEnv);
    children.push(node);
    await waitHealthy(nodePort, node, `node(${mode})`);
    const target = mode === 'native' ? nativePort : nodePort;
    // 版のハッシュには構成ごとに異なる ID と時刻が入る。同じ DB に対する Node の実応答と比較してから伏せる。
    let oraclePort = nodePort;
    if (mode === 'fwd') {
      oraclePort = await freePort();
      const oracle = start('oracle', process.execPath, ['--import', 'tsx', 'server/src/local.ts'],
        { ...common, PRAEFORMA_NATIVE_URL: '', PRAEFORMA_PORT: String(oraclePort) });
      children.push(oracle);
      await waitHealthy(oraclePort, oracle, 'oracle');
    }
    const normalize = normalizer();

    // 下ごしらえ (どの構成でも Node 版の API で作る。プロジェクトの作成はまだ移していない)
    const seed = async (method, path, body) => {
      const res = await send(nodePort, method, path, JSON_HEADERS, JSON.stringify(body));
      if (res.status >= 300) throw new Error(`seed ${method} ${path} -> ${res.status} ${res.body}`);
      normalize(res.body); // id の記号を構成どうしで揃える
      return JSON.parse(res.body);
    };
    const project = (await seed('POST', '/api/projects', { name: 'Writes', org_id: 'org-w' })).project;
    const other = (await seed('POST', '/api/projects', { name: 'Elsewhere', org_id: 'org-w' })).project;
    const ctx = { P: `/api/projects/${project.id}` };
    ctx.otherDomain = (await seed('POST', `/api/projects/${other.id}/domains`, { name: 'Foreign' })).domain.id;
    ctx.otherObject = (await seed('POST', `/api/projects/${other.id}/objects`, { domain_id: ctx.otherDomain, label: 'Foreign thing' })).object.id;
    ctx.otherLayout = (await seed('POST', `/api/projects/${other.id}/layouts`, { name: 'Foreign layout' })).layout.id;
    ctx.otherSpec = (await seed('POST', `/api/projects/${other.id}/specs`, {
      code: 'F-1', title: 'Foreign spec', targets: [{ kind: 'domain', ref_id: ctx.otherDomain }], acceptance: [{ text: 'f', id: 'acc-foreign' }],
    })).spec.id;
    ctx.otherConstraint = (await seed('POST', `/api/projects/${other.id}/constraints`, { kind: 'other', title: 'Foreign' })).constraint.id;
    // 断片: 別 project のもの、体系化で統合 (A)・棄却 (B) したもの、未処理 (C)。処理結果の行は下の SQL で入れる
    ctx.otherFragment = (await seed('POST', `/api/projects/${other.id}/spec-fragments`, { content: 'foreign', sourceEventId: '00000000-0000-4000-8000-0000000000f0' })).fragment.id;
    ctx.otherSprint = (await seed('POST', `/api/projects/${other.id}/spec-sprints`, { title: 'Foreign sprint', fragmentIds: [ctx.otherFragment] })).sprint.id;
    for (const [key, n] of [['fragA', 'a'], ['fragB', 'b'], ['fragC', 'c']]) {
      await new Promise((r) => setTimeout(r, 5));
      ctx[key] = (await seed('POST', `${ctx.P}/spec-fragments`, { content: `seed ${n}`, sourceEventId: `00000000-0000-4000-8000-00000000000${n}` })).fragment.id;
    }
    ctx.otherVisual = (await seed('POST', `/api/projects/${other.id}/visuals`, { kind: 'key_visual', label: 'Foreign', dataUrl: img('png') })).visual.id;
    ctx.usedVisual = (await seed('POST', `${ctx.P}/visuals`, { kind: 'key_visual', label: 'Used', dataUrl: img('jpeg') })).visual.id;
    // UX 設計の project: 場面 (scene_documents の無いものと有るもの)、提案を下ごしらえするシナリオとユースケース
    const uxProject = (await seed('POST', '/api/projects', { name: 'UX Lab', org_id: 'org-w' })).project;
    ctx.U = `/api/projects/${uxProject.id}`;
    ctx.uxLegacy = (await seed('POST', `${ctx.U}/layouts`, { name: 'UX legacy' })).layout.id;
    ctx.uxScene = (await seed('POST', `${ctx.U}/layouts`, { name: 'UX scene' })).layout.id;
    ctx.seedSc = (await seed('POST', `${ctx.U}/ux-design/scenarios`, { name: 'Seeded', actor: 'a', experience: 'e', goal: 'g', successOutcome: 's' })).scenario.id;
    ctx.seedUc = (await seed('POST', `${ctx.U}/ux-design/scenarios/${ctx.seedSc}/use-cases`, { title: 'Seed', userIntent: 'u', trigger: 't', successOutcome: 's' })).use_case.id;
    ctx.seedSc2 = (await seed('POST', `${ctx.U}/ux-design/scenarios`, { name: 'Seeded 2', actor: 'a', experience: 'e', goal: 'g', successOutcome: 's' })).scenario.id;
    // ドメインの定義: コア 3 つ (core3 は biz2 を親に持つ)、ビジネス 2 つ、未分類 1 つ。要件は core2 に関連付けておく
    for (const key of ['core1', 'core2', 'core3', 'biz1', 'biz2', 'unclassified']) {
      ctx[key] = (await seed('POST', `${ctx.U}/domains`, { name: `Def ${key}` })).domain.id;
    }
    ctx.uxSpec = (await seed('POST', `${ctx.U}/specs`, { code: 'U-1', title: 'UX spec', targets: [{ kind: 'domain', ref_id: ctx.core2 }] })).spec.id;
    // 機能マニュアルの根拠にする要件 (受け入れ条件の 1 つは無効)
    ctx.manSpec = (await seed('POST', `${ctx.U}/specs`, { code: 'U-2', title: 'Manual spec', description: 'd', targets: [{ kind: 'domain', ref_id: ctx.core1 }], preconditions: ['pre'], acceptance: [
      { text: 'neg', kind: 'negative' }, { text: 'off', enabled: false }] })).spec.id; // 有効なものは 1 つ (id は乱数なので並びに頼らない)
    // 仕様の版の project: ドメイン 2 つ、要件 1 つ、未処理の断片 7 つ (5・6 はスプリントに入れる)
    const rProject = (await seed('POST', '/api/projects', { name: 'Versions', org_id: 'org-w' })).project;
    ctx.R = `/api/projects/${rProject.id}`;
    ctx.rd1 = (await seed('POST', `${ctx.R}/domains`, { name: 'R one' })).domain.id;
    ctx.rd2 = (await seed('POST', `${ctx.R}/domains`, { name: 'R two' })).domain.id;
    ctx.rs1 = (await seed('POST', `${ctx.R}/specs`, { code: 'R-1', title: 'R spec', targets: [{ kind: 'domain', ref_id: ctx.rd1 }], measurements: [measurement('m1')] })).spec.id;
    for (let n = 1; n <= 7; n++) {
      await new Promise((r) => setTimeout(r, 5));
      ctx[`rf${n}`] = (await seed('POST', `${ctx.R}/spec-fragments`, { content: `r fragment ${n}`, sourceEventId: `00000000-0000-4000-8000-00000000010${n}` })).fragment.id;
    }
    ctx.rsp = (await seed('POST', `${ctx.R}/spec-sprints`, { title: 'R sprint', fragmentIds: [ctx.rf5, ctx.rf6] })).sprint.id;
    // 編集できない役割 (viewer) の project と、削除済みの project (メンバーのまま)
    const vProject = (await seed('POST', '/api/projects', { name: 'Viewer', org_id: 'org-w' })).project;
    ctx.V = `/api/projects/${vProject.id}`;
    const gProject = (await seed('POST', '/api/projects', { name: 'Gone', org_id: 'org-w' })).project;
    ctx.G = `/api/projects/${gProject.id}`;
    // designer の経路: 別の project を作り、配置を置いてから自分の役割を designer に下げる
    const dProject = (await seed('POST', '/api/projects', { name: 'Designer', org_id: 'org-w' })).project;
    ctx.D = `/api/projects/${dProject.id}`;
    const dDomain = (await seed('POST', `${ctx.D}/domains`, { name: 'D' })).domain.id;
    const dObjects = [];
    for (const label of ['Free', 'Locked', 'Extra']) dObjects.push((await seed('POST', `${ctx.D}/objects`, { domain_id: dDomain, label })).object.id);
    ctx.dObject = dObjects[2];
    ctx.dLayout = (await seed('POST', `${ctx.D}/layouts`, { name: 'D layout' })).layout.id;
    const placed = (await seed('PUT', `${ctx.D}/layouts/${ctx.dLayout}/objects`, { items: [
      { object_id: dObjects[0], ordinal: 0 }, { object_id: dObjects[1], ordinal: 1, lock_transform: true },
    ] })).layout_objects;
    ctx.dFree = placed[0].id;
    ctx.dLocked = placed[1].id;
    {
      const { Client } = serverRequire('pg');
      const db = new Client({ connectionString: url });
      await db.connect();
      await db.query(`INSERT INTO layouts (id,project_id,name) VALUES ('ex-😀',$1,'亜|"'),('ex-b',$1,'一')`, [vProject.id]);
      await db.query(`INSERT INTO transitions (id,project_id,from_layout_id,to_layout_id,condition) VALUES ('ex-t',$1,'ex-b','ex-😀','a|b')`, [vProject.id]);
      await db.query(`INSERT INTO cc_links (id,project_id,target_kind,target_id,cc_kind,cc_id) VALUES ('ex-c',$1,'layout','ex-b','taskflow_task','B-2')`, [vProject.id]);
      await db.query(`UPDATE project_members SET role = 'designer' WHERE project_id = $1`, [dProject.id]);
      await db.query(`UPDATE project_members SET role = 'viewer' WHERE project_id = $1`, [vProject.id]);
      await db.query(`UPDATE projects SET deleted_at = now() WHERE id = $1`, [gProject.id]);
      // 保存済みのデータ設計が形を外れている (Node 版は 500 data_design_invalid_storage)
      await db.query(`INSERT INTO data_designs (project_id, definition, revision, updated_by) VALUES ($1, '{"schemaVersion":2}', 1, 'someone')`, [dProject.id]);
      // ビジュアル: Designer は上限の 1 つ手前 (削除の印の行は数えない)。usedVisual は企画概要書の版が使っている
      await db.query(`INSERT INTO project_visuals (id, project_id, kind, label, mime_type, byte_size, digest, data_url, created_by, created_at, updated_at, deleted_at)
        SELECT 'dv-' || lpad(n::text, 2, '0'), $1, 'screenshot', 'seed ' || n, 'image/png', 1, 'd', 'data:image/png;base64,iQ==', 'someone',
          '2026-01-01T00:00:00Z'::timestamptz + n * interval '1 minute', '2026-01-01T00:00:00Z', CASE WHEN n = 30 THEN '2026-01-02T00:00:00Z'::timestamptz END
        FROM generate_series(1, 30) n`, [dProject.id]);
      await db.query(`INSERT INTO concept_sheets (id, project_id, payload, auto_update) VALUES ('cs-1', $1, '{}', false)`, [project.id]);
      await db.query(`INSERT INTO concept_sheet_versions (sheet_id, rv, project_id, payload, visual_refs, kind, created_by)
        VALUES ('cs-1', 1, $1, '{}', $2::jsonb, 'manual', 'someone')`, [project.id, JSON.stringify([{ visualId: ctx.usedVisual, digest: 'x' }])]);
      // UX: 場面の文書、解析 (今の版のものと古い版のもの) と提案
      await db.query(`INSERT INTO scene_documents (layout_id, project_id, payload, revision, updated_at) VALUES ($1, $2, '{"canvas":{"frames":[{"id":"f0"},{"id":"f1"}]},"sources":[{"frameId":"f1","image":"data:image/jpeg;base64,/9j/"},{"frameId":"f0","image":"data:image/png;base64,iVBORw0KGgoA/w=="}]}', 3, now())`, [ctx.uxScene, uxProject.id]);
      await db.query(`INSERT INTO ux_analysis_runs (id, scenario_id, scenario_revision, use_case_ids, use_case_revisions, status, requested_by, created_at)
        VALUES ('an-1', $1, 1, $2::jsonb, $3::jsonb, 'completed', 'someone', '2026-01-02T00:00:00Z'), ('an-old', $1, 0, '[]', '{}', 'completed', 'someone', '2026-01-01T00:00:00Z')`,
        [ctx.seedSc, JSON.stringify([ctx.seedUc]), JSON.stringify({ [ctx.seedUc]: 1 })]);
      await db.query(`INSERT INTO ux_boundary_proposals (id, analysis_id, scenario_id, use_case_ids, name, purpose, classification, confidence, rationale, created_at)
        SELECT v.id, v.an, $1, $2::jsonb, v.name, 'p', v.cls, 80, 'why', v.at::timestamptz
        FROM (VALUES ('pr-1', 'an-1', 'Core one', 'core', '2026-01-02T00:00:01Z'), ('pr-2', 'an-1', 'Support', 'supporting', '2026-01-02T00:00:02Z'),
          ('pr-3', 'an-old', 'Old', 'core', '2026-01-01T00:00:01Z'), ('pr-4', 'an-1', 'Maybe', 'generic', '2026-01-02T00:00:03Z')) AS v(id, an, name, cls, at)`,
        [ctx.seedSc, JSON.stringify([ctx.seedUc])]);
      // UX: 画像解析の結果 (候補)。走っているもの・古い版のもの・反映済みのもの
      {
        const frame = (name) => ({ id: 'orig', name, description: '', states: [], x: 0, y: 0, width: 10, height: 10, viewport: { width: 1, height: 1 } });
        const el = (id, extra = {}) => ({ id, frame_id: 'orig', kind: 'box', label: id, x: 1, y: 1, width: 1, height: 1, sample_text: null, dynamic: null, follow: null, ...extra });
        const candidates = [
          { id: 'c1', frame: frame('From image'), elements: [el('a'), el('b', { follow: { target_element_id: 'a', condition: 'c' } }), el('c', { dynamic: { enabled: false, source: null, update_condition: null } })] },
          { id: 'dup', frame: frame('Dup'), elements: [el('a'), el('a', { label: 'again' })] },
          { id: 'c2', frame: { ...frame('Second'), device: 'desktop' }, elements: [] },
          { id: 'bad', frame: frame(''), elements: [] },
          { id: 'dangling', frame: frame('D'), elements: [el('x', { follow: { target_element_id: 'zzz', condition: 'c' } })] },
        ];
        await db.query(`INSERT INTO ux_image_analyses (id, scenario_id, base_canvas_revision, image_fingerprint, status, candidates, requested_by) VALUES
          ('img-1', $1, 1, 'fp', 'completed', $2::jsonb, 'someone'), ('img-run', $1, 1, 'pending', 'running', '[]', 'someone'),
          ('img-old', $1, 0, 'fp', 'completed', $2::jsonb, 'someone'), ('img-x', $3, 1, 'fp', 'completed', $2::jsonb, 'someone')`,
          [ctx.seedSc, JSON.stringify(candidates), ctx.seedSc2]);
        await db.query(`UPDATE ux_canvases SET applied_image_analysis_ids = '["img-x"]' WHERE scenario_id = $1`, [ctx.seedSc2]);
      }
      await db.query(`UPDATE domains SET definition_kind = 'core' WHERE id IN ($1, $2, $3)`, [ctx.core1, ctx.core2, ctx.core3]);
      await db.query(`UPDATE domains SET definition_kind = 'business' WHERE id IN ($1, $2)`, [ctx.biz1, ctx.biz2]);
      await db.query(`UPDATE domains SET parent_id = $1 WHERE id = $2`, [ctx.biz2, ctx.core3]);
      await db.query(`INSERT INTO spec_reconstructions (id, project_id, payload, confirmed_version) VALUES ('rec-1', $1, '{}', '1.1.0')`, [project.id]);
      await db.query(`INSERT INTO spec_reconstruction_fragments (fragment_id, reconstruction_id, disposition, reason) VALUES ($1, 'rec-1', 'integrated', NULL), ($2, 'rec-1', 'rejected', '重複')`, [ctx.fragA, ctx.fragB]);
      // 受け入れの結果が指す受け入れ条件 (作成の API は id を付け直すので、決まった id は SQL で入れる)
      await db.query(`INSERT INTO spec_acceptance (id, spec_id, text) VALUES ('acc-r1', $1, 'r1'), ('acc-r2', $1, 'r2'), ('acc-r3', $1, 'r3')`, [ctx.uxSpec]);
      // 開始時刻が同じ run (要約は id の大きい方を最新にする)。µs だけ違うものは ms では同じ
      await db.query(`INSERT INTO acceptance_runs (id, project_id, layout_id, platform, status, started_at) VALUES
        ('tie-b', $1, $2, 'web', 'passed', '2026-01-01T00:00:00.000100Z'), ('tie-a', $1, $2, 'web', 'failed', '2026-01-01T00:00:00.000200Z'),
        ('tie-old', $1, $2, 'web', 'failed', '2025-12-31T00:00:00Z')`, [dProject.id, ctx.dLayout]);
      await db.query(`INSERT INTO acceptance_results (run_id, acceptance_id, status) VALUES ('tie-b', 'acc-r1', 'pass'), ('tie-b', 'acc-r2', 'skip'), ('tie-a', 'acc-r1', 'fail')`);
      // 機能マニュアル: 根拠の要約は Node 版 (lib/manual-sources.ts) と同じ材料から計算する
      {
        const sha = (text) => createHash('sha256').update(text).digest('hex');
        const skillDigest = sha(readFileSync(join(repoRoot, 'skills', 'feature-manual', 'SKILL.md'), 'utf8'));
        const spec = (await db.query(`SELECT title, description, version, status, preconditions, postconditions FROM specs WHERE id = $1`, [ctx.manSpec])).rows[0];
        const acceptance = (await db.query(`SELECT text, kind, enabled FROM spec_acceptance WHERE spec_id = $1 ORDER BY id`, [ctx.manSpec])).rows;
        const specDigest = sha(JSON.stringify({ ...spec, acceptance: acceptance.filter((a) => a.enabled).map((a) => ({ text: a.text, kind: a.kind })) }));
        const f = (await db.query(`SELECT content, revision, implementation_state, implementation_evidence FROM spec_fragments WHERE id = $1`, [ctx.fragC])).rows[0];
        const fragDigest = sha(JSON.stringify({ content: f.content, revision: f.revision, implementationState: f.implementation_state, implementationEvidence: f.implementation_evidence }));
        const src = { specId: ctx.manSpec, specDigest, implementation: { reference: 'r', version: 'v', content: 'c'.repeat(20) }, implementationDigest: 'i1', skillDigest };
        const doc = manualDoc;
        const rows = [
          ['man-cur', uxProject.id, { document: null, proposal: doc('Proposal cur'), source: src, publishedSource: null }, 1, '2026-01-03T00:00:00Z'],
          ['man-pub', uxProject.id, { document: doc('Published'), proposal: doc('Prop pub'), source: { ...src, implementationDigest: 'i2' }, publishedSource: src }, 2, '2026-01-02T00:00:00Z'],
          ['man-same', uxProject.id, { document: doc('Same'), proposal: doc('Prop same'), source: src, publishedSource: src }, 1, '2026-01-02T00:00:00Z'],
          ['man-old', uxProject.id, { document: null, proposal: doc('Old'), source: { ...src, specDigest: 'stale' }, publishedSource: null }, 1, '2026-01-01T00:00:00Z'],
          ['man-none', uxProject.id, { proposal: doc('No source') }, 1, '2026-01-01T00:00:00Z'],
          ['man-missing', uxProject.id, { document: null, proposal: doc('Missing'), source: { ...src, specId: 'nope' }, publishedSource: null }, 1, '2026-01-01T00:00:00Z'],
          ['man-skill', uxProject.id, { document: null, proposal: doc('Skill'), source: { ...src, skillDigest: 'old' }, publishedSource: null }, 1, '2026-01-01T00:00:00Z'],
          ['man-frag', project.id, { document: null, proposal: doc('Frag'), source: { ...src, specId: `fragment:${ctx.fragC}`, specDigest: fragDigest }, publishedSource: null }, 1, '2026-01-01T00:00:00Z'],
          ['man-v-pub', vProject.id, { document: doc('V pub'), proposal: doc('V prop'), source: src, publishedSource: src }, 1, '2026-01-02T00:00:00Z'],
          ['man-v-draft', vProject.id, { document: null, proposal: doc('V draft'), source: src, publishedSource: null }, 1, '2026-01-01T00:00:00Z'],
        ];
        for (const [id, pid, payload, revision, at] of rows) {
          await db.query(`INSERT INTO feature_manuals (id, project_id, payload, revision, updated_at) VALUES ($1, $2, $3::jsonb, $4, $5)`, [id, pid, JSON.stringify(payload), revision, at]);
        }
      }
      await db.end();
    }

    const transcript = [];
    // 仕様修正タスクの payload_sha256 は受け取った本文の生のバイト列のハッシュ。本文に構成ごとの id が入って値が変わるので、
    // 送った本文のハッシュと一致することを確かめてから「何番目に送った本文か」に置き換える (一致しなければそのまま残り、差になる)
    const sentDigests = new Map();
    for (const step of steps) {
      // 一覧が作成時刻の順で、同じ ms の行は ULID (乱数) の順になるので、時刻をずらす
      if (step.delay) await new Promise((r) => setTimeout(r, step.delay));
      const body = step.raw !== undefined ? (typeof step.raw === 'function' ? step.raw(ctx) : step.raw)
        : step.body === undefined ? undefined
        : JSON.stringify(typeof step.body === 'function' ? step.body(ctx) : step.body);
      if (step.method === 'POST' && body !== undefined && step.path(ctx).endsWith('/revision-tasks')) {
        const digest = createHash('sha256').update(body).digest('hex');
        if (!sentDigests.has(digest)) sentDigests.set(digest, `<body ${sentDigests.size + 1}>`);
      }
      const res = await send(step.via === 'node' ? nodePort : target, step.method, step.path(ctx), step.headers ?? JSON_HEADERS, body).catch((e) => {
        throw new Error(`step "${step.label}" (${mode}): ${e.message}`);
      });
      if (step.manifest) {
        const oracle = await send(oraclePort, 'GET', step.path(ctx), JSON_HEADERS);
        assert.equal(oracle.status, 200);
        assert.deepEqual(res.bytes, oracle.bytes, step.label);
        res.body = res.body.replace(/"revision":"[0-9a-f]{64}"/g, '"revision":"<verified>"');
      }
      if (step.status) assert.equal(res.status, step.status, step.label);
      if (step.check) step.check(res, ctx);
      if (step.exportFile) {
        assert.equal(res.headers['content-disposition'], step.download ? `attachment; filename="${step.exportFile}"` : undefined);
        assert.equal(res.headers['content-type'], step.exportFile === 'flow.mmd' ? 'text/vnd.mermaid; charset=utf-8'
          : step.exportFile === 'spec.md' ? 'text/markdown; charset=utf-8' : 'application/json');
      }
      if (step.asset) {
        const headers = ['content-type', 'cache-control', 'cdn-cache-control', 'cloudflare-cdn-cache-control', 'expires', 'pragma'];
        transcript.push(JSON.stringify([headers.map(h => res.headers[h]), res.bytes.toString('base64')]));
      }
      if (step.save && res.status < 300) ctx[step.save] = Object.values(JSON.parse(res.body))[0].id;
      if (step.pick && res.status < 300) Object.assign(ctx, step.pick(JSON.parse(res.body)));
      transcript.push(`${step.label}: ${res.status} ${res.headers['content-type'] ?? '-'} ${step.asset ? "<bytes>" : normalize(res.body)}`);
    }

    // 最後の DB の行 (audit_log は書いた順、domains は project と名前の順)
    const { Client } = serverRequire('pg');
    const db = new Client({ connectionString: url });
    await db.connect();
    const dump = async (sql) => (await db.query(sql)).rows.map((r) => normalize(JSON.stringify(r.row))
      .replace(/"payload_sha256":"([0-9a-f]{64})"/g, (all, digest) => (sentDigests.has(digest) ? `"payload_sha256":"${sentDigests.get(digest)}"` : all)));
    transcript.push('-- scenes', ...await dump('SELECT row_to_json(d) AS row FROM scene_documents d ORDER BY layout_id'));
    transcript.push('-- positions', ...await dump('SELECT row_to_json(p) AS row FROM scene_map_positions p JOIN layouts l ON p.layout_id=l.id ORDER BY l.name'));
    transcript.push('-- domains', ...await dump(`SELECT row_to_json(d) AS row FROM domains d JOIN projects p ON p.id = d.project_id ORDER BY p.name, d.name`));
    transcript.push('-- objects', ...await dump(`SELECT row_to_json(o) AS row FROM objects o JOIN projects p ON p.id = o.project_id ORDER BY p.name, o.label`));
    transcript.push('-- object_attrs', ...await dump(`SELECT row_to_json(a) AS row FROM (SELECT * FROM object_attrs ORDER BY id) a`));
    transcript.push('-- layouts', ...await dump(`SELECT row_to_json(l) AS row FROM layouts l JOIN projects p ON p.id = l.project_id ORDER BY p.name, l.name`));
    transcript.push('-- layout_objects', ...await dump(`SELECT row_to_json(o) AS row FROM layout_objects o JOIN layouts l ON l.id = o.layout_id ORDER BY l.name, o.ordinal, o.position::text`));
    transcript.push('-- cameras', ...await dump(`SELECT row_to_json(c) AS row FROM cameras c JOIN layouts l ON l.id = c.layout_id ORDER BY l.name, c.name`));
    transcript.push('-- specs', ...await dump(`SELECT row_to_json(s) AS row FROM specs s JOIN projects p ON p.id = s.project_id ORDER BY p.name, s.code`));
    transcript.push('-- spec_targets', ...await dump(`SELECT row_to_json(t) AS row FROM (SELECT * FROM spec_targets ORDER BY id) t`));
    transcript.push('-- spec_acceptance', ...await dump(`SELECT row_to_json(a) AS row FROM spec_acceptance a JOIN specs s ON s.id = a.spec_id ORDER BY s.code, a.ordinal, a.text`));
    transcript.push('-- transitions', ...await dump(`SELECT row_to_json(t) AS row FROM transitions t JOIN projects p ON p.id = t.project_id ORDER BY p.name, t.ordinal, t.trigger, t.condition`));
    transcript.push('-- project_constraints', ...await dump(`SELECT row_to_json(k) AS row FROM project_constraints k JOIN projects p ON p.id = k.project_id ORDER BY p.name, k.title`));
    transcript.push('-- projects ux', ...await dump(`SELECT row_to_json(u) AS row FROM (SELECT name, ux_experience, ux_design, ux_goal, ux_story, ux_emotions, ux_catchcopy, ux_catchcopy_origin, ux_target, ux_goal_revision, updated_at FROM projects ORDER BY name) u`));
    transcript.push('-- spec_fragments', ...await dump(`SELECT row_to_json(f) AS row FROM spec_fragments f JOIN projects p ON p.id = f.project_id ORDER BY p.name, f.content`));
    transcript.push('-- spec_sprints', ...await dump(`SELECT row_to_json(s) AS row FROM spec_sprints s JOIN projects p ON p.id = s.project_id ORDER BY p.name, s.title`));
    transcript.push('-- spec_sprint_fragments', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT s.title, f.content, sf.added_by, sf.added_at FROM spec_sprint_fragments sf JOIN spec_sprints s ON s.id = sf.sprint_id JOIN spec_fragments f ON f.id = sf.fragment_id ORDER BY s.title, f.content) x`));
    transcript.push('-- spec_version_logs', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT p.name, l.version, l.revision, l.kind, l.payload->'after'->>'content' AS content FROM spec_version_logs l JOIN projects p ON p.id = l.project_id ORDER BY p.name, l.revision) x`));
    transcript.push('-- data_designs', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT p.name, d.definition::text AS definition, d.revision, d.updated_by, d.created_at, d.updated_at FROM data_designs d JOIN projects p ON p.id = d.project_id ORDER BY p.name) x`));
    transcript.push('-- project_visuals', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT p.name, v.id, v.kind, v.label, v.note, v.featured, v.mime_type, v.byte_size, v.digest, md5(v.data_url) AS data_url, v.revision, v.created_by, v.created_at, v.updated_at, v.deleted_at FROM project_visuals v JOIN projects p ON p.id = v.project_id ORDER BY p.name, v.label) x`));
    transcript.push('-- ux_scenarios', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM ux_scenarios ORDER BY name) x`));
    transcript.push('-- ux_use_cases', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM ux_use_cases ORDER BY title) x`));
    transcript.push('-- ux_canvases', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT c.*, s.name FROM ux_canvases c JOIN ux_scenarios s ON s.id = c.scenario_id ORDER BY s.name) x`));
    transcript.push('-- ux_boundary_decisions', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM ux_boundary_decisions ORDER BY proposal_id) x`));
    transcript.push('-- ux_evidence', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM ux_evidence ORDER BY source_ref, target_kind) x`));
    transcript.push('-- domain_memberships', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT c.name AS core, b.name AS business FROM domain_memberships m JOIN domains c ON c.id = m.core_id JOIN domains b ON b.id = m.business_id ORDER BY c.name, b.name) x`));
    transcript.push('-- feature_manuals', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM feature_manuals ORDER BY id) x`));
    transcript.push('-- acceptance_runs', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM acceptance_runs ORDER BY started_at, id) x`));
    transcript.push('-- acceptance_results', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM acceptance_results ORDER BY id) x`));
    transcript.push('-- spec_version_heads', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT p.name, h.major, h.minor, h.patch, h.revision, h.suppress FROM spec_version_heads h JOIN projects p ON p.id = h.project_id ORDER BY p.name) x`));
    transcript.push('-- spec_version_logs R', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT l.version, l.revision, l.kind, l.payload FROM spec_version_logs l JOIN projects p ON p.id = l.project_id WHERE p.name = 'Versions' AND l.kind IN ('reconstruction', 'release') ORDER BY l.revision) x`));
    transcript.push('-- spec_reconstructions', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT r.confirmed_version, r.payload FROM spec_reconstructions r JOIN projects p ON p.id = r.project_id ORDER BY p.name, r.id) x`));
    transcript.push('-- spec_reconstruction_fragments', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT f.content, x.disposition, x.reason FROM spec_reconstruction_fragments x JOIN spec_fragments f ON f.id = x.fragment_id ORDER BY f.content) x`));
    transcript.push('-- spec_revision_tasks', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT * FROM spec_revision_tasks ORDER BY created_at, source_event_id) x`));
    transcript.push('-- spec_revision_task_images', ...await dump(`SELECT row_to_json(x) AS row FROM (SELECT t.source_event_id, i.shot_id, i.content_type, md5(i.data_base64) AS data, i.byte_length, i.deleted_at FROM spec_revision_task_images i JOIN spec_revision_tasks t ON t.id = i.task_id ORDER BY t.source_event_id, i.shot_id) x`));
    transcript.push('-- audit_log', ...await dump(`SELECT row_to_json(a) AS row FROM (SELECT * FROM audit_log ORDER BY id) a`));
    await db.end();
    if (mode === 'fwd' && !node.log().includes('native forward')) transcript.push('!! fwd did not enable the native forward');
    return transcript;
  } catch (e) {
    for (const c of children) console.error(`--- ${c.label} log ---\n${c.log()}`);
    throw e;
  } finally {
    for (const c of children) c.kill('SIGTERM');
    await new Promise((r) => setTimeout(r, 300));
  }
}

const work = mkdtempSync(join(tmpdir(), 'pf-write-parity-'));
let pg = null;
let failures = 0;
try {
  pg = await startPostgres(join(work, 'pg'), values['pg-bindir']);
  await generationParity(pg, values.native, normalizer);
  const results = {};
  for (const mode of ['node', 'native', 'fwd']) results[mode] = await runMode(mode, pg, work);
  const base = results.node;
  for (const mode of ['native', 'fwd']) {
    const other = results[mode];
    const n = Math.max(base.length, other.length);
    let diffs = 0;
    for (let i = 0; i < n; i++) {
      if (base[i] === other[i]) continue;
      diffs += 1;
      console.log(`FAIL ${mode} line ${i + 1}\n  node:  ${base[i]}\n  ${mode}: ${other[i]}`);
    }
    if (diffs === 0) console.log(`${n}/${n} matched (${mode} writes)`);
    failures += diffs;
  }
  if (process.env.PF_WRITE_PARITY_SHOW) console.log(base.join('\n'));
} catch (e) {
  failures += 1;
  console.error(String(e?.stack ?? e));
} finally {
  try { pg?.stop(); } catch (e) { console.error(`pg_ctl stop failed: ${e}`); }
  rmSync(work, { recursive: true, force: true });
}
process.exit(failures === 0 ? 0 : 1);
