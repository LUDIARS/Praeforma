/**
 * Unsent submissions (design §5.3 EG-LR-3, §8.5). Entries hold only the fixed body bytes and the
 * destination URL (no tokens, §11). Stored in IndexedDB (localStorage holds about 5 MiB, too small for
 * bodies with images). Without IndexedDB the outbox lives in memory and is lost when the page closes.
 *
 * Entry: { id, url, bytes: Uint8Array, createdAt, state: 'pending' | 'failed' | 'config', attempts, nextAt, reason }
 */
import { CLIENT_LIMITS } from './limits.mjs';

const DB_NAME = 'praeforma-live-review';
const STORE = 'outbox';

/** Admission before a new submission (EG-LR-3): at most 20 entries and 64 MiB including the new one. */
export function checkOutboxAdmission(entries, newBytes, limits = CLIENT_LIMITS) {
  if (entries.length + 1 > limits.outboxEntries) return { ok: false, reason: 'count' };
  const total = entries.reduce((sum, entry) => sum + (entry.bytes?.byteLength ?? 0), 0);
  if (total + newBytes > limits.outboxBytes) return { ok: false, reason: 'bytes' };
  return { ok: true };
}

const request = (operation) => new Promise((resolve, reject) => {
  operation.onsuccess = () => resolve(operation.result);
  operation.onerror = () => reject(operation.error);
});

function openDatabase(factory) {
  return new Promise((resolve, reject) => {
    const opening = factory.open(DB_NAME, 1);
    opening.onupgradeneeded = () => {
      if (!opening.result.objectStoreNames.contains(STORE)) opening.result.createObjectStore(STORE, { keyPath: 'id' });
    };
    opening.onsuccess = () => resolve(opening.result);
    opening.onerror = () => reject(opening.error);
    opening.onblocked = () => reject(new Error('indexeddb_blocked'));
  });
}

function memoryOutbox() {
  const entries = new Map();
  return {
    persistent: false,
    async list() { return [...entries.values()].map((entry) => ({ ...entry })); },
    async put(entry) { entries.set(entry.id, { ...entry }); },
    async remove(id) { entries.delete(id); },
    close() {},
  };
}

/** Open the outbox. Falls back to memory (persistent: false) when IndexedDB is missing or refuses. */
export async function openOutbox(factory = globalThis.indexedDB) {
  if (!factory) return memoryOutbox();
  let db;
  try {
    db = await openDatabase(factory);
  } catch {
    return memoryOutbox();
  }
  const store = (mode) => db.transaction(STORE, mode).objectStore(STORE);
  return {
    persistent: true,
    async list() {
      const rows = await request(store('readonly').getAll());
      return rows.map((row) => ({ ...row, bytes: new Uint8Array(row.bytes) })).sort((a, b) => a.createdAt.localeCompare(b.createdAt));
    },
    async put(entry) { await request(store('readwrite').put({ ...entry, bytes: entry.bytes })); },
    async remove(id) { await request(store('readwrite').delete(id)); },
    close() { db.close(); },
  };
}
