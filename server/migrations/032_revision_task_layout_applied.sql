-- Live review layout annotations applied to a Pf scene (spec/schema/spec-revision-tasks.md, spec/feature/live-review.md §6, PF-LR-8).
-- JSON text: [{ annotationId, sceneRevision, appliedAt, appliedBy }].
ALTER TABLE spec_revision_tasks ADD COLUMN IF NOT EXISTS layout_applied text NOT NULL DEFAULT '[]';
