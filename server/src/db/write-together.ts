// 複数の書き込みを 1 つにまとめる。途中で失敗したら、どれも書かなかったことにする。
import { sql } from 'drizzle-orm';
import type { NodePgDatabase } from 'drizzle-orm/node-postgres';
import { getDb, getLocalSqlite } from './connection.ts';
import type * as schema from './schema/index.ts';

type Writer = Pick<NodePgDatabase<typeof schema>, 'insert' | 'update' | 'delete'>;

/** 同じ親への差し替えを順番に通すための行。 */
export interface ParentRow { table: 'objects' | 'specs' | 'layouts' | 'acceptance_runs'; id: string }

/**
 * `build` が返す書き込みを、並びの順に 1 つのトランザクションで流す。読み取りと確認は呼ぶ前に済ませる。
 * SQLite (ローカルモード) のトランザクションは同期なので、`build` の中では await しない。
 */
export async function writeTogether(build: (db: Writer) => PromiseLike<unknown>[], parent?: ParentRow): Promise<void> {
  const sqlite = getLocalSqlite();
  if (sqlite) {
    sqlite.transaction(() => {
      for (const write of build(getDb())) (write as unknown as { run(): unknown }).run();
    })();
    return;
  }
  await getDb().transaction(async (tx) => {
    // 差し替えが重なっても、後の方が前の方の行を見てから消すようにする
    if (parent) await tx.execute(sql`SELECT 1 FROM ${sql.identifier(parent.table)} WHERE id = ${parent.id} FOR NO KEY UPDATE`);
    for (const write of build(tx)) await write;
  });
}

/** 重なりがあるか。 */
export const hasDuplicate = (values: readonly string[]): boolean => new Set(values).size !== values.length;
