import { test } from 'node:test';
import assert from 'node:assert/strict';

process.env.PRAEFORMA_LOCAL_MODE = '1';

test('writeTogether: SQLite でも、途中で失敗したら先の書き込みも残らない', async () => {
  const { initLocalDb, getDb, getLocalSqlite } = await import('../../db/connection.ts');
  const { writeTogether } = await import('../../db/write-together.ts');
  const { objectAttrs } = await import('../../db/schema/object.ts');
  const { eq } = await import('drizzle-orm');
  const state = await initLocalDb(':memory:');
  assert.equal(state.ok, true, state.error ?? undefined);
  const sqlite = getLocalSqlite() as unknown as { close(): void };
  try {
    const rows = async () => (await getDb().select().from(objectAttrs)).map((a) => [a.key, a.value]);
    const replace = (attrs: { key: string; value: unknown }[]) => writeTogether((db) => [
      db.delete(objectAttrs).where(eq(objectAttrs.objectId, 'o')),
      ...attrs.map((a) => db.insert(objectAttrs).values({ objectId: 'o', key: a.key, value: a.value as never })),
    ], { table: 'objects', id: 'o' });
    await replace([{ key: 'hp', value: 10 }]);
    assert.deepEqual(await rows(), [['hp', 10]]);
    await assert.rejects(replace([{ key: 'hp', value: 1 }, { key: 'hp', value: 2 }]), /UNIQUE/);
    assert.deepEqual(await rows(), [['hp', 10]]);
    // 組み立ての途中で断っても、何も書かない
    await assert.rejects(writeTogether((db): never => {
      db.delete(objectAttrs).where(eq(objectAttrs.objectId, 'o'));
      throw new Error('refused');
    }), /refused/);
    assert.deepEqual(await rows(), [['hp', 10]]);
  } finally {
    sqlite.close();
  }
});
