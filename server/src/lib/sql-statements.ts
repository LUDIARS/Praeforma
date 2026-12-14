// migration SQL を 1 文ずつに割る (scripts/migrate.ts が使う)。 純関数。
//
// 見出しコメントの直後に書かれた文が落ちないことが肝心。 「`--` で始まる断片を捨てる」だけだと
// `-- 見出し\nCREATE TABLE …;` の CREATE TABLE ごと消える (004 で全テーブルが無視された)。
// 落ちた DDL は後続文の 42P01 / 42710 として runner の skippable に吸われるので、
// 失敗が表に出ないまま migration が「適用済み」として記録されてしまう。

/** 行頭の空行と行コメントだけを剥がす。 SQL 本体が残らなければ空文字。 */
export function stripLeadingComments(chunk: string): string {
  const lines = chunk.split('\n');
  let i = 0;
  while (i < lines.length) {
    const line = lines[i]!.trim();
    if (line !== '' && !line.startsWith('--')) break;
    i++;
  }
  return lines.slice(i).join('\n').trim();
}

/**
 * 行末の `;` で分割し、 コメントだけの断片を除いた実行対象の文を返す。
 * 文字列 ('…')・引用識別子 ("…")・ドル引用 ($$…$$ / $tag$…$tag$)・コメントの中の `;` では割らない
 * (plpgsql の関数本体や DO ブロックを途中で切ると、 014 が新しい DB で必ず落ちる)。
 */
export function splitSqlStatements(sql: string): string[] {
  const chunks: string[] = [];
  let start = 0;
  let i = 0;
  const n = sql.length;
  const restOfLineIsBlank = (from: number): boolean => {
    for (let j = from; j < n && sql[j] !== '\n'; j++) if (!/\s/.test(sql[j]!)) return false;
    return true;
  };
  while (i < n) {
    const c = sql[i]!;
    if (c === '-' && sql[i + 1] === '-') {
      while (i < n && sql[i] !== '\n') i++;
    } else if (c === '/' && sql[i + 1] === '*') {
      const end = sql.indexOf('*/', i + 2);
      i = end < 0 ? n : end + 2;
    } else if (c === "'" || c === '"') {
      i++;
      while (i < n) {
        if (sql[i] === c) {
          if (sql[i + 1] === c) { i += 2; continue; } // '' / "" はエスケープ
          i++;
          break;
        }
        i++;
      }
    } else if (c === '$') {
      const tag = /^\$[A-Za-z_][A-Za-z0-9_]*\$|^\$\$/.exec(sql.slice(i))?.[0];
      if (tag) {
        const end = sql.indexOf(tag, i + tag.length);
        i = end < 0 ? n : end + tag.length;
      } else {
        i++;
      }
    } else if (c === ';' && restOfLineIsBlank(i + 1)) {
      chunks.push(sql.slice(start, i));
      i++;
      start = i;
    } else {
      i++;
    }
  }
  chunks.push(sql.slice(start));
  return chunks.map(stripLeadingComments).filter((s) => s.length > 0);
}
