import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:624c1300 */
import augurContract_84bafd07 from '../../contracts/notion-delivery.contract.ts'; /* augur-inject:contract-predicate:9b60d1c5 */
type CreatePlan = { kind: 'attach'; pageId: string } | { kind: 'hold' } | { kind: 'create' };

export function planNotionCreate(uncertain: boolean, matches: string[]): CreatePlan {
  const ids = [...new Set(matches)];
  if (ids.length === 1) return { kind: 'attach', pageId: ids[0]! };
  if (uncertain || ids.length > 1) return { kind: 'hold' };
  return { kind: 'create' };
}
// @ts-expect-error augur-inject
planNotionCreate = contract(planNotionCreate, { ...augurContract_84bafd07, contractId: 'C-18', mode: 'observe', sample: 1, where: 'server/src/lib/notion-delivery-plan.ts:3', rule: 'contract-wrap', id: '84bafd07' }); /* augur-inject:contract-wrap:84bafd07 */
