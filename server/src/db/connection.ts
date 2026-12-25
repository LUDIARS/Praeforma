// Drizzle + pg pool。 起動失敗を許容する設計 (= DB が落ちていても healthz は返す)。

import { drizzle, type NodePgDatabase } from 'drizzle-orm/node-postgres';
import pg from 'pg';
import * as schema from './schema/index.ts';

const { Pool } = pg;

let pool: pg.Pool | null = null;
let db: NodePgDatabase<typeof schema> | null = null;
let connectError: string | null = null;

export interface LocalSqliteDatabase {
  prepare(sql: string): { run(...params: unknown[]): { changes: number }; all(...params: unknown[]): Record<string,unknown>[] };
  transaction<T>(work: () => T): () => T;
}

let localSqlite: LocalSqliteDatabase | null = null;

export interface DbState {
  ok: boolean;
  pool: pg.Pool | null;
  db: NodePgDatabase<typeof schema> | null;
  error: string | null;
}

/**
 * ローカル「仕様書レビュー」モード: 埋め込み SQLite (better-sqlite3) を開き、 Studio 最小
 * サブセットの DDL を流して drizzle を構成する。 Postgres も Cernere も不要。
 * 返す drizzle は型上は NodePgDatabase に寄せる (クエリ API は方言間で構造的に互換)。
 */
export async function initLocalDb(dbPath: string): Promise<DbState> {
  try {
    const { mkdirSync } = await import('node:fs');
    const { dirname } = await import('node:path');
    mkdirSync(dirname(dbPath), { recursive: true });
    const Database = (await import('better-sqlite3')).default;
    const { drizzle: drizzleSqlite } = await import('drizzle-orm/better-sqlite3');
    const { sqliteTables, SQLITE_DDL, SQLITE_ALTERS, SQLITE_BACKFILLS } = await import('./sqlite-schema.ts');
    const sqlite = new Database(dbPath);
    localSqlite = sqlite as unknown as LocalSqliteDatabase;
    sqlite.pragma('journal_mode = WAL');
    for (const ddl of SQLITE_DDL) sqlite.exec(ddl);
    // 既存 DB への列追加。 SQLite の ALTER には IF NOT EXISTS が無いので duplicate column だけ握る。
    for (const alter of SQLITE_ALTERS) {
      try {
        sqlite.exec(alter);
      } catch (e) {
        if (!/duplicate column/i.test(String(e))) throw e;
      }
    }
    // 追加した列・表へ既存の行を写す (冪等。例: 企画概要書の rv1、migration 021 と同じ)。
    for (const backfill of SQLITE_BACKFILLS) sqlite.exec(backfill);
    db = drizzleSqlite(sqlite, { schema: sqliteTables }) as unknown as NodePgDatabase<typeof schema>;
    connectError = null;
    console.log(`[db] local sqlite ready: ${dbPath}`);
    return { ok: true, pool: null, db, error: null };
  } catch (e) {
    const msg = e instanceof Error ? e.message : String(e);
    connectError = msg;
    console.error(`[db] local sqlite init failed: ${msg}`);
    return { ok: false, pool: null, db: null, error: msg };
  }
}

/** 起動時 1 回呼ぶ。 接続失敗時は throw せず error を state に残す。 */
export async function initDb(databaseUrl: string): Promise<DbState> {
  try {
    pool = new Pool({ connectionString: databaseUrl, max: 20 });
    // 使っていない接続が切れたときの通知。 受けないと、 DB の再起動でサーバごと落ちる
    pool.on('error', (e) => console.warn(`[db] idle connection lost: ${e.message}`));
    // smoke ping
    await pool.query('SELECT 1');
    // Postgres へ切り替えたら SQLite handle は無効。 残すと raw SQL だけ別 store に
    // 書き込む経路ができるので必ず落とす。
    localSqlite = null;
    db = drizzle(pool, { schema });
    connectError = null;
    console.log('[db] connected');
    return { ok: true, pool, db, error: null };
  } catch (e) {
    const msg = e instanceof Error ? e.message : String(e);
    connectError = msg;
    console.warn(`[db] connection failed: ${msg} — healthz は db:"down" を返す`);
    return { ok: false, pool: null, db: null, error: msg };
  }
}

const CHECK_INTERVAL_MS = 5_000;
const CHECK_TIMEOUT_MS = 2_000;
let reachable = true;

/** DB に届くか。 裏で確かめた最後の結果で、 読むだけなら DB を待たない (AIFormat RULE_SRE.md §2.2)。 */
export function isDbReachable(): boolean {
  return reachable;
}

/** Postgres に届くかを定期に確かめ始める。 1 回は 2 秒で諦める。 */
export function watchDb(): void {
  const target = pool;
  if (!target) return;
  const check = async (): Promise<void> => {
    let timer: NodeJS.Timeout | undefined;
    const now = await Promise.race([
      target.query('SELECT 1').then(() => true, () => false),
      new Promise<boolean>((resolve) => { timer = setTimeout(resolve, CHECK_TIMEOUT_MS, false); }),
    ]);
    clearTimeout(timer);
    if (now !== reachable) console.warn(`[db] ${now ? 'reachable again' : 'not reachable'}`);
    reachable = now;
    setTimeout(() => void check(), CHECK_INTERVAL_MS).unref();
  };
  setTimeout(() => void check(), CHECK_INTERVAL_MS).unref();
}

/** 設定不備で接続を試みないとき。 healthz が理由付きで db:"down" を返すよう state だけ残す。 */
export function markDbUnavailable(reason: string): DbState {
  pool = null;
  db = null;
  localSqlite = null;
  connectError = reason;
  console.warn(`[db] not connected: ${reason}`);
  return { ok: false, pool: null, db: null, error: reason };
}

export function getDb(): NodePgDatabase<typeof schema> {
  if (!db) throw new Error('db not initialized (or connection failed)');
  return db;
}

export function getDbState(): DbState {
  return { ok: db !== null, pool, db, error: connectError };
}

export function getLocalSqlite(): LocalSqliteDatabase | null {
  return localSqlite;
}
