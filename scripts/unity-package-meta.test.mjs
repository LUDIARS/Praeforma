import assert from 'node:assert/strict';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { test } from 'node:test';
import { runPackageMeta } from './unity-package-meta.mjs';

const primary = 'Packages/jp.ludiars.praeforma';
const overlay = 'Packages/jp.ludiars.praeforma.tela';
const existing = 'fileFormatVersion: 2\r\nguid: 1234567890abcdef1234567890abcdef\r\n';

function fixture(t) {
  const root = mkdtempSync(join(tmpdir(), 'praeforma-package-meta-'));
  t.after(() => rmSync(root, { recursive: true, force: true }));
  mkdirSync(join(root, primary, 'Runtime'), { recursive: true });
  mkdirSync(join(root, overlay), { recursive: true });
  const errors = [];
  return {
    errors,
    invoke: (...args) => runPackageMeta(root, args, { log() {}, error: line => errors.push(line) }),
    write: (path, content) => writeFileSync(join(root, path), content),
    read: path => readFileSync(join(root, path), 'utf8'),
    exists: path => existsSync(join(root, path)),
  };
}

test('check reports missing asset and folder sidecars without creating them', t => {
  const { errors, invoke, write, exists } = fixture(t);
  write(`${primary}/Runtime/View.cs`, 'class View {}\n');
  write(`${overlay}/package.json`, '{}\n');

  assert.equal(invoke('--check'), 1);
  const missing = errors.map(line => line.replaceAll('\\', '/'));
  assert.ok(missing.includes(`Missing: ${primary}/Runtime.meta`));
  assert.ok(missing.includes(`Missing: ${primary}/Runtime/View.cs.meta`));
  assert.ok(missing.includes(`Missing: ${overlay}/package.json.meta`));
  assert.equal(exists(`${primary}/Runtime.meta`), false);
});

test('generation preserves existing metadata and chooses importers for new assets', t => {
  const { invoke, write, read } = fixture(t);
  write(`${primary}/README.md`, '# Existing\n');
  write(`${primary}/README.md.meta`, existing);
  const assets = [
    [`${primary}/Runtime/View.cs`, 'class View {}', 'MonoImporter'],
    [`${primary}/Runtime/Views.asmdef`, '{}', 'AssemblyDefinitionImporter'],
    [`${overlay}/CHANGELOG.md`, '# Changes', 'TextScriptImporter'],
    [`${overlay}/package.json`, '{}', 'TextScriptImporter'],
    [`${overlay}/LICENSE`, 'Example license', 'TextScriptImporter'],
    [`${overlay}/asset.bin`, Buffer.from([0, 255]), 'DefaultImporter'],
  ];
  for (const [path, content] of assets) write(path, content);
  assert.equal(invoke(), 0);
  assert.equal(invoke('--check'), 0);

  const folder = `${primary}/Runtime.meta`;
  assert.match(read(folder), /^folderAsset: yes\nDefaultImporter:$/m);
  for (const [path, , importer] of assets) {
    const metadata = read(`${path}.meta`);
    assert.match(metadata, /^fileFormatVersion: 2\nguid: [0-9a-f]{32}$/m);
    assert.match(metadata, new RegExp(`^${importer}:$`, 'm'));
  }

  const paths = [folder, `${primary}/README.md.meta`, ...assets.map(([path]) => `${path}.meta`)];
  const first = paths.map(read);
  const guids = first.map(data => /^guid: ([0-9a-f]{32})\r?$/m.exec(data)[1]);
  assert.equal(new Set(guids).size, paths.length);
  assert.equal(invoke(), 0);
  assert.deepEqual(paths.map(read), first);
  assert.equal(read(`${primary}/README.md.meta`), existing);
});

test('check rejects malformed and duplicate GUIDs across packages', t => {
  const { errors, invoke, write } = fixture(t);
  write(`${primary}/Runtime.meta`, 'guid: invalid\n');
  write(`${primary}/README.md`, 'README');
  write(`${primary}/README.md.meta`, existing);
  write(`${overlay}/README.md`, 'README');
  write(`${overlay}/README.md.meta`, existing.toUpperCase().replace('GUID:', 'guid:'));
  assert.equal(invoke('--check'), 1);
  assert.ok(errors.some(line => line.startsWith('Invalid GUID:')));
  assert.ok(errors.some(line => line.startsWith('Duplicate GUID ')));
});
