// 生成物。native/tools/gen-pg-schema.mjs で server/src/db/schema/*.ts から作る (手で直さない)
#include "pf/db/schema.hpp"

namespace pf::db {

namespace {
using K = ColumnKind;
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

}
