/** PF-LR-8: the `layout_applied` record of a revision task (which layout annotations reached their Pf scene). */
import type { LayoutAppliedEntry } from '../../../shared/live-review.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:5115d6d5 */
import augurContract_62d12e1d from '../../contracts/revision-layout-applied.contract.ts'; /* augur-inject:contract-predicate:6faca1ba */

const isEntry = (value: unknown): value is LayoutAppliedEntry => {
  const entry = value as Partial<LayoutAppliedEntry> | null;
  return !!entry && typeof entry.annotationId === 'string' && typeof entry.sceneRevision === 'number'
    && typeof entry.appliedAt === 'string' && typeof entry.appliedBy === 'string';
};

/** Parses the stored JSON text (or the jsonb-like value) and keeps only well-formed entries. */
export function parseLayoutApplied(value: unknown): LayoutAppliedEntry[] {
  let parsed: unknown = value;
  if (typeof value === 'string') {
    try { parsed = JSON.parse(value); } catch { return []; }
  }
  return Array.isArray(parsed) ? parsed.filter(isEntry) : [];
}

/** Appends `entry`, or returns null when the same annotation was already applied (409 revision_layout_already_applied). */
export function recordLayoutApplied(applied: readonly LayoutAppliedEntry[], entry: LayoutAppliedEntry): LayoutAppliedEntry[] | null {
  if (applied.some((item) => item.annotationId === entry.annotationId)) return null;
  return [...applied, entry];
}
// @ts-expect-error augur-inject
recordLayoutApplied = contract(recordLayoutApplied, { ...augurContract_62d12e1d, contractId: 'C-28', mode: 'observe', sample: 1, where: 'server/src/lib/revision-layout-applied.ts:20', rule: 'contract-wrap', id: '62d12e1d' }); /* augur-inject:contract-wrap:62d12e1d */
