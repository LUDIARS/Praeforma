import type { PlanningRequirement } from './planning-requirements.ts';
import { readPlanningRequirements } from './planning-requirements.ts';
import { versionBatch, versionRows } from '../db/spec-version-store.ts';
import { AppError } from './errors.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:39dd8685 */
import augurContract_48ab9b0b from '../../contracts/unity-scene-specs.contract.ts'; /* augur-inject:contract-predicate:e79791f5 */

export type ScenePendingFragment = { id: string; content: string; implementationState: string };

export function projectSceneRequirements(scopedSpecs: PlanningRequirement[], boundIds: string[], fragments: ScenePendingFragment[]) {
  const bound = new Set(boundIds);
  return { specs: scopedSpecs.filter((spec) => bound.has(spec.id)), fragments };
}
// @ts-expect-error augur-inject
projectSceneRequirements = contract(projectSceneRequirements, { ...augurContract_48ab9b0b, contractId: 'C-21', mode: 'observe', sample: 1, where: 'server/src/lib/unity-scene-specs.ts:8', rule: 'contract-wrap', id: '48ab9b0b' }); /* augur-inject:contract-wrap:48ab9b0b */

export async function readSceneRequirements(pid: string, guid: string, limit: number, offset: number) {
  const [links, specifications, pending] = await Promise.all([
    versionRows('SELECT spec_id,scene_path FROM unity_scene_specs WHERE project_id=? AND scene_guid=? ORDER BY spec_id', [pid, guid]),
    readPlanningRequirements(pid, guid),
    versionRows(`SELECT f.id,f.content,f.implementation_state FROM spec_fragments f WHERE f.project_id=?
      AND NOT EXISTS (SELECT 1 FROM spec_reconstruction_fragments r WHERE r.fragment_id=f.id)
      ORDER BY f.created_at DESC,f.id DESC LIMIT ? OFFSET ?`, [pid, limit + 1, offset]),
  ]);
  const fragments = pending.slice(0, limit).map((row) => ({
    id: String(row.id), content: String(row.content), implementationState: String(row.implementation_state),
  }));
  return {
    projectId: pid,
    sceneGuid: guid,
    bindings: links.map((row) => ({ specId: String(row.spec_id), scenePath: String(row.scene_path) })),
    ...projectSceneRequirements(specifications, links.map((row) => String(row.spec_id)), fragments),
    hasMore: pending.length > limit,
  };
}

export async function bindUnitySceneSpec(pid: string, guid: string, specId: string, path: string): Promise<void> {
  const [spec] = await versionRows('SELECT id FROM specs WHERE project_id=? AND id=? AND deleted_at IS NULL', [pid, specId]);
  if (!spec) throw AppError.notFound('spec_not_found');
  await versionBatch([{
    sql: `INSERT INTO unity_scene_specs(project_id,scene_guid,spec_id,scene_path)
      SELECT project_id,?,id,? FROM specs WHERE project_id=? AND id=? AND deleted_at IS NULL
      ON CONFLICT(project_id,scene_guid,spec_id) DO UPDATE SET scene_path=excluded.scene_path`,
    args: [guid, path, pid, specId], affected: 1,
  }]);
}

export async function unbindUnitySceneSpec(pid: string, guid: string, specId: string): Promise<void> {
  await versionBatch([{
    sql: 'DELETE FROM unity_scene_specs WHERE project_id=? AND scene_guid=? AND spec_id=?',
    args: [pid, guid, specId],
  }]);
}
