import { createHash } from 'node:crypto';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:da73e6dd */
import augurContract_fe8c7580 from '../../contracts/notion-import.contract.ts'; /* augur-inject:contract-predicate:2474dd5d */

type ExistingFragment = { id: string; content: string };
type FragmentDecision =
  | { kind: 'ignore' }
  | { kind: 'reuse'; fragmentId: string }
  | { kind: 'insert'; eventId: string; content: string; corrects: string | null };

export function classifyNotionFragment(
  page: { id: string; editedAt: string; isPf: boolean },
  content: string,
  previous: ExistingFragment | null,
  existing: string | null,
): FragmentDecision {
  if (page.isPf) return { kind: 'ignore' };
  if (existing !== null) return { kind: 'reuse', fragmentId: existing };
  if (!content.trim()) return { kind: 'ignore' };
  if (previous?.content === content) return { kind: 'reuse', fragmentId: previous.id };
  const hash = createHash('sha256').update(JSON.stringify([page.id, page.editedAt])).digest('hex');
  return { kind: 'insert', eventId: `notion:${hash}`, content, corrects: previous?.id ?? null };
}
// @ts-expect-error augur-inject
classifyNotionFragment = contract(classifyNotionFragment, { ...augurContract_fe8c7580, contractId: 'C-17', mode: 'observe', sample: 1, where: 'server/src/lib/notion-fragment-input.ts:9', rule: 'contract-wrap', id: 'fe8c7580' }); /* augur-inject:contract-wrap:fe8c7580 */
