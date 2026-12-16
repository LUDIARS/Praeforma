// Opt-in wall clock test. Never accept the 502 as success or automatically repeat the write.
import assert from 'node:assert/strict';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { setTimeout as wait } from 'node:timers/promises';
import { parseArgs } from 'node:util';
import { serverRequire, startPostgres } from './lib.mjs';
import { withGenerationFixture } from './generation-parity.mjs';

const { values } = parseArgs({ options: { native: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.native) throw new Error('--native <path to praeforma-native> required');

async function checkDeadlines({ origin, nativeOrigin, url, bin, p, specId, req }) {
  const { fragment } = await req(p + '/spec-fragments', {
    content: 'deadline-expire', sourceEventId: '00000000-0000-4000-8000-000000000002',
  });
  const proposal = p + '/spec-versions/reconstructions';
  const manual = {
    id: '00000000-0000-4000-8000-000000000001', expectedRevision: 0, specId,
    implementation: { reference: 'deadline-late', version: '1', content: 'Sample message is on the screen.' },
  };
  const db = new (serverRequire('pg').Client)({ connectionString: url });
  await db.connect();
  const count = async (sql) => (await db.query(sql)).rowCount;
  const calls = () => readFileSync(bin + '.calls', 'utf8').trim().split('\n').length;
  const start = performance.now();
  // Different guard families, so both requests can run concurrently.
  const expire = async () => {
    const response = await fetch(nativeOrigin + proposal, {
      method: 'POST', headers: { origin: nativeOrigin, 'content-type': 'application/json' },
      body: 'null', signal: AbortSignal.timeout(140_000),
    });
    const ms = Math.round(performance.now() - start);
    assert.equal(response.status, 504);
    assert.deepEqual(await response.json(), { error: 'llm_generation_timeout' });
    assert.ok(ms >= 119_000 && ms < 140_000, 'unexpected writer deadline ' + ms);
    // Signal 0 checks existence without terminating the process. A 504 alone
    // would also pass if the native worker left the 150 s mock running.
    const pid = Number(readFileSync(bin + '.expire-pid', 'utf8'));
    assert.ok(Number.isSafeInteger(pid) && pid > 0);
    assert.throws(() => process.kill(pid, 0), { code: 'ESRCH' });
    assert.equal(await count('SELECT id FROM spec_reconstructions'), 0);
    // An invalid plan reaches validation after the lock is released. It cannot create a proposal.
    const result = await req(proposal + '/external', {
      fragmentIds: [fragment.id], plan: { changes: [], deferred: [] },
    }, 400);
    assert.equal(result.error, 'unaccounted_reconstruction_fragment');
    console.log('native', ms, 'ms: 504, mock exited, no proposal, guard released');
  };
  const late = async () => {
    const reply = await req(p + '/manuals/generate', manual, 502);
    const ms = Math.round(performance.now() - start);
    assert.deepEqual(reply, { error: 'native_unavailable' });
    assert.ok(ms >= 29_000 && ms < 36_000, 'unexpected forwarding deadline ' + ms);
    assert.equal(await count('SELECT id FROM feature_manuals'), 0);
    assert.equal(calls(), 2);
    console.log('forward', ms, 'ms: 502, no manual yet');
    for (let i = 0; i < 100; i++) {
      const response = await fetch(origin + p + '/manuals/' + manual.id, { signal: AbortSignal.timeout(5000) });
      const data = await response.json();
      if (response.status === 200) {
        assert.equal(data.manual.revision, 1);
        assert.equal(data.manual.proposal.title, '手順');
        console.log('read back', Math.round(performance.now() - start), 'ms: revision 1');
        return;
      }
      assert.equal(response.status, 404);
      await wait(200);
    }
    assert.fail('late write not observed');
  };
  try {
    const results = await Promise.allSettled([expire(), late()]);
    for (const result of results) if (result.status === 'rejected') throw result.reason;
    assert.equal(calls(), 2);
    assert.equal(await count('SELECT id FROM feature_manuals WHERE revision=1'), 1);
    assert.equal(await count("SELECT id FROM audit_log WHERE action='manual.generate'"), 1);
    assert.equal(await count('SELECT id FROM spec_reconstructions'), 0);
    console.log('2 CLI calls for 2 requests, 1 manual, 1 audit event, 0 proposals');
  } finally {
    await db.end();
  }
}

const work = mkdtempSync(join(tmpdir(), 'pf-deadlines-'));
let pg;
try {
  pg = await startPostgres(join(work, 'pg'), values['pg-bindir']);
  await withGenerationFixture(pg, values.native, checkDeadlines);
} finally {
  pg?.stop();
  rmSync(work, { recursive: true, force: true });
}
