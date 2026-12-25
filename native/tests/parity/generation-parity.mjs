// write-parity.mjs から実行。使い捨ての DB、偽 CLI、ループバックの Anatomia 代役だけを使う。
import { mkdirSync, readFileSync, mkdtempSync, writeFileSync, existsSync, rmSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import assert from 'node:assert/strict';
import { setTimeout as wait } from 'node:timers/promises';
import { cliFile, freePort, start, waitHealthy, migrate, serverRequire, repoRoot } from './lib.mjs';
async function run(mode, pg, executable, normalize) {
  const transcript = { responses: {} };
  const work = mkdtempSync(join(tmpdir(), 'pf-node-golden-'));
  const bin = join(work, '模擬 CLI', 'claude'); // 日本語と空白を含む場所
  mkdirSync(dirname(bin), { recursive: true });
  const fake = async () => {
    process.stdin.setEncoding('utf8');
    let text = '';
    for await (const chunk of process.stdin) text += chunk;
    const io = await import('node:fs');
    if (process.env.ANTHROPIC_API_KEY) process.exit(9);
    const args = process.argv.slice(2);
    if (args[0] !== '-p' || args[args.indexOf('--model') + 1] !== 'claude-fixture') process.exit(8);
    io.appendFileSync(process.argv[1] + '.calls', JSON.stringify({ args, text }) + '\n');
    if (process.argv.includes('--json-schema')) {
      if (JSON.parse(text).message.content[1].source.media_type === 'image/jpeg') {
        console.log(JSON.stringify({ structured_output: { candidates: [] } }));
        return;
      }
      if (JSON.parse(text).message.content[1].source.media_type === 'image/webp') {
        // 画像の末尾 3 バイト 'out' (base64 で b3V0) なら出力そのものを、ほかは result の中を壊す
        console.log(text.includes('b3V0') ? 'Error: 応答を作れませんでした' : JSON.stringify({ result: '{"candidates": [1 2]}' }));
        return;
      }
      const frame = {
        id: 'f',
        name: 'frame',
        description: '',
        states: [],
        x: 0,
        y: 0,
        width: 10,
        height: 10,
        viewport: { width: 10, height: 10 },
      };
      console.log(
        JSON.stringify({
          structured_output: { candidates: [{ id: 'a', label: 'box', confidence: 1, frame, elements: [], notes: [] }] },
        }),
      );
      return;
    }
    if (/"(?:fragments|implementation)":/.test(text)) {
      if (text.includes('fixture-refuse')) return console.log(JSON.stringify({ error: ' unavailable ' }));
      if (text.includes('fixture-invalid')) return console.log(JSON.stringify({ title: 'x' }));
      if (text.includes('fixture-exit')) process.exit(7);
      if (text.includes('fixture-large')) return console.log('あ'.repeat(100001));
      if (text.includes('fixture-repair') && !text.includes('前回の出力:')) return console.log('not JSON');
      const material = JSON.parse(text.split('前回の出力は')[0].trim().split('\n').at(-1));
      const fs = await import('node:fs');
      fs.writeFileSync(process.argv[1] + (material.fragments ? '.proposal' : '.manual'), '1');
      await new Promise((r) => setTimeout(r, 800));
      if (material.fragments)
        console.log(
          JSON.stringify({
            changes: [],
            deferred: material.fragments.map((f) => ({ fragmentId: f.id, reason: 'later' })),
          }),
        );
      else
        console.log(
          JSON.stringify({
            title: '手順',
            purpose: '説明',
            sections: [{ heading: '使い方', text: '押します' }],
            diagram: {
              caption: '流れ',
              steps: [
                { label: '押す', branches: [] },
                { label: '見る', branches: [] },
              ],
            },
          }),
        );
      return;
    }
    const cases = text.split('\n').find((line) => line.startsWith('ユースケース: '));
    if (cases) {
      if (text.includes('fixture-broken')) return console.log('結果:\n```json\n{\n  "candidates": [\n    { "name": "敵の出現", }\n  ]\n}\n```');
      const id = text.includes('fixture-mismatch') ? 'absent' : JSON.parse(cases.slice('ユースケース: '.length))[0].id;
      console.log(
        JSON.stringify({
          candidates: [
            {
              name: 'Core',
              purpose: 'Purpose',
              classification: 'core',
              use_case_ids: [id],
              confidence: 0.75,
              rationale: 'Evidence',
              existing_domain_refs: ['known'],
            },
          ],
        }),
      );
      return;
    }
    const rows = JSON.parse(text.trim().split('\n').at(-1));
    const item = { specId: rows[0].id, label: 'message', shape: 'text', evidence: rows[0].title };
    const fs = await import('node:fs');
    fs.writeFileSync(process.argv[1] + '.ready', '1');
    await new Promise((r) => setTimeout(r, 800));
    console.log(JSON.stringify({ parts: [item, { ...item, evidence: 'absent' }] }));
  };
  writeFileSync(cliFile(bin), '#!/usr/bin/env node\nprocess.argv[1] = ' + JSON.stringify(bin) + ';\n(' + fake.toString() + ')();\n', { mode: 0o700 });
  const mock = createServer((req, res) => {
    if (req.url !== '/api/projects/Fixture/domain-organization') return res.writeHead(404).end();
    res.end(
      JSON.stringify({
        knowledgeHead: 'fixture',
        domains: [{ id: 'known', name: 'Known', implementationStatus: 'implemented' }],
      }),
    );
  });
  let child, native;
  try {
    await new Promise((r) => mock.listen(0, '127.0.0.1', r));
    const url = await pg.createDatabase('pf_generation_' + mode);
    migrate(url);
    const port = await freePort();
    const origin = 'http://127.0.0.1:' + port;
    const nativePort = await freePort();
    const nativeOrigin = 'http://127.0.0.1:' + nativePort;
    const common = {
      PRAEFORMA_LOCAL_MODE: '1',
      PRAEFORMA_LOCAL_STORAGE: 'postgres',
      PRAEFORMA_DATABASE_URL: url,
      PRAEFORMA_PUBLIC_URL: origin,
      PRAEFORMA_PORT: String(port),
      PRAEFORMA_NATIVE_URL: '',
      ANTHROPIC_API_KEY: 'fixture-must-be-stripped',
      PRAEFORMA_CLAUDE_BIN: bin,
      PRAEFORMA_ACTIO_URL: '',
      PRAEFORMA_ANATOMIA_TOKEN: '',
      PRAEFORMA_ANATOMIA_URL: 'http://127.0.0.1:' + mock.address().port,
      PRAEFORMA_CLAUDE_MODEL: 'claude-fixture',
    };
    if (mode !== 'node') {
      native = start('native', resolve(executable), [], {
        ...common,
        PRAEFORMA_REPO_ROOT: repoRoot,
        PRAEFORMA_PORT: String(nativePort),
      });
      await waitHealthy(nativePort, native, 'native');
    }
    child = start('oracle', process.execPath, ['--import', 'tsx', 'server/src/local.ts'], {
      ...common,
      ...(mode === 'fwd' ? { PRAEFORMA_NATIVE_URL: nativeOrigin, PRAEFORMA_CLAUDE_BIN: bin + '.disabled' } : {}),
    });
    await waitHealthy(port, child, 'oracle');
    const req = async (path, body = {}, expected = 201, label = '') => {
      const form = body instanceof FormData;
      const target = mode === 'native' && label ? nativeOrigin : origin;
      const res = await fetch(target + path, {
        method: 'POST',
        headers: { origin: target, connection: 'close', ...(form ? {} : { 'content-type': 'application/json' }) },
        body: form ? body : JSON.stringify(body),
      });
      const value = await res.json();
      if (label) {
        if (process.env.PF_WRITE_PARITY_SHOW) console.log(mode, label, res.status, value.error ?? 'ok');
        transcript.responses[label] = [res.status, value];
      }
      assert.equal(res.status, expected, JSON.stringify(value).slice(0, 120));
      return value;
    };
    const pid = (await req('/api/projects', { name: 'Golden', org_id: 'test' })).project.id;
    const p = '/api/projects/' + pid;
    const domain = (await req(p + '/domains', { name: 'Domain' })).domain;
    const layout = (await req(p + '/layouts', { name: 'Scene' })).layout;
    const scene = p + '/layouts/' + layout.id + '/scene-editor';
    assert.deepEqual(await req(scene + '/suggest-parts', {}, 200, 'no specs'), []);
    const spec = await req(p + '/specs', {
      code: 'S-1',
      title: 'Message',
      targets: [
        { kind: 'domain', ref_id: domain.id },
        { kind: 'layout', ref_id: layout.id },
      ],
    });
    const pending = req(scene + '/suggest-parts', {}, 200, 'suggest');
    pending.catch(() => {});
    for (let i = 0; i < 150 && !existsSync(bin + '.ready'); i++) await wait(20);
    if (!existsSync(bin + '.ready')) {
      await pending;
      assert.fail('missing marker');
    }
    await req(scene + '/analyze', new FormData(), 429, 'shared busy');
    const suggestions = await pending;
    assert.equal(suggestions.length, 1);
    assert.equal(suggestions[0].spec, 'S-1「Message」');
    await req(scene + '/analyze', new FormData(), 400, 'busy released');
    const image = new FormData();
    image.set('image', new Blob([Buffer.from('iVBORw0KGgoA/w==', 'base64')], { type: 'image/png' }), 'test.png');
    const analysis = await req(scene + '/analyze', image, 200, 'image');
    assert.equal(analysis.candidates[0].id, 'a');
    const scenario = (
      await req(p + '/ux-design/scenarios', {
        name: 'Seed',
        actor: 'a',
        experience: 'e',
        goal: 'g',
        successOutcome: 's',
      })
    ).scenario;
    const ux = p + '/ux-design/scenarios/' + scenario.id;
    await req(ux + '/analysis', {}, 400, 'UX invalid');
    await req(ux + '/analysis', { expected_revision: 1 }, 400, 'UX empty selection');
    await req(ux + '/use-cases', { title: 'Seed', userIntent: 'u', trigger: 't', successOutcome: 's' });
    await req(ux + '/analysis', { expected_revision: 1 }, 409, 'UX unlinked');
    const db = new (serverRequire('pg').Client)({ connectionString: url });
    await db.connect();
    try {
      await db.query('UPDATE projects SET anatomia_repo=$1 WHERE id=$2', ['Fixture', pid]);
    } finally {
      await db.end();
    }
    const boundary = await req(ux + '/analysis', { expected_revision: 1 }, 201, 'UX boundary');
    assert.equal(boundary.proposals[0].confidence, 75);
    await req(ux + '/canvas/image-analysis', new FormData(), 400, 'UX revision');
    image.set('expected_canvas_revision', '0');
    await req(ux + '/canvas/image-analysis', image, 409, 'UX stale');
    image.set('expected_canvas_revision', '1');
    await req(ux + '/canvas/image-analysis', image, 201, 'UX image');
    await req(p + '/manuals/generate', {}, 400, 'manual invalid');
    const concurrent = async (suffix, first, second) => {
      const job = first();
      job.catch(() => {});
      for (let i = 0; i < 200 && !existsSync(bin + suffix); i++) await wait(20);
      if (!existsSync(bin + suffix)) {
        await job;
        assert.fail('missing fake CLI marker');
      }
      await second();
      return job;
    };
    const manual = {
      id: '00000000-0000-4000-8000-000000000001',
      expectedRevision: 0,
      specId: spec.spec.id,
      implementation: {
        reference: 'sample',
        version: '1',
        content: 'Sample message $(echo sample) ; | & is on the screen.',
      },
    };
    await concurrent(
      '.manual',
      () => req(p + '/manuals/generate', manual, 201, 'manual'),
      () => req(p + '/manuals/generate', manual, 429, 'manual busy'),
    );
    await req(p + '/manuals/generate', manual, 409, 'manual stale');
    const proposal = p + '/spec-versions/reconstructions';
    await req(proposal, {}, 400, 'proposal scope');
    await req(proposal, null, 400, 'proposal empty');
    const fragment = (
      await req(p + '/spec-fragments', { content: 'fragment', sourceEventId: '00000000-0000-4000-8000-000000000002' })
    ).fragment;
    const external = {
      fragmentIds: [fragment.id],
      plan: { changes: [], deferred: [{ fragmentId: fragment.id, reason: 'later' }] },
    };
    await concurrent(
      '.proposal',
      () => req(proposal, null, 201, 'proposal'),
      () => req(proposal + '/external', external, 429, 'proposal shared busy'),
    );
    await req(proposal + '/external', external, 201, 'proposal external');
    await req(p + '/spec-versions/reconstructions/external', {}, 400, 'external invalid');
    await req(proposal + '/external', { ...external, fragmentIds: [fragment.id, fragment.id] }, 400, 'duplicate scope');
    await req(proposal + '/external', { ...external, fragmentIds: [fragment.id, 'absent'] }, 409, 'mixed scope');
    await req(proposal + '/external', { ...external, plan: { changes: [], deferred: [] } }, 400, 'unaccounted');
    await req(
      proposal + '/external',
      { ...external, plan: { ...external.plan, rejected: external.plan.deferred } },
      400,
      'repeated fragment',
    );
    const revision = { expected_revision: 1 };
    await req(ux + '/analysis', { ...revision, note: 'fixture-mismatch' }, 502, 'boundary reference failure');
    await req(ux + '/analysis', { ...revision, note: 'fixture-broken' }, 502, 'boundary broken JSON');
    image.set('runtime', '{}');
    await req(scene + '/analyze', image, 400, 'bad runtime');
    image.set(
      'runtime',
      JSON.stringify({
        version: 1,
        source: 'fixture',
        capturedAt: '2026-01-01T00:00:00Z',
        viewport: { width: 10, height: 10 },
        nodes: [
          {
            id: 'n',
            parentId: null,
            label: 'Test',
            kind: 'box',
            bounds: { x: 0, y: 0, width: 10, height: 10 },
            ontologyRef: null,
            sampleText: null,
          },
        ],
      }),
    );
    await req(scene + '/analyze', image, 200, 'image with runtime');
    image.set('image', new Blob(['not PNG'], { type: 'image/png' }), 'file.png');
    await req(ux + '/canvas/image-analysis', image, 400, 'image signature failure');
    image.set('image', new Blob([new Uint8Array([255, 216, 255])], { type: 'image/jpeg' }), 'file.jpg');
    await req(ux + '/canvas/image-analysis', image, 502, 'invalid vision output');
    for (const tail of ['bad', 'out']) {
      image.set('image', new Blob(['RIFF0000WEBP' + tail], { type: 'image/webp' }), 'file.webp');
      await req(scene + '/analyze', image, 502, 'vision broken JSON ' + tail);
    }
    for (const [reference, status] of [
      ['fixture-refuse', 422],
      ['fixture-invalid', 422],
      ['fixture-exit', 502],
      ['fixture-large', 502],
      ['fixture-repair', 201],
    ]) {
      await req(
        p + '/manuals/generate',
        { ...manual, expectedRevision: 1, implementation: { ...manual.implementation, reference } },
        status,
        reference,
      );
    }
    const audit = new (serverRequire('pg').Client)({ connectionString: url });
    await audit.connect();
    try {
      for (const table of [
        'ux_analysis_runs',
        'ux_boundary_proposals',
        'ux_image_analyses',
        'feature_manuals',
        'spec_reconstructions',
        'audit_log',
      ]) {
        transcript[table] = (await audit.query('SELECT * FROM ' + table + ' ORDER BY id')).rows;
      }
    } finally {
      await audit.end();
    }
    transcript.calls = readFileSync(bin + '.calls', 'utf8')
      .trim()
      .split('\n')
      .map((line) => JSON.parse(line));
    assert.equal(Object.keys(transcript.responses).length, 39);
    for (const label of ['boundary broken JSON', 'vision broken JSON bad', 'vision broken JSON out'])
      assert.match(transcript.responses[label][1].detail.reason, /^SyntaxError: /, label);
    assert.equal(transcript.spec_reconstructions.length, 2);
    assert.equal(transcript.ux_boundary_proposals.length, 1);
    assert.equal(transcript.feature_manuals[0].revision, 2);
    assert.equal(transcript.ux_image_analyses.filter((r) => r.status === 'error').length, 2);
    assert.equal(transcript.ux_analysis_runs.filter((r) => r.status === 'error').length, 2);
    return JSON.parse(normalize(JSON.stringify(transcript)));
  } finally {
    native?.kill('SIGTERM');
    mock.close();
    child?.kill('SIGTERM');
    await wait(300);
    rmSync(work, { recursive: true, force: true });
  }
}
export async function generationParity(pg, executable, normalizer) {
  // Recreate the oracle on every run, including its argv, prompts and persisted rows.
  const golden = await run('node', pg, executable, normalizer());
  for (const mode of ['native', 'fwd']) {
    const actual = await run(mode, pg, executable, normalizer());
    for (const key of Object.keys(golden)) assert.deepEqual(actual[key], golden[key], mode + ' ' + key);
    console.log(
      mode,
      Object.keys(golden.responses).length,
      'generation responses match Node including DB, argv and stdin',
    );
  }
}
