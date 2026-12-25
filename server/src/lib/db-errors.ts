// DB が断った理由の見分け。 文は DB の言語や版で変わるので、 番号 (SQLSTATE、 SQLite の code) で見る。
import { AppError } from './errors.ts';

/** 失敗と、 それを包んだ失敗の cause をたどって、 最初に見つかった番号を返す。 */
function databaseCode(error: unknown): string | null {
  for (let e = error, depth = 0; e && typeof e === 'object' && depth < 5; e = (e as { cause?: unknown }).cause, depth += 1) {
    const { code } = e as { code?: unknown };
    if (typeof code === 'string') return code;
  }
  return null;
}

const UNIQUE = new Set(['23505', 'SQLITE_CONSTRAINT_UNIQUE', 'SQLITE_CONSTRAINT_PRIMARYKEY']);

/** 一意の索引に当たった失敗か。 */
export function isUniqueViolation(error: unknown): boolean {
  return UNIQUE.has(databaseCode(error) ?? '');
}

/** 要求の値か、 ほかの書き込みとの重なりが原因なら、 返す応答。 C++ 版の http/middleware.cpp と同じ表。 */
export function databaseRefusal(error: unknown): AppError | null {
  const code = databaseCode(error);
  if (!code) return null;
  if (UNIQUE.has(code)) return AppError.conflict('already_exists');
  if (code === '23503' || code === 'SQLITE_CONSTRAINT_FOREIGNKEY') return AppError.conflict('reference_conflict');
  if (code === '40001' || code === '40P01') return AppError.conflict('write_conflict');
  // 読めない値、 範囲を超えた数、 NUL などの使えない文字
  if (['22P02', '22003', '22021', '22P05'].includes(code)) return AppError.badRequest('invalid_value');
  return null;
}
