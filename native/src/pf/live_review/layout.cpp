// Domain: live-review
#include "pf/live_review/layout.hpp"

#include <array>
#include <cmath>
#include <vector>

#include "lapilli/js_math.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/live_review/schema.hpp"
#include "pf/routes/scene_editor.hpp"
#include "pf/zod/zod.hpp"

namespace pf::live_review {

using lapilli::Json;

namespace {

//許容する縦横比の違い (LAYOUT_ASPECT_TOLERANCE)
constexpr double kAspectTolerance = 0.01;
//変形を表すキー (TRANSFORM_KEYS)。値が null でもキーがあれば変形つき
constexpr std::array<const char*, 7> kTransformKeys{ "rotation", "rotate", "scale", "scaleX", "scaleY", "skew", "transform" };

const Json* member(const Json* obj, const char* key) {
	if (!obj || !obj->is_object()) return nullptr;
	const auto it = obj->find(key);
	return it == obj->end() ? nullptr : &*it;
}

const std::string* string_member(const Json* obj, const char* key) {
	const Json* v = member(obj, key);
	return v && v->is_string() ? &v->get_ref<const std::string&>() : nullptr;
}

//JS の割り算に渡す数 (数でなければ NaN)
double number_member(const Json* obj, const char* key) {
	const Json* v = member(obj, key);
	return v && v->is_number() ? v->get<double>() : std::nan("");
}

//JS の真偽 (undefined・null・false・0・NaN・"" が偽)
bool truthy(const Json* v) {
	if (!v || v->is_null()) return false;
	if (v->is_boolean()) return v->get<bool>();
	if (v->is_number()) {
		const double n = v->get<double>();
		return n != 0 && !std::isnan(n);
	}
	if (v->is_string()) return !v->get_ref<const std::string&>().empty();
	return true;
}

bool transformed(const Json& element) {
	for (const char* key : kTransformKeys)
		if (element.is_object() && element.contains(key)) return true;
	return false;
}

LayoutLink not_linked() { return { false, "revision_layout_not_linked", nullptr, nullptr }; }

}

StoredScene to_stored_scene(const std::string& layout_id, Json payload, double revision) {
	payload["canvas"]["revision"] = revision;
	return { layout_id, revision, std::move(payload) };
}

LayoutLink find_layout_link(const Json& shot, const Json& item, const StoredScene* scene) {
	const Json* shot_scene = member(&shot, "scene");
	const std::string* layout_id = string_member(shot_scene, "layoutId");
	const std::string* frame_id = string_member(shot_scene, "frameId");
	if (!scene || !layout_id || layout_id->empty() || !frame_id || frame_id->empty() || scene->layout_id != *layout_id) return not_linked();
	const Json* canvas = member(&scene->document, "canvas");
	const Json* frames = member(canvas, "frames");
	const Json* elements = member(canvas, "elements");
	const Json* frame = nullptr;
	if (frames && frames->is_array())
		for (const Json& candidate : *frames) {
			const std::string* id = string_member(&candidate, "id");
			if (id && *id == *frame_id) {
				frame = &candidate;
				break;
			}
		}
	if (!frame) return not_linked();
	std::vector<const Json*> in_frame;
	if (elements && elements->is_array())
		for (const Json& element : *elements) {
			const std::string* f = string_member(&element, "frame_id");
			if (f && *f == *frame_id) in_frame.push_back(&element);
		}
	const Json* target = member(&item, "target");
	const std::string* target_id = string_member(target, "id");
	std::vector<const Json*> by_source;
	if (target_id)
		for (const Json* element : in_frame) {
			const std::string* source = string_member(member(element, "dynamic"), "source");
			if (source && *source == *target_id) by_source.push_back(element);
		}
	const Json* element = nullptr;
	if (by_source.size() == 1) {
		element = by_source[0];
	} else if (by_source.empty()) {
		const std::string* pf_id = string_member(member(target, "attrs"), "pfId");
		if (pf_id)
			for (const Json* candidate : in_frame) {
				const std::string* id = string_member(candidate, "id");
				if (id && *id == *pf_id) {
					element = candidate;
					break;
				}
			}
	}
	if (!element || transformed(*element)) return not_linked();
	const Json* viewport = member(&shot, "viewport");
	const double shot_aspect = number_member(viewport, "width") / number_member(viewport, "height");
	const double frame_aspect = number_member(frame, "width") / number_member(frame, "height");
	if (std::abs(shot_aspect / frame_aspect - 1) > kAspectTolerance) return { false, "revision_layout_aspect_mismatch", nullptr, nullptr };
	return { true, "", frame, element };
}

PlacedRect layout_target_rect(const Json& to_rect, const Json& frame) {
	const double max = limits::coord_max;
	const double width = number_member(&frame, "width");
	const double height = number_member(&frame, "height");
	const auto at = [&](std::size_t i) { return to_rect.at(i).get<double>(); };
	using lapilli::js_math::js_round;
	return { js_round((at(0) / max) * width), js_round((at(1) / max) * height), js_round((at(2) / max) * width), js_round((at(3) / max) * height) };
}

LayoutPlan plan_layout_apply(const Json& shot, const Json& item, const StoredScene* scene) {
	const LayoutLink link = find_layout_link(shot, item, scene);
	LayoutPlan plan;
	if (!link.ok) {
		plan.reason = link.reason;
		return plan;
	}
	const PlacedRect placed = layout_target_rect(item.at("toRect"), *link.frame);
	const Json element_id = link.element->at("id");
	const std::string frame_id = link.frame->at("id").get<std::string>();
	Json canvas = scene->document.at("canvas");
	canvas.erase("revision");
	Json elements = Json::array();
	for (Json element : canvas.at("elements")) {
		if (element.is_object() && element.contains("id") && element.at("id") == element_id) {
			element["x"] = placed.x;
			element["y"] = placed.y;
			element["width"] = placed.width;
			element["height"] = placed.height;
		}
		elements.push_back(std::move(element));
	}
	canvas["elements"] = std::move(elements);
	canvas["expected_revision"] = scene->revision;
	Json input = Json::object();
	input["canvas"] = std::move(canvas);
	if (const Json* sources = member(&scene->document, "sources")) input["sources"] = *sources;
	if (const Json* web = member(&scene->document, "web"); truthy(web)) input["web"] = *web;
	if (const Json* layers = member(&scene->document, "layers"); truthy(layers)) input["layers"] = *layers;
	const zod::Result parsed = zod::safe_parse(routes::scene_save_schema(), &input);
	if (!parsed.success()) {
		plan.reason = "invalid_scene";
		plan.detail = parsed.flatten();
		return plan;
	}
	Json document = *parsed.data;
	Json& saved = document["canvas"];
	const double expected = saved.at("expected_revision").get<double>();
	saved.erase("expected_revision");
	saved["revision"] = expected + 1;
	plan.ok = true;
	plan.document = std::move(document);
	plan.element_id = element_id.is_string() ? element_id.get<std::string>() : lapilli::json::stringify(element_id);
	plan.frame_id = frame_id;
	return plan;
}

Json parse_layout_applied(std::string_view text) {
	Json out = Json::array();
	const auto parsed = json::js_parse_body(text);
	if (!parsed || !parsed->is_array()) return out;
	for (const Json& entry : *parsed) {
		if (string_member(&entry, "annotationId") && member(&entry, "sceneRevision") && member(&entry, "sceneRevision")->is_number()
			&& string_member(&entry, "appliedAt") && string_member(&entry, "appliedBy"))
			out.push_back(entry);
	}
	return out;
}

std::optional<Json> record_layout_applied(const Json& applied, const Json& entry) {
	const std::string& id = entry.at("annotationId").get_ref<const std::string&>();
	for (const Json& item : applied)
		if (item.at("annotationId").get_ref<const std::string&>() == id) return std::nullopt;
	Json next = applied;
	next.push_back(entry);
	return next;
}

}
