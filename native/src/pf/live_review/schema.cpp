// Domain: live-review
#include "pf/live_review/schema.hpp"

#include <cmath>
#include <initializer_list>
#include <set>
#include <vector>

#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "pf/routes/scene_editor.hpp"
#include "pf/live_review/status.hpp"

namespace pf::live_review {

using lapilli::Json;

namespace {

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

//UUID_V4 = /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/i
bool uuid_v4(const std::string& s) {
	if (s.size() != 36) return false;
	for (std::size_t i = 0; i < s.size(); ++i) {
		const char c = s[i];
		if (i == 8 || i == 13 || i == 18 || i == 23) {
			if (c != '-') return false;
		} else if (!is_hex(c)) {
			return false;
		}
	}
	const char variant = s[19];
	return s[14] == '4' && (variant == '8' || variant == '9' || variant == 'a' || variant == 'b' || variant == 'A' || variant == 'B');
}

bool base64_char(char c) {
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/';
}

//BASE64 = /^[A-Za-z0-9+/]*={0,2}$/
bool base64_text(const std::string& s) {
	std::size_t i = 0;
	while (i < s.size() && base64_char(s[i])) ++i;
	std::size_t pad = 0;
	while (i < s.size() && s[i] == '=' && pad < 2) {
		++i;
		++pad;
	}
	return i == s.size();
}

//app.platform = /^[a-z0-9._-]{1,32}$/
bool platform_text(const std::string& s) {
	if (s.empty() || s.size() > 32) return false;
	for (const char c : s)
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return false;
	return true;
}

//FORBIDDEN_CONTROL = /[\u0000-\u0009\u000B-\u001F\u007F]/ (UTF-8 の多バイト文字はこの範囲のバイトを含まない)
bool has_forbidden_control(const std::string& s) {
	for (const char ch : s) {
		const auto c = static_cast<unsigned char>(ch);
		if ((c <= 0x1f && c != 0x0a) || c == 0x7f) return true;
	}
	return false;
}

double num(const Json& v) { return v.is_number() ? v.get<double>() : std::nan(""); }

//ctx の位置に path を足して問題を出す (superRefine の addIssue({ path }))
void add_at(zod::Context& ctx, std::initializer_list<Json> path, const char* message) {
	for (const Json& key : path) ctx.push(key);
	ctx.add(message);
	for (std::size_t i = 0; i < path.size(); ++i) ctx.pop();
}

//superRefine: shots / annotations の id の重複、shotId の参照、線の合計、配置の指摘、画像の合計
void check_submission(const Json& value, zod::Context& ctx) {
	std::set<std::string> shot_ids;
	const Json& shots = value.at("shots");
	for (std::size_t i = 0; i < shots.size(); ++i) {
		const std::string id = shots[i].at("id").get<std::string>();
		if (shot_ids.contains(id)) add_at(ctx, { Json("shots"), Json(i), Json("id") }, "duplicate_shot_id");
		shot_ids.insert(id);
	}
	std::set<std::string> annotation_ids;
	std::set<std::string> layout_targets;
	double strokes = 0;
	double points = 0;
	const Json& annotations = value.at("annotations");
	for (std::size_t i = 0; i < annotations.size(); ++i) {
		const Json& item = annotations[i];
		const std::string id = item.at("id").get<std::string>();
		if (annotation_ids.contains(id)) add_at(ctx, { Json("annotations"), Json(i), Json("id") }, "duplicate_annotation_id");
		annotation_ids.insert(id);
		if (!shot_ids.contains(item.at("shotId").get<std::string>())) add_at(ctx, { Json("annotations"), Json(i), Json("shotId") }, "unknown_shot_id");
		const std::string kind = item.at("kind").get<std::string>();
		if (kind == "pen") {
			strokes += static_cast<double>(item.at("strokes").size());
			for (const Json& line : item.at("strokes")) points += static_cast<double>(line.size()) / 2;
		}
		if (kind == "layout") {
			const Json& rect = item.at("rect");
			const Json& to = item.at("toRect");
			bool same = true;
			for (std::size_t k = 0; k < rect.size(); ++k)
				if (k >= to.size() || num(rect[k]) != num(to[k])) same = false;
			if (same) add_at(ctx, { Json("annotations"), Json(i), Json("toRect") }, "layout_not_moved");
			const Json& target = item.at("target");
			const auto target_id = target.find("id");
			if (target_id != target.end()) {
				const std::string tid = target_id->get<std::string>();
				if (layout_targets.contains(tid)) add_at(ctx, { Json("annotations"), Json(i), Json("target"), Json("id") }, "duplicate_layout_target");
				layout_targets.insert(tid);
			}
		}
	}
	if (strokes > limits::strokes_per_submission) add_at(ctx, { Json("annotations") }, "too_many_strokes");
	if (points > limits::points_per_submission) add_at(ctx, { Json("annotations") }, "too_many_points");
	double image_bytes = 0;
	for (const Json& shot : shots) {
		const auto image = shot.find("image");
		if (image != shot.end()) image_bytes += base64_decoded_length(image->at("dataBase64").get<std::string>());
	}
	if (image_bytes > limits::images_bytes_per_submission) add_at(ctx, { Json("shots") }, "images_too_large");
}

zod::SchemaPtr build_submission_schema() {
	using namespace zod;
	const auto coord = number()->int_()->min(0)->max(limits::coord_max);
	const auto local_id = string()->min(1)->max(64);
	const auto target_text = string()->max(limits::target_text_chars);
	const auto note = refine(string()->max(limits::note_chars),
		[](const Json& v) { return !has_forbidden_control(v.get<std::string>()); }, "note_control_character");
	const auto rect = refine(tuple({ coord, coord, coord, coord }), [](const Json& v) {
		const double x = num(v[0]), y = num(v[1]), w = num(v[2]), h = num(v[3]);
		return w > 0 && h > 0 && x + w <= limits::coord_max && y + h <= limits::coord_max;
	}, "rect_out_of_bounds");
	const auto stroke = refine(array(coord, limits::stroke_length_min, limits::stroke_length_max),
		[](const Json& v) { return v.size() % 2 == 0; }, "stroke_odd_length");
	const auto attrs = refine(optional(record(unknown())), [](const Json& v) {
		return lapilli::json::stringify(v).size() <= limits::target_attrs_bytes;
	}, "attrs_too_large");
	const auto target = object({
		{ "kind", enum_({ "ui", "actor", "object", "dom" }) },
		{ "id", optional(target_text) },
		{ "path", optional(target_text) },
		{ "label", optional(target_text) },
		{ "attrs", attrs },
	})->strict();
	const auto base64 = refine(
		refine(string()->min(4)->regex(base64_text),
			[](const Json& v) { return lapilli::text::js_length(v.get<std::string>()) % 4 == 0; }, "image_base64_length"),
		[](const Json& v) { return base64_decoded_length(v.get<std::string>()) <= limits::image_bytes; }, "image_too_large");
	const auto image = object({
		{ "contentType", enum_({ "image/jpeg", "image/png", "image/webp" }) },
		{ "dataBase64", base64 },
	})->strict();
	const auto shot = object({
		{ "id", local_id },
		{ "scene", optional(object({
			{ "layoutId", optional(string()->min(1)->max(64)) },
			{ "frameId", optional(string()->min(1)->max(128)) },
			{ "name", optional(string()->max(200)) },
		})->strict()) },
		{ "viewport", object({
			{ "width", number()->int_()->min(1)->max(32768) },
			{ "height", number()->int_()->min(1)->max(32768) },
			{ "scale", number()->positive()->max(16) },
		})->strict() },
		{ "frame", optional(number()->int_()->min(0)) },
		{ "worldTime", optional(number()->finite()->min(0)) },
		{ "paused", optional(boolean()) },
		{ "image", optional(image) },
	})->strict();
	const auto select = object({
		{ "id", local_id }, { "shotId", local_id }, { "kind", literal("select") }, { "note", note }, { "rect", rect },
		{ "target", optional(target) },
	})->strict();
	const auto pen = object({
		{ "id", local_id }, { "shotId", local_id }, { "kind", literal("pen") }, { "note", note },
		{ "strokes", array(stroke, 1, limits::strokes_per_annotation) },
	})->strict();
	const auto host_rect = tuple({ number()->finite(), number()->finite(), number()->finite(), number()->finite() });
	const auto layout = object({
		{ "id", local_id }, { "shotId", local_id }, { "kind", literal("layout") }, { "note", note }, { "target", target },
		{ "rect", rect }, { "toRect", rect },
		{ "host", optional(object({
			{ "unit", string()->min(1)->max(limits::host_unit_chars) }, { "from", host_rect }, { "to", host_rect },
		})->strict()) },
	})->strict();
	const auto annotation = discriminated_union("kind", { { "select", select }, { "pen", pen }, { "layout", layout } });
	return super_refine(object({
		{ "schema", literal(kSchema) },
		{ "clientSubmissionId", string()->regex(uuid_v4) },
		{ "createdAt", string()->regex(routes::zod_datetime_offset, "Invalid datetime") },
		{ "app", object({
			{ "name", string()->trim()->min(1)->max(128) },
			{ "build", optional(string()->max(128)) },
			{ "platform", string()->regex(platform_text) },
			{ "engine", enum_({ "ergo", "web", "unity", "other" }) },
		})->strict() },
		{ "shots", array(shot, 1, limits::shots) },
		{ "annotations", array(annotation, 1, limits::annotations) },
	})->strict(), check_submission);
}

}

double base64_decoded_length(std::string_view value) {
	const double padding = value.ends_with("==") ? 2 : value.ends_with("=") ? 1 : 0;
	return std::floor(static_cast<double>(lapilli::text::js_length(value)) * 3 / 4) - padding;
}

const zod::Schema& submission_schema() {
	static const zod::SchemaPtr schema = build_submission_schema();
	return *schema;
}

const zod::Schema& patch_schema() {
	using namespace zod;
	static const SchemaPtr schema = object({
		{ "expectedRevision", number()->int_()->positive() },
		{ "status", optional(enum_(status_names())) },
		{ "assignee", optional(nullable(string()->trim()->max(limits::assignee_chars))) },
		{ "resolutionNote", optional(string()->max(limits::resolution_note_chars)) },
		{ "externalRef", optional(nullable(string()->trim()->max(limits::external_ref_chars))) },
	})->strict();
	return *schema;
}

const zod::Schema& apply_request_schema() {
	using namespace zod;
	static const SchemaPtr schema = object({
		{ "expectedRevision", number()->int_()->positive() },
		{ "expectedSceneRevision", number()->int_()->min(0) },
	})->strict();
	return *schema;
}

}
