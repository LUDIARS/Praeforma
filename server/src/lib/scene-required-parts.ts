import { versionRows } from '../db/spec-version-store.ts';

// A spec belongs to this scene directly or through an actor placed in it.
export async function readRequiredParts(projectId: string, layoutId: string) {
  const rows = await versionRows(`
    SELECT DISTINCT o.id, o.label, o.placeholder_shape AS shape, s.code, s.title
    FROM specs s
    JOIN spec_targets part ON part.spec_id=s.id AND part.kind='object'
    JOIN objects o ON o.id=part.ref_id AND o.project_id=s.project_id AND o.deleted_at IS NULL
    WHERE s.project_id=? AND s.deleted_at IS NULL AND s.status!='obsolete' AND s.priority!='wont'
      AND EXISTS (SELECT 1 FROM spec_targets t WHERE t.spec_id=s.id AND
        ((t.kind='layout' AND t.ref_id=?) OR (t.kind='object' AND EXISTS
          (SELECT 1 FROM layout_objects p WHERE p.layout_id=? AND p.object_id=t.ref_id))))
    ORDER BY o.label, s.code`, [projectId, layoutId, layoutId]);
  return rows.map(row => ({ id: String(row.id), label: String(row.label), shape: String(row.shape),
    spec: String(row.code) + ' ' + String(row.title) }));
}
