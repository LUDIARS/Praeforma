// 外を待つ仕事の枠。 サービス全体で数え、 超えたら待たせずに 429 で断る (C++ 版の pf/http/wait_slots.hpp と同じ)。
import { AppError } from './errors.ts';

/** llm は claude の子プロセス (作り直しを含めて 1 つの要求が 1 つ)、 anatomia は要求 1 回。 */
const LIMITS = { llm: 4, anatomia: 16 } as const;
export type WaitKind = keyof typeof LIMITS;

const used: Record<WaitKind, number> = { llm: 0, anatomia: 0 };

/** 枠を 1 つ使って work を行う。 空きが無ければ `llm_busy` か `anatomia_busy`。 */
export async function withWaitSlot<T>(kind: WaitKind, work: () => Promise<T>): Promise<T> {
  if (used[kind] >= LIMITS[kind]) throw new AppError(`${kind}_busy`, 429);
  used[kind] += 1;
  try {
    return await work();
  } finally {
    used[kind] -= 1;
  }
}
