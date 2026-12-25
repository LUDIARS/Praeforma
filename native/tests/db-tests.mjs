#!/usr/bin/env node
// DB を使う C++ のテスト (DB_TEST_CASE)。使い捨ての Postgres に migration を当て、テストごとに空の DB を渡す
//
//   node native/tests/db-tests.mjs --bin <praeforma_native_test_* のあるフォルダ> [--pg-bindir <dir>]
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { migrate, startPostgres } from './parity/lib.mjs';

const { values } = parseArgs({ options: { bin: { type: 'string' }, 'pg-bindir': { type: 'string' } } });
if (!values.bin) {
  console.error('usage: db-tests.mjs --bin <folder of praeforma_native_test_*> [--pg-bindir <dir>]');
  process.exit(2);
}

// 実行ファイルの名前 → ソース。ソースの DB_TEST_CASE の数だけ「ran」が出ることを確かめる
const tests = { structure: 'areas/11_structure_tests.cpp', chain_ledger: 'chain_ledger_tests.cpp' };

const base = mkdtempSync(join(tmpdir(), 'pf-db-tests-'));
const pg = await startPostgres(join(base, 'pg'), values['pg-bindir']);
let failed = false;
try {
  for (const [name, source] of Object.entries(tests)) {
    const url = await pg.createDatabase(`t_${name}`);
    migrate(url);
    const exe = join(resolve(values.bin), `praeforma_native_test_${name}${process.platform === 'win32' ? '.exe' : ''}`);
    const expected = readFileSync(fileURLToPath(new URL(source, import.meta.url)), 'utf8').match(/^DB_TEST_CASE\(/gm)?.length ?? 0;
    let out = '';
    try {
      out = execFileSync(exe, [], { env: { ...process.env, PF_TEST_DATABASE_URL: url }, stdio: ['ignore', 'pipe', 'inherit'] }).toString();
    } catch (err) {
      out = String(err.stdout ?? err);
      failed = true;
    }
    process.stdout.write(out);
    const ran = out.match(/^ran /gm)?.length ?? 0;
    if (expected === 0 || ran !== expected) {
      console.log(`FAIL ${name}: ${ran} of ${expected} database tests ran`);
      failed = true;
    }
  }
} finally {
  pg.stop();
  rmSync(base, { recursive: true, force: true });
}
process.exit(failed ? 1 : 0);
