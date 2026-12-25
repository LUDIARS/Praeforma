// Domain: native-server
// 生成物。native/tools/gen-pg-schema.mjs で server/src/db/schema/*.ts から作る (手で直さない)
#include "pf/db/schema.hpp"

namespace pf::db {

namespace {
using K = ColumnKind;
}

const Table& cc_links() {
	static const Table t{ "cc_links", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "ccKind", "cc_kind", K::text },
		{ "ccId", "cc_id", K::text },
		{ "status", "status", K::text },
		{ "lastSyncedAt", "last_synced_at", K::timestamptz },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& scene_documents() {
	static const Table t{ "scene_documents", {
		{ "layoutId", "layout_id", K::text },
		{ "projectId", "project_id", K::text },
		{ "payload", "payload", K::jsonb },
		{ "revision", "revision", K::integer },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& projects() {
	static const Table t{ "projects", {
		{ "id", "id", K::text },
		{ "name", "name", K::text },
		{ "description", "description", K::text },
		{ "uxExperience", "ux_experience", K::text },
		{ "uxDesign", "ux_design", K::text },
		{ "uxGoal", "ux_goal", K::text },
		{ "uxStory", "ux_story", K::text },
		{ "uxEmotions", "ux_emotions", K::text },
		{ "uxCatchcopy", "ux_catchcopy", K::text },
		{ "uxCatchcopyOrigin", "ux_catchcopy_origin", K::text },
		{ "uxTarget", "ux_target", K::text },
		{ "uxGoalRevision", "ux_goal_revision", K::integer },
		{ "orgId", "org_id", K::text },
		{ "ownerUserId", "owner_user_id", K::text },
		{ "platforms", "platforms", K::jsonb },
		{ "defaultLayoutId", "default_layout_id", K::text },
		{ "anatomiaRepo", "anatomia_repo", K::text },
		{ "repoDataDir", "repo_data_dir", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "deletedAt", "deleted_at", K::timestamptz },
	} };
	return t;
}

const Table& project_members() {
	static const Table t{ "project_members", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "userId", "user_id", K::text },
		{ "role", "role", K::text },
		{ "displayName", "display_name", K::text },
		{ "joinedAt", "joined_at", K::timestamptz },
		{ "lastSeenAt", "last_seen_at", K::timestamptz },
	} };
	return t;
}

const Table& domains() {
	static const Table t{ "domains", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "name", "name", K::text },
		{ "description", "description", K::text },
		{ "definitionKind", "definition_kind", K::text },
		{ "definitionValue", "definition_value", K::text },
		{ "definitionSceneIds", "definition_scene_ids", K::jsonb },
		{ "definitionRevision", "definition_revision", K::integer },
		{ "color", "color", K::text },
		{ "icon", "icon", K::text },
		{ "parentId", "parent_id", K::text },
		{ "maxCount", "max_count", K::integer },
		{ "requiredAttrs", "required_attrs", K::jsonb },
		{ "anatomiaDomain", "anatomia_domain", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& objects() {
	static const Table t{ "objects", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "domainId", "domain_id", K::text },
		{ "label", "label", K::text },
		{ "description", "description", K::text },
		{ "placeholderShape", "placeholder_shape", K::text },
		{ "placeholderColor", "placeholder_color", K::text },
		{ "placeholderImageAssetId", "placeholder_image_asset_id", K::text },
		{ "parentObjectId", "parent_object_id", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "deletedAt", "deleted_at", K::timestamptz },
	} };
	return t;
}

const Table& object_attrs() {
	static const Table t{ "object_attrs", {
		{ "id", "id", K::bigint_number },
		{ "objectId", "object_id", K::text },
		{ "key", "key", K::text },
		{ "value", "value", K::jsonb },
		{ "inheritedFrom", "inherited_from", K::text },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& layouts() {
	static const Table t{ "layouts", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "name", "name", K::text },
		{ "description", "description", K::text },
		{ "kind", "kind", K::text },
		{ "isDefault", "is_default", K::boolean },
		{ "anatomiaSceneId", "anatomia_scene_id", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "deletedAt", "deleted_at", K::timestamptz },
	} };
	return t;
}

const Table& layout_objects() {
	static const Table t{ "layout_objects", {
		{ "id", "id", K::text },
		{ "layoutId", "layout_id", K::text },
		{ "objectId", "object_id", K::text },
		{ "position", "position", K::jsonb },
		{ "rotation", "rotation", K::jsonb },
		{ "scale", "scale", K::jsonb },
		{ "parentLayoutObjectId", "parent_layout_object_id", K::text },
		{ "lockTransform", "lock_transform", K::boolean },
		{ "ordinal", "ordinal", K::integer },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& cameras() {
	static const Table t{ "cameras", {
		{ "id", "id", K::text },
		{ "layoutId", "layout_id", K::text },
		{ "name", "name", K::text },
		{ "kind", "kind", K::text },
		{ "position", "position", K::jsonb },
		{ "target", "target", K::jsonb },
		{ "up", "up", K::jsonb },
		{ "fov", "fov", K::real },
		{ "orthoSize", "ortho_size", K::real },
		{ "near", "near", K::real },
		{ "far", "far", K::real },
		{ "isDefault", "is_default", K::boolean },
	} };
	return t;
}

const Table& transitions() {
	static const Table t{ "transitions", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "fromLayoutId", "from_layout_id", K::text },
		{ "sourceObjectId", "source_object_id", K::text },
		{ "toLayoutId", "to_layout_id", K::text },
		{ "trigger", "trigger", K::text },
		{ "condition", "condition", K::text },
		{ "label", "label", K::text },
		{ "ordinal", "ordinal", K::integer },
		{ "version", "version", K::integer },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& specs() {
	static const Table t{ "specs", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "code", "code", K::text },
		{ "title", "title", K::text },
		{ "description", "description", K::text },
		{ "priority", "priority", K::text },
		{ "category", "category", K::text },
		{ "preconditions", "preconditions", K::jsonb },
		{ "postconditions", "postconditions", K::jsonb },
		{ "measurements", "measurements", K::jsonb },
		{ "contracts", "contracts", K::jsonb },
		{ "status", "status", K::text },
		{ "version", "version", K::integer },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "deletedAt", "deleted_at", K::timestamptz },
	} };
	return t;
}

const Table& spec_targets() {
	static const Table t{ "spec_targets", {
		{ "id", "id", K::bigint_number },
		{ "specId", "spec_id", K::text },
		{ "kind", "kind", K::text },
		{ "refId", "ref_id", K::text },
	} };
	return t;
}

const Table& spec_acceptance() {
	static const Table t{ "spec_acceptance", {
		{ "id", "id", K::text },
		{ "specId", "spec_id", K::text },
		{ "ordinal", "ordinal", K::integer },
		{ "text", "text", K::text },
		{ "level", "level", K::text },
		{ "expression", "expression", K::text },
		{ "kind", "kind", K::text },
		{ "enabled", "enabled", K::boolean },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& project_constraints() {
	static const Table t{ "project_constraints", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "kind", "kind", K::text },
		{ "title", "title", K::text },
		{ "detail", "detail", K::text },
		{ "revision", "revision", K::integer },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& spec_fragments() {
	static const Table t{ "spec_fragments", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "content", "content", K::text },
		{ "source", "source", K::text },
		{ "sourceEventId", "source_event_id", K::text },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "implementationState", "implementation_state", K::text },
		{ "implementationEvidence", "implementation_evidence", K::text },
		{ "implementationUpdatedBy", "implementation_updated_by", K::text },
		{ "implementationUpdatedAt", "implementation_updated_at", K::timestamptz },
		{ "revision", "revision", K::integer },
	} };
	return t;
}

const Table& data_designs() {
	static const Table t{ "data_designs", {
		{ "projectId", "project_id", K::text },
		{ "definition", "definition", K::jsonb },
		{ "revision", "revision", K::integer },
		{ "updatedBy", "updated_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& project_visuals() {
	static const Table t{ "project_visuals", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "kind", "kind", K::text },
		{ "label", "label", K::text },
		{ "note", "note", K::text },
		{ "featured", "featured", K::boolean },
		{ "mimeType", "mime_type", K::text },
		{ "byteSize", "byte_size", K::integer },
		{ "digest", "digest", K::text },
		{ "dataUrl", "data_url", K::text },
		{ "revision", "revision", K::integer },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "deletedAt", "deleted_at", K::timestamptz },
	} };
	return t;
}

const Table& project_visual_meta() {
	static const Table t = [] {
		Table meta = project_visuals();
		std::erase_if(meta.columns, [](const auto& column) { return column.key == "dataUrl"; });
		return meta;
	}();
	return t;
}

const Table& ux_scenarios() {
	static const Table t{ "ux_scenarios", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "name", "name", K::text },
		{ "actor", "actor", K::text },
		{ "category", "category", K::text },
		{ "experience", "experience", K::text },
		{ "visualDirection", "visual_direction", K::text },
		{ "context", "context", K::text },
		{ "goal", "goal", K::text },
		{ "successOutcome", "success_outcome", K::text },
		{ "sourceProjectKey", "source_project_key", K::text },
		{ "sourceRefs", "source_refs", K::jsonb },
		{ "status", "status", K::text },
		{ "revision", "revision", K::integer },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& ux_use_cases() {
	static const Table t{ "ux_use_cases", {
		{ "id", "id", K::text },
		{ "scenarioId", "scenario_id", K::text },
		{ "title", "title", K::text },
		{ "userIntent", "user_intent", K::text },
		{ "trigger", "trigger", K::text },
		{ "preconditions", "preconditions", K::jsonb },
		{ "successOutcome", "success_outcome", K::text },
		{ "failureOutcomes", "failure_outcomes", K::jsonb },
		{ "interruptionRecovery", "interruption_recovery", K::text },
		{ "ordinal", "ordinal", K::integer },
		{ "revision", "revision", K::integer },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& ux_canvases() {
	static const Table t{ "ux_canvases", {
		{ "scenarioId", "scenario_id", K::text },
		{ "revision", "revision", K::integer },
		{ "frames", "frames", K::jsonb },
		{ "elements", "elements", K::jsonb },
		{ "transitions", "transitions", K::jsonb },
		{ "appliedImageAnalysisIds", "applied_image_analysis_ids", K::jsonb },
		{ "updatedBy", "updated_by", K::text },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& ux_analysis_runs() {
	static const Table t{ "ux_analysis_runs", {
		{ "id", "id", K::text },
		{ "scenarioId", "scenario_id", K::text },
		{ "scenarioRevision", "scenario_revision", K::integer },
		{ "useCaseIds", "use_case_ids", K::jsonb },
		{ "useCaseRevisions", "use_case_revisions", K::jsonb },
		{ "note", "note", K::text },
		{ "visibility", "visibility", K::text },
		{ "status", "status", K::text },
		{ "anatomiaSourceRevision", "anatomia_source_revision", K::text },
		{ "geniusQuery", "genius_query", K::jsonb },
		{ "errorCode", "error_code", K::text },
		{ "requestedBy", "requested_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "completedAt", "completed_at", K::timestamptz },
	} };
	return t;
}

const Table& ux_boundary_proposals() {
	static const Table t{ "ux_boundary_proposals", {
		{ "id", "id", K::text },
		{ "analysisId", "analysis_id", K::text },
		{ "scenarioId", "scenario_id", K::text },
		{ "useCaseIds", "use_case_ids", K::jsonb },
		{ "name", "name", K::text },
		{ "purpose", "purpose", K::text },
		{ "classification", "classification", K::text },
		{ "responsibilities", "responsibilities", K::jsonb },
		{ "businessRules", "business_rules", K::jsonb },
		{ "inScope", "in_scope", K::jsonb },
		{ "outOfScope", "out_of_scope", K::jsonb },
		{ "collaborations", "collaborations", K::jsonb },
		{ "assumptions", "assumptions", K::jsonb },
		{ "unresolvedQuestions", "unresolved_questions", K::jsonb },
		{ "alternatives", "alternatives", K::jsonb },
		{ "confidence", "confidence", K::integer },
		{ "rationale", "rationale", K::text },
		{ "existingDomainRefs", "existing_domain_refs", K::jsonb },
		{ "geniusAssessments", "genius_assessments", K::jsonb },
		{ "humanQuestions", "human_questions", K::jsonb },
		{ "status", "status", K::text },
		{ "revision", "revision", K::integer },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& ux_boundary_decisions() {
	static const Table t{ "ux_boundary_decisions", {
		{ "id", "id", K::text },
		{ "scenarioId", "scenario_id", K::text },
		{ "proposalId", "proposal_id", K::text },
		{ "action", "action", K::text },
		{ "proposalRevision", "proposal_revision", K::integer },
		{ "rationale", "rationale", K::text },
		{ "resultBoundaries", "result_boundaries", K::jsonb },
		{ "decidedBy", "decided_by", K::text },
		{ "geniusPublishStatus", "genius_publish_status", K::text },
		{ "geniusCardId", "genius_card_id", K::text },
		{ "geniusError", "genius_error", K::text },
		{ "createdAt", "created_at", K::timestamptz },
	} };
	return t;
}

const Table& ux_evidence() {
	static const Table t{ "ux_evidence", {
		{ "id", "id", K::text },
		{ "scenarioId", "scenario_id", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "kind", "kind", K::text },
		{ "sourceProjectKey", "source_project_key", K::text },
		{ "sourceRevision", "source_revision", K::text },
		{ "sourceRef", "source_ref", K::text },
		{ "status", "status", K::text },
		{ "scenarioRevision", "scenario_revision", K::integer },
		{ "useCaseRevision", "use_case_revision", K::integer },
		{ "canvasRevision", "canvas_revision", K::integer },
		{ "payload", "payload", K::jsonb },
		{ "recordedBy", "recorded_by", K::text },
		{ "recordedAt", "recorded_at", K::timestamptz },
	} };
	return t;
}

const Table& ux_image_analyses() {
	static const Table t{ "ux_image_analyses", {
		{ "id", "id", K::text },
		{ "scenarioId", "scenario_id", K::text },
		{ "baseCanvasRevision", "base_canvas_revision", K::integer },
		{ "imageFingerprint", "image_fingerprint", K::text },
		{ "status", "status", K::text },
		{ "candidates", "candidates", K::jsonb },
		{ "errorCode", "error_code", K::text },
		{ "requestedBy", "requested_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "completedAt", "completed_at", K::timestamptz },
	} };
	return t;
}

const Table& feature_manuals() {
	static const Table t{ "feature_manuals", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "payload", "payload", K::jsonb },
		{ "revision", "revision", K::integer },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& acceptance_runs() {
	static const Table t{ "acceptance_runs", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "layoutId", "layout_id", K::text },
		{ "platform", "platform", K::text },
		{ "trigger", "trigger", K::text },
		{ "seed", "seed", K::text },
		{ "startedAt", "started_at", K::timestamptz },
		{ "finishedAt", "finished_at", K::timestamptz },
		{ "status", "status", K::text },
		{ "summary", "summary", K::jsonb },
		{ "triggeredBy", "triggered_by", K::text },
	} };
	return t;
}

const Table& acceptance_results() {
	static const Table t{ "acceptance_results", {
		{ "id", "id", K::bigint_number },
		{ "runId", "run_id", K::text },
		{ "acceptanceId", "acceptance_id", K::text },
		{ "status", "status", K::text },
		{ "observed", "observed", K::jsonb },
		{ "errorMessage", "error_message", K::text },
		{ "logExcerpt", "log_excerpt", K::text },
		{ "startedAt", "started_at", K::timestamptz },
		{ "durationMs", "duration_ms", K::integer },
	} };
	return t;
}

const Table& spec_revision_tasks() {
	static const Table t{ "spec_revision_tasks", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "source", "source", K::text },
		{ "sourceEventId", "source_event_id", K::text },
		{ "title", "title", K::text },
		{ "status", "status", K::text },
		{ "layoutId", "layout_id", K::text },
		{ "app", "app", K::text },
		{ "payload", "payload", K::text },
		{ "payloadSha256", "payload_sha256", K::text },
		{ "annotationCount", "annotation_count", K::integer },
		{ "assignee", "assignee", K::text },
		{ "resolutionNote", "resolution_note", K::text },
		{ "externalRef", "external_ref", K::text },
		{ "fragmentId", "fragment_id", K::text },
		{ "revision", "revision", K::integer },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::text },
		{ "updatedBy", "updated_by", K::text },
		{ "updatedAt", "updated_at", K::text },
		{ "resolvedAt", "resolved_at", K::text },
		{ "layoutApplied", "layout_applied", K::text },
	} };
	return t;
}

const Table& spec_revision_task_images() {
	static const Table t{ "spec_revision_task_images", {
		{ "taskId", "task_id", K::text },
		{ "shotId", "shot_id", K::text },
		{ "contentType", "content_type", K::text },
		{ "dataBase64", "data_base64", K::text },
		{ "byteLength", "byte_length", K::integer },
		{ "deletedAt", "deleted_at", K::text },
	} };
	return t;
}

const Table& concept_sheets() {
	static const Table t{ "concept_sheets", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "payload", "payload", K::jsonb },
		{ "revision", "revision", K::integer },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "autoUpdate", "auto_update", K::boolean },
		{ "latestRv", "latest_rv", K::integer },
	} };
	return t;
}

const Table& concept_sheet_versions() {
	static const Table t{ "concept_sheet_versions", {
		{ "sheetId", "sheet_id", K::text },
		{ "rv", "rv", K::integer },
		{ "projectId", "project_id", K::text },
		{ "payload", "payload", K::jsonb },
		{ "visualRefs", "visual_refs", K::jsonb },
		{ "kind", "kind", K::text },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
	} };
	return t;
}

const Table& code_graph_nodes() {
	static const Table t{ "code_graph_nodes", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "nodeKey", "node_key", K::text },
		{ "label", "label", K::text },
		{ "nodeType", "node_type", K::text },
		{ "anatomiaRef", "anatomia_ref", K::jsonb },
		{ "source", "source", K::text },
		{ "status", "status", K::text },
		{ "meta", "meta", K::jsonb },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& code_graph_edges() {
	static const Table t{ "code_graph_edges", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "fromNode", "from_node", K::text },
		{ "toNode", "to_node", K::text },
		{ "relation", "relation", K::text },
		{ "source", "source", K::text },
		{ "meta", "meta", K::jsonb },
		{ "createdAt", "created_at", K::timestamptz },
	} };
	return t;
}

const Table& code_graph_runs() {
	static const Table t{ "code_graph_runs", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "query", "query", K::text },
		{ "status", "status", K::text },
		{ "nodeCount", "node_count", K::integer },
		{ "edgeCount", "edge_count", K::integer },
		{ "summary", "summary", K::text },
		{ "raw", "raw", K::jsonb },
		{ "requestedBy", "requested_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
	} };
	return t;
}

const Table& spec_conversations() {
	static const Table t{ "spec_conversations", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "title", "title", K::text },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& spec_messages() {
	static const Table t{ "spec_messages", {
		{ "id", "id", K::text },
		{ "conversationId", "conversation_id", K::text },
		{ "role", "role", K::text },
		{ "content", "content", K::text },
		{ "proposals", "proposals", K::jsonb },
		{ "applied", "applied", K::boolean },
		{ "createdAt", "created_at", K::timestamptz },
	} };
	return t;
}

const Table& edit_sessions() {
	static const Table t{ "edit_sessions", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "userId", "user_id", K::text },
		{ "clientKind", "client_kind", K::text },
		{ "cursor", "cursor", K::jsonb },
		{ "connectedAt", "connected_at", K::timestamptz },
		{ "lastHeartbeatAt", "last_heartbeat_at", K::timestamptz },
		{ "disconnectedAt", "disconnected_at", K::timestamptz },
	} };
	return t;
}

const Table& edit_ops() {
	static const Table t{ "edit_ops", {
		{ "id", "id", K::bigint_number },
		{ "projectId", "project_id", K::text },
		{ "sessionId", "session_id", K::text },
		{ "userId", "user_id", K::text },
		{ "op", "op", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "payload", "payload", K::jsonb },
		{ "prevVersion", "prev_version", K::integer },
		{ "createdAt", "created_at", K::timestamptz },
	} };
	return t;
}

const Table& audit_log() {
	static const Table t{ "audit_log", {
		{ "id", "id", K::bigint_number },
		{ "projectId", "project_id", K::text },
		{ "actorUserId", "actor_user_id", K::text },
		{ "actorDisplayName", "actor_display_name", K::text },
		{ "action", "action", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "meta", "meta", K::jsonb },
		{ "ip", "ip", K::text },
		{ "userAgent", "user_agent", K::text },
		{ "createdAt", "created_at", K::timestamptz },
	} };
	return t;
}

const Table& assets() {
	static const Table t{ "assets", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "name", "name", K::text },
		{ "kind", "kind", K::text },
		{ "mimeType", "mime_type", K::text },
		{ "storageUrl", "storage_url", K::text },
		{ "sizeBytes", "size_bytes", K::bigint_number },
		{ "checksumSha256", "checksum_sha256", K::text },
		{ "meta", "meta", K::jsonb },
		{ "uploadedBy", "uploaded_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "deletedAt", "deleted_at", K::timestamptz },
	} };
	return t;
}

const Table& object_assets() {
	static const Table t{ "object_assets", {
		{ "id", "id", K::bigint_number },
		{ "objectId", "object_id", K::text },
		{ "platform", "platform", K::text },
		{ "assetId", "asset_id", K::text },
		{ "transformOverride", "transform_override", K::jsonb },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& object_feedback() {
	static const Table t{ "object_feedback", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "layoutId", "layout_id", K::text },
		{ "objectId", "object_id", K::text },
		{ "layoutObjectId", "layout_object_id", K::text },
		{ "scenePath", "scene_path", K::text },
		{ "worldPosition", "world_position", K::jsonb },
		{ "screenPosition", "screen_position", K::jsonb },
		{ "title", "title", K::text },
		{ "body", "body", K::text },
		{ "priority", "priority", K::text },
		{ "category", "category", K::text },
		{ "state", "state", K::text },
		{ "labels", "labels", K::jsonb },
		{ "assigneeUserId", "assignee_user_id", K::text },
		{ "githubIssueNumber", "github_issue_number", K::text },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
		{ "resolvedAt", "resolved_at", K::timestamptz },
	} };
	return t;
}

const Table& feedback_comments() {
	static const Table t{ "feedback_comments", {
		{ "id", "id", K::text },
		{ "feedbackId", "feedback_id", K::text },
		{ "userId", "user_id", K::text },
		{ "displayName", "display_name", K::text },
		{ "body", "body", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

const Table& external_references() {
	static const Table t{ "external_references", {
		{ "id", "id", K::text },
		{ "projectId", "project_id", K::text },
		{ "targetKind", "target_kind", K::text },
		{ "targetId", "target_id", K::text },
		{ "kind", "kind", K::text },
		{ "url", "url", K::text },
		{ "title", "title", K::text },
		{ "description", "description", K::text },
		{ "displayMode", "display_mode", K::text },
		{ "ordinal", "ordinal", K::integer },
		{ "createdBy", "created_by", K::text },
		{ "createdAt", "created_at", K::timestamptz },
		{ "updatedAt", "updated_at", K::timestamptz },
	} };
	return t;
}

}
