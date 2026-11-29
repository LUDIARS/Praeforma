import { parseStored, versionRows } from '../db/spec-version-store.ts';
import { observedLabel, parseSpecTerms, type Contract, type Measurement } from '../../../shared/spec-terms.ts';
import { versionLabel } from '../../../shared/spec-versioning.ts';
import { readSpecHead } from './reconstruction-material.ts';

export interface PlanningRequirement {
  id: string;
  code: string;
  title: string;
  description: string;
  version: number;
  projectVersion: string;
  status: string;
  acceptance: string[];
  measurements: string[];
  contracts: string[];
  implementation: string[];
}

function terms(fields: Array<[string, string]>): string {
  return fields.filter(([, value]) => value !== '').map(([label, value]) => `${label} ${value}`).join('\n');
}

function measurementText(item: Measurement): string {
  return terms([
    ['指標', item.metric], ['対象', item.subject], ['単位', item.unit], ['方法', item.method],
    ['期間', item.period], ['目標', item.target], ['実測', observedLabel(item)],
    ['観測日時', item.observed?.observedAt ?? ''], ['根拠', item.observed?.ref ?? ''],
  ]);
}

function contractText(item: Contract): string {
  const reward = [item.reward.content, item.reward.amount, item.reward.unit].filter((value) => value != null && value !== '').join(' ');
  return terms([
    ['契約', item.id], ['対象', item.subject], ['条件', item.condition], ['判定', item.judgement],
    ['報酬', reward], ['付与時点', item.grantTiming], ['例外', item.exceptions],
  ]);
}

async function implementationBySpec(pid: string): Promise<Map<string, string[]>> {
  const [logs, fragments] = await Promise.all([
    versionRows("SELECT payload FROM spec_version_logs WHERE project_id=? AND kind='reconstruction' ORDER BY revision", [pid]),
    versionRows(`SELECT f.id,f.implementation_state FROM spec_fragments f
      JOIN spec_reconstruction_fragments r ON r.fragment_id=f.id
      WHERE f.project_id=? AND r.disposition='integrated'`, [pid]),
  ]);
  const states = new Map(fragments.map((row) => [String(row.id), String(row.implementation_state)]));
  const provenance = new Map<string, Set<string>>();
  type Change = { id?: string; after?: { fragmentIds?: string[] } };
  for (const log of logs) {
    const payload = parseStored<{ changes?: Change[] }>(log.payload);
    for (const change of payload.changes ?? []) {
      if (!change.id) continue;
      const items = provenance.get(change.id) ?? new Set<string>();
      for (const id of change.after?.fragmentIds ?? []) if (states.has(id)) items.add(id);
      provenance.set(change.id, items);
    }
  }
  return new Map([...provenance].map(([id, sourceIds]) => [id, [...sourceIds].map((fid) => `${fid} ${states.get(fid)}`)]));
}

/** Read the same planning requirements for the two presentation surfaces. */
export async function readPlanningRequirements(pid: string, sceneGuid?: string): Promise<PlanningRequirement[]> {
  const scope = sceneGuid === undefined ? '' :
    ' AND EXISTS (SELECT 1 FROM unity_scene_specs b WHERE b.project_id=s.project_id AND b.scene_guid=? AND b.spec_id=s.id)';
  const args = sceneGuid === undefined ? [pid] : [pid, sceneGuid];
  const [specs, acceptance, implementation, head] = await Promise.all([
    versionRows(`SELECT s.id,s.code,s.title,s.description,s.version,s.status,s.measurements,s.contracts
      FROM specs s WHERE s.project_id=? AND s.deleted_at IS NULL${scope} ORDER BY s.code,s.id`, args),
    versionRows(`SELECT a.spec_id,a.text,a.level,a.expression,a.kind,a.enabled FROM spec_acceptance a
      JOIN specs s ON s.id=a.spec_id
      WHERE s.project_id=? AND s.deleted_at IS NULL${scope} ORDER BY a.ordinal,a.id`, args),
    implementationBySpec(pid),
    readSpecHead(pid),
  ]);
  const bySpec = new Map<string, string[]>();
  for (const criterion of acceptance) {
    const id = String(criterion.spec_id);
    const rows = bySpec.get(id) ?? [];
    const meta = [criterion.level, criterion.kind, criterion.enabled ? '' : '無効'].filter(Boolean).join(' / ');
    rows.push(`[${meta}] ${criterion.text}${criterion.expression ? '\n' + criterion.expression : ''}`);
    bySpec.set(id, rows);
  }
  return specs.map((row) => {
    const id = String(row.id);
    const { measurements, contracts } = parseSpecTerms(row.measurements, row.contracts);
    const states = implementation.get(id);
    return {
      id, code: String(row.code), title: String(row.title), description: String(row.description ?? ''),
      version: Number(row.version), projectVersion: versionLabel(head), status: String(row.status),
      acceptance: bySpec.get(id) ?? [], measurements: measurements.map(measurementText),
      contracts: contracts.map(contractText), implementation: states?.length ? states : ['unverified'],
    };
  });
}
