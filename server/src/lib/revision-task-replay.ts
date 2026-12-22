import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:832efab1 */
import augurContract_543d5600 from '../../contracts/revision-task-replay.contract.ts'; /* augur-inject:contract-predicate:5c449123 */
/** PF-LR-1: decide how a resend of the same clientSubmissionId is answered. */
export interface StoredSubmission { payloadSha256: string; createdBy: string }

export function decideReplay(existing: StoredSubmission, digest: string, actor: string): 'replay' | 'conflict' {
  return existing.payloadSha256 === digest && existing.createdBy === actor ? 'replay' : 'conflict';
}
// @ts-expect-error augur-inject
decideReplay = contract(decideReplay, { ...augurContract_543d5600, contractId: 'C-26', mode: 'observe', sample: 1, where: 'server/src/lib/revision-task-replay.ts:4', rule: 'contract-wrap', id: '543d5600' }); /* augur-inject:contract-wrap:543d5600 */
