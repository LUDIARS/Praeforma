import { getDbState } from '../db/connection.ts';
import { AppError } from './errors.ts';

const active = new Set<string>();

export async function withNotionProjectLock<T>(pid: string, work: () => Promise<T>): Promise<T> {
  const pool = getDbState().pool;
  // Each advisory lock occupies a pool connection while the sync itself also needs connections.
  if (active.has(pid) || (pool && active.size >= Math.max(1, Math.floor((pool.options.max ?? 10) / 2))))
    throw AppError.conflict('notion_sync_busy');
  active.add(pid);
  try {
    if (!pool) return await work();
    const client = await pool.connect();
    const key = 'praeforma:notion:' + pid;
    let locked = false;
    let releaseError: Error | undefined;
    try {
      const result = await client.query('SELECT pg_try_advisory_lock(hashtextextended($1, 0)) AS locked', [key]);
      locked = result.rows[0]?.locked === true;
      if (!locked) throw AppError.conflict('notion_sync_busy');
      return await work();
    } finally {
      if (locked) {
        try { await client.query('SELECT pg_advisory_unlock(hashtextextended($1, 0))', [key]); }
        catch { releaseError = new Error('notion_lock_release_failed'); }
      }
      client.release(releaseError);
    }
  } finally {
    active.delete(pid);
  }
}
