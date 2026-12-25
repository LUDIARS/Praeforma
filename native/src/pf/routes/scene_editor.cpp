// Domain: scene-editing
#include "pf/routes/generation.hpp"
#include "pf/routes/generation_prompts.hpp"
#include "pf/routes/scene_editor.hpp"
#include "pf/routes/ux_design.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/routes/project_rows.hpp"
#include "pf/routes/image_data.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "lapilli/text.hpp"
#include "pf/text/js_space.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <set>

namespace pf::routes {
using namespace pf::http;
using namespace pf::db;
using lapilli::Json;
using portus::Reply;
using portus::RequestContext;

namespace {
std::string kind(const std::string& shape) {
	if (shape == "button" || shape == "linked-button" || shape == "draft-button" || shape == "toggle")
		return "button";
	if (shape == "text" || shape == "input" || shape == "image")
		return shape;
	return shape == "listbox" ? "list" : "box";
}

std::string title(const std::string& s, int length, const char* fallback) {
	auto trimmed = lapilli::text::js_slice(lapilli::text::js_trim(s), 0, length);
	return trimmed.empty() ? fallback : trimmed;
}

double coordinate(const Json& vec, unsigned index, bool size) {
	if (!vec.is_array() || index >= vec.size() || vec.at(index).is_null())
		return size ? 80 : 0;
	const auto& v = vec.at(index);
	double n = v.is_number() ? v.get<double>() : 0;
	if (size)
		n = std::abs(n * 80);
	if (!std::isfinite(n))
		return size ? 1 : 0;
	return std::clamp(n, size ? 1.0 : -100000.0, 100000.0);
}

Json parts(Connection& db, const std::string& pid, const std::string& lid) {
	auto stmt = db.prepare(R"SQL(
    SELECT DISTINCT o.id, o.label, o.placeholder_shape AS shape, s.code, s.title
    FROM specs s
    JOIN spec_targets part ON part.spec_id=s.id AND part.kind='object'
    JOIN objects o ON o.id=part.ref_id AND o.project_id=s.project_id AND o.deleted_at IS NULL
    WHERE s.project_id=? AND s.deleted_at IS NULL AND s.status!='obsolete' AND s.priority!='wont'
      AND EXISTS (SELECT 1 FROM spec_targets t WHERE t.spec_id=s.id AND
        ((t.kind='layout' AND t.ref_id=?) OR (t.kind='object' AND EXISTS
          (SELECT 1 FROM layout_objects p WHERE p.layout_id=? AND p.object_id=t.ref_id))))
    ORDER BY o.label, s.code)SQL");
	stmt.bind_all(pid, lid, lid);
	auto out = Json::array();
	stmt.for_each([&](const Row& r) {
		out.push_back(Json{{"id", std::string(r.text(0))},
						   {"label", std::string(r.text(1))},
						   {"shape", std::string(r.text(2))},
						   {"spec", std::string(r.text(3)) + " " + std::string(r.text(4))}});
	});
	return out;
}

std::string string_or_empty(const Json& v) {
	return v.is_string() ? v.get<std::string>() : "";
}

Json suggest(const AppContext& app, db::Pool::Lease lease, const std::string& pid, const std::string& lid) {
	using namespace zod;
	auto stmt = lease->prepare(R"SQL(SELECT s.id,s.code,s.title,s.description FROM specs s
    WHERE s.project_id=? AND s.deleted_at IS NULL AND s.status!='obsolete' AND s.priority!='wont'
    AND EXISTS (SELECT 1 FROM spec_targets t WHERE t.spec_id=s.id AND ((t.kind='layout' AND t.ref_id=?)
      OR (t.kind='object' AND EXISTS (SELECT 1 FROM layout_objects p WHERE p.layout_id=? AND p.object_id=t.ref_id))))
    ORDER BY s.code)SQL");
	stmt.bind_all(pid, lid, lid);
	auto rows = Json::array(), out = Json::array();
	stmt.for_each([&](const Row& r) {
		rows.push_back(Json{{"id", std::string(r.text(0))},
							{"code", std::string(r.text(1))},
							{"title", std::string(r.text(2))},
							{"description", r.is_null(3) ? Json() : Json(std::string(r.text(3)))}});
	});
	lease.give_back();
	if (rows.empty())
		return out;
	auto material = lapilli::json::stringify(rows);
	if (lapilli::text::js_length(material) > 120000)
		throw AppError::bad_request("scene_specs_too_large");
	const LlmSlot slot;
	auto response = generation::extract(generation::run(slot, generation::Mode::parts, prompts::parts + material, app));
	auto part = object({{"specId", string()},
						{"label", string()->trim()->min(1)->max(200)},
						{"shape", enum_({"text", "image", "button", "input", "listbox", "box"})},
						{"evidence", string()->trim()->min(1)->max(300)}});
	auto parsed = safe_parse(*object({{"parts", array(part, std::nullopt, 100)}}), &response);
	if (!parsed.success())
		throw AppError("invalid_part_suggestions", 502);
	for (const auto& item : parsed.data->at("parts")) {
		auto evidence = item.at("evidence").get<std::string>();
		for (const auto& row : rows)
			if (row.at("id") == item.at("specId") &&
				(string_or_empty(row.at("title")).find(evidence) != std::string::npos ||
				 string_or_empty(row.at("description")).find(evidence) != std::string::npos)) {
				auto label = item.at("label").get<std::string>();
				out.push_back(Json{{"id", "suggested-" + generation::digest(label)},
								   {"label", label},
								   {"shape", item.at("shape")},
								   {"spec", string_or_empty(row.at("code")) + "「" + evidence + "」"}});
				break;
			}
	}
	return out;
}

void check_tree(const Json& list, zod::Context& ctx, bool web) {
	std::map<std::string, const Json*> nodes;
	for (const auto& n : list)
		nodes[n.at("id").get<std::string>()] = &n;
	if (nodes.size() != list.size())
		ctx.add(web ? "duplicate_dom_id" : "duplicate_node_id");
	for (const auto& n : list) {
		auto parent = string_or_empty(n.at("parentId"));
		if (!web && !parent.empty() && !nodes.contains(parent))
			ctx.add("unknown_parent");
		std::set<std::string> seen{n.at("id").get<std::string>()};
		while (!parent.empty()) {
			const auto* ancestor = nodes.contains(parent) ? nodes.at(parent) : nullptr;
			if (web && (!ancestor || seen.size() > 32 ||
						has_role({"input", "br", "hr", "text"}, ancestor->at("tag").get<std::string>()))) {
				ctx.add("invalid_dom_tree");
				break;
			}
			if (!seen.insert(parent).second) {
				ctx.add(web ? "invalid_dom_tree" : "node_cycle");
				break;
			}
			if (!ancestor)
				break;
			parent = string_or_empty(ancestor->at("parentId"));
		}
		if (!web)
			continue;
		if (has_role({"input", "br", "hr"}, n.at("tag").get<std::string>()) && n.at("text") != "")
			ctx.add("void_element_text");
		if (n.at("tag") == "text" && (!n.at("classes").empty() || !n.at("attributes").empty()))
			ctx.add("text_node_attributes");
	}
}

bool css_safe(const std::string& s) {
	if (s.find_first_of(";{}<>\\@") != std::string::npos || s.find("/*") != std::string::npos)
		return false;
	auto units = lapilli::text::to_utf16(s);
	std::size_t end = 0;
	for (std::size_t i = 0; i < units.size(); ++i) {
		auto& c = units[i];
		if (c == u'(') {
			const auto prefix = std::u16string_view(units).substr(0, end);
			if (prefix.ends_with(u"url") || prefix.ends_with(u"expression"))
				return false;
		}
		if (c >= u'A' && c <= u'Z')
			c += 32;
		if (!text::is_js_space(c))
			end = i + 1;
	}
	return true;
}

zod::SchemaPtr web_schema() {
	using namespace zod;
	const auto id = string()->min(1)->max(120);
	const auto css_class = string()
							   ->regex([](const std::string& s) {
								   const std::string letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_";
								   return !s.empty() && letters.find(s[0]) != std::string::npos &&
										  s.find_first_not_of(letters + "0123456789-") == std::string::npos;
							   })
							   ->max(100);
	const auto attributes = object({{"title", optional(string()->max(500))},
									{"aria-label", optional(string()->max(500))},
									{"placeholder", optional(string()->max(500))},
									{"value", optional(string()->max(1000))},
									{"type", optional(enum_({"text", "number", "checkbox", "radio", "button"}))}})
								->strict();
	const auto node = object({{"id", id},
							  {"parentId", nullable(id)},
							  {"tag", enum_({"div",	   "section", "main",  "header", "footer", "nav", "article", "aside",
											 "p",	   "span",	  "h1",	   "h2",	 "h3",	   "ul",  "ol",		 "li",
											 "button", "input",	  "label", "strong", "em",	   "br",  "hr",		 "text"})},
							  {"text", string()->max(4000)},
							  {"classes", array(css_class, std::nullopt, 30)},
							  {"attributes", attributes}})
						  ->strict();
	const auto style =
		object({{"className", css_class},
				{"device", enum_({"all", "desktop", "mobile"})},
				{"declarations", record(string()->trim()->min(1)->max(300)->regex(css_safe, "unsafe_css_value"),
										enum_({"display",
											   "position",
											   "top",
											   "right",
											   "bottom",
											   "left",
											   "width",
											   "height",
											   "min-width",
											   "max-width",
											   "min-height",
											   "max-height",
											   "margin",
											   "margin-top",
											   "margin-right",
											   "margin-bottom",
											   "margin-left",
											   "padding",
											   "padding-top",
											   "padding-right",
											   "padding-bottom",
											   "padding-left",
											   "gap",
											   "row-gap",
											   "column-gap",
											   "flex",
											   "flex-direction",
											   "flex-wrap",
											   "align-items",
											   "justify-content",
											   "grid-template-columns",
											   "grid-template-rows",
											   "grid-column",
											   "grid-row",
											   "order",
											   "color",
											   "background-color",
											   "border",
											   "border-color",
											   "border-width",
											   "border-style",
											   "border-radius",
											   "font-size",
											   "font-weight",
											   "font-family",
											   "line-height",
											   "letter-spacing",
											   "text-align",
											   "text-decoration",
											   "white-space",
											   "overflow",
											   "overflow-x",
											   "overflow-y",
											   "box-sizing",
											   "box-shadow",
											   "opacity",
											   "cursor",
											   "translate"}))}})
			->strict();
	const auto variant = object({{"frameId", id}, {"nodes", array(node, std::nullopt, 500)}})->strict();
	return super_refine(object({{"version", literal(1)},
								{"variants", array(variant, std::nullopt, 200)},
								{"styles", array(style, std::nullopt, 200)}})
							->strict(),
						[](const Json& web, Context& ctx) {
							std::set<std::string> frames, styles;
							for (const auto& v : web.at("variants"))
								frames.insert(v.at("frameId").get<std::string>());
							for (const auto& s : web.at("styles"))
								styles.insert(s.at("device").get<std::string>() + ":" + s.at("className").get<std::string>());
							if (frames.size() != web.at("variants").size())
								ctx.add("duplicate_web_frame");
							if (styles.size() != web.at("styles").size())
								ctx.add("duplicate_css_class");
							for (const auto& v : web.at("variants"))
								check_tree(v.at("nodes"), ctx, true);
						});
}

// z.string().datetime({ offset: true })。秒は省略可、日付は閏年も調べる。
bool timestamp(const std::string& s) {
	std::size_t i = 0;
	const auto digits = [&](int count) {
		int n = 0;
		while (count--) {
			if (i >= s.size() || s[i] < '0' || s[i] > '9')
				return -1;
			n = 10 * n + s[i++] - '0';
		}
		return n;
	};
	const auto take = [&](char c) {
		if (i >= s.size() || s[i] != c)
			return false;
		++i;
		return true;
	};
	const int year = digits(4);
	if (year < 0 || !take('-'))
		return false;
	const int month = digits(2);
	if (month < 1 || !take('-'))
		return false;
	const int day = digits(2);
	if (day < 1 ||
		!std::chrono::year_month_day(std::chrono::year(year), std::chrono::month(month), std::chrono::day(day)).ok() ||
		!take('T'))
		return false;
	const int hour = digits(2);
	if (hour < 0 || hour > 23 || !take(':'))
		return false;
	const int minute = digits(2);
	if (minute < 0 || minute > 59)
		return false;
	if (take(':')) {
		const int sec = digits(2);
		if (sec < 0 || sec > 59)
			return false;
		if (take('.')) {
			if (digits(1) < 0)
				return false;
			while (digits(1) >= 0) {
			}
		}
	}
	if (take('Z'))
		return i == s.size();
	if ((!take('+') && !take('-')) || digits(2) < 0)
		return false;
	take(':');
	return digits(2) >= 0 && i == s.size();
}

void scene_issues(const Json& data, zod::Context& ctx) {
	std::set<std::string> frames, sources, ids, targets;
	for (const auto& f : data.at("canvas").at("frames"))
		frames.insert(f.at("id").get<std::string>());
	if (data.contains("web")) {
		for (const auto& v : data.at("web").at("variants")) {
			if (!frames.contains(v.at("frameId").get<std::string>())) {
				ctx.add("unknown_web_frame");
				break;
			}
		}
	}
	for (const auto& s : data.at("sources")) {
		if (!sources.insert(s.at("id").get<std::string>()).second || !frames.contains(s.at("frameId").get<std::string>())) {
			ctx.add("invalid_source_reference");
			break;
		}
	}
	if (!data.contains("layers"))
		return;
	std::map<std::string, int> count;
	for (const auto& l : data.at("layers")) {
		const auto id = l.at("id").get<std::string>(), frame = l.at("frameId").get<std::string>();
		if (!ids.insert(id).second)
			ctx.add("duplicate_scene_layer:" + id);
		if (!frames.contains(frame))
			ctx.add("unknown_scene_layer_frame:" + id);
		const auto key = lapilli::json::stringify(Json::array({frame, l.at("layoutId"), l.at("layoutFrameId")}));
		if (!targets.insert(key).second)
			ctx.add("duplicate_scene_layer_target:" + id);
		if (++count[frame] == 21)
			ctx.add("too_many_scene_layers:" + frame);
	}
}

zod::SchemaPtr runtime_schema() {
	using namespace zod;
	static const auto schema = [] {
		const auto id = string()->trim()->min(1)->max(120);
		const auto size = number()->finite()->positive()->max(100000);
		const auto pos = number()->finite()->min(0)->max(100000);
		const auto node = object({{"id", id},
								  {"parentId", nullable(id)},
								  {"label", string()->trim()->min(1)->max(300)},
								  {"kind", enum_({"box", "text", "button", "input", "image", "list"})},
								  {"bounds", object({{"x", pos}, {"y", pos}, {"width", size}, {"height", size}})->strict()},
								  {"ontologyRef", nullable(string()->max(500))},
								  {"sampleText", nullable(string()->max(2000))}})
							  ->strict();
		return super_refine(object({{"version", literal(1)},
									{"source", string()->trim()->min(1)->max(500)},
									{"capturedAt", string()->regex(timestamp, "Invalid datetime")},
									{"viewport", object({{"width", size}, {"height", size}})->strict()},
									{"nodes", array(node, 1, 200)}})
								->strict(),
							[](const Json& r, Context& c) { check_tree(r.at("nodes"), c, false); });
	}();
	return schema;
}

const zod::Schema& scene_schema() {
	using namespace zod;
	static const auto schema = [] {
		const auto id = string()->trim()->min(1)->max(120);
		const auto runtime = runtime_schema();
		const auto source =
			object({{"id", id},
					{"frameId", id},
					{"fingerprint", nullable(string()->max(100))},
					{"image",
					 nullable(string()->max(3000000)->regex([](const std::string& s) { return image_data(s).has_value(); }))},
					{"runtime", nullable(runtime)},
					{"notes", array(string()->max(1000), std::nullopt, 50)}})
				->strict();
		const auto layer = object({{"id", id}, {"frameId", id}, {"layoutId", id}, {"layoutFrameId", id}})->strict();
		return super_refine(object({{"canvas", design_canvas_schema()},
									{"sources", array(source, std::nullopt, 20)},
									{"web", optional(web_schema())},
									{"layers", optional(array(layer, std::nullopt, 200))}})
								->strict(),
							scene_issues);
	}();
	return *schema;
}

Reply save_scene(Connection& db, const std::string& pid, const std::string& lid, const RequestContext& ctx) {
	auto document = parse_body(ctx, scene_schema(), "invalid_scene");
	auto& canvas = document.at("canvas");
	const double expected = canvas.at("expected_revision").get<double>();
	canvas.erase("expected_revision");
	canvas["revision"] = expected + 1;
	if (document.contains("layers"))
		assert_scene_layer_references(db, pid, lid, document.at("layers"));
	if (!persist_scene(db, lid, pid, document, expected, now_timestamp()))
		throw AppError::conflict("scene_revision_conflict");
	record_audit(db, {pid, "scene.save", "layout", lid, Json{{"revision", expected + 1}}});
	return json_reply(Json{{"document", document}});
}
} // namespace

bool zod_datetime_offset(const std::string& s) { return timestamp(s); }

Json load_required_parts(Connection& db, const std::string& pid, const std::string& lid) { return parts(db, pid, lid); }

bool persist_scene(Connection& db, const std::string& lid, const std::string& pid, const Json& document, double expected, const std::string& now) {
	const std::string live = "SELECT l.id FROM layouts l JOIN projects p ON p.id=l.project_id WHERE l.id=? AND "
							 "l.project_id=? AND l.deleted_at IS NULL AND p.deleted_at IS NULL";
	const auto payload = lapilli::json::stringify(document);
	auto stmt = db.prepare(expected == 0 ? "INSERT INTO scene_documents(layout_id,project_id,payload,revision,updated_at) "
										   "SELECT id,?,?::jsonb,1,? FROM (" +
											   live + ") live ON CONFLICT(layout_id) DO NOTHING RETURNING layout_id"
										 : "UPDATE scene_documents SET payload=?::jsonb,revision=revision+1,updated_at=? "
										   "WHERE layout_id=? AND project_id=? AND revision=? AND EXISTS(" +
											   live + ") RETURNING layout_id");
	if (expected == 0)
		stmt.bind_all(pid, payload, now, lid, pid);
	else
		stmt.bind_all(payload, now, lid, pid, expected, lid, pid);
	return stmt.first([](const Row&) { return true; }).has_value();
}

const zod::Schema& scene_save_schema() { return scene_schema(); }

void assert_scene_layer_references(Connection& db, const std::string& pid, const std::string& lid, const Json& layers) {
	if (!layers.is_array() || layers.empty())
		return;
	std::set<std::string> ids, known;
	std::vector<std::string> refs;
	for (const auto& layer : layers) {
		auto id = layer.at("layoutId").get<std::string>();
		if (id == lid)
			throw AppError::bad_request("scene_layer_self_reference");
		if (ids.insert(id).second)
			refs.push_back(id);
	}
	auto q = db.prepare("SELECT id FROM layouts WHERE project_id=?");
	q.bind_all(pid);
	q.for_each([&](const Row& row) { known.emplace(row.text(0)); });
	auto unknown = Json::array();
	for (const auto& id : refs)
		if (!known.contains(id))
			unknown.push_back(id);
	if (!unknown.empty())
		throw AppError::bad_request("unknown_scene_layer_layout", Json{{"layoutIds", unknown}});
}

Json seed_scene(Connection& db, const std::string& pid, const std::string& lid, const std::string& name) {
	auto stmt =
		db.prepare("SELECT p.id,p.position,p.scale,o.id,o.label,o.placeholder_shape FROM layout_objects p "
				   "JOIN objects o ON o.id=p.object_id AND o.project_id=? WHERE p.layout_id=? ORDER BY p.ordinal LIMIT 5000");
	stmt.bind_all(pid, lid);
	auto elements = Json::array();
	stmt.for_each([&](const Row& r) {
		const auto pos = lapilli::json::parse(std::string(r.text(1))), scale = lapilli::json::parse(std::string(r.text(2)));
		elements.push_back(
			Json{{"id", std::string(r.text(0))},
				 {"frame_id", "legacy-frame"},
				 {"kind", kind(std::string(r.text(5)))},
				 {"label", title(std::string(r.text(4)), 300, "名称未設定")},
				 {"x", coordinate(pos, 0, false)},
				 {"y", coordinate(pos, 1, false)},
				 {"width", coordinate(scale, 0, true)},
				 {"height", coordinate(scale, 1, true)},
				 {"sample_text", nullptr},
				 {"dynamic", Json{{"enabled", false}, {"source", std::string(r.text(3))}, {"update_condition", nullptr}}},
				 {"follow", nullptr}});
	});
	const Json frame{{"id", "legacy-frame"},
					 {"name", title(name, 200, "シーン")},
					 {"description", "既存シーン配置から引き継いだ画面"},
					 {"states", Json::array()},
					 {"x", 40},
					 {"y", 70},
					 {"width", 1280},
					 {"height", 720},
					 {"viewport", Json{{"width", 1280}, {"height", 720}}}};
	return Json{
		{"sources", Json::array()},
		{"canvas",
		 Json{{"revision", 0}, {"frames", Json::array({frame})}, {"elements", elements}, {"transitions", Json::array()}}}};
}

Json scene_document(Connection& db, const std::string& pid, const std::string& lid, const std::string& name) {
	auto stmt = db.prepare(select_from(scene_documents()) + " WHERE layout_id=? AND project_id=? LIMIT 1");
	stmt.bind_all(lid, pid);
	auto row = stmt.first([](const Row& r) { return read_row(r, scene_documents()); });
	if (!row)
		return seed_scene(db, pid, lid, name);
	auto doc = row->at("payload");
	doc["canvas"]["revision"] = row->at("revision");
	return doc;
}

std::vector<portus::RouteDef> scene_editor_routes(const AppContext& app) {
	std::vector<portus::RouteDef> routes;
	const std::string base = "/api/projects/{pid}/layouts/{lid}/scene-editor";
	for (const std::string op : {"get", "put", "parts", "analyze", "suggest-parts"}) {
		const bool post = op == "analyze" || op == "suggest-parts";
		routes.emplace_back(
			post		  ? "POST"
			: op == "put" ? "PUT"
						  : "GET",
			base + (post			? "/" + op
					: op == "parts" ? "/required-parts"
									: ""),
			[&app, op, post](RequestContext& ctx) {
				auto lease = open_db(app);
				auto& db = *lease;
				const auto pid = path_param(ctx, "pid"), lid = path_param(ctx, "lid");
				const auto role = require_role(db, pid, all_roles());
				require_live_project(db, pid);
				auto stmt = db.prepare("SELECT name FROM layouts WHERE id=? AND project_id=? AND deleted_at IS NULL LIMIT 1");
				stmt.bind_all(lid, pid);
				const auto name = stmt.first([](const Row& r) { return std::string(r.text(0)); });
				if (!name)
					throw AppError::not_found("scene_not_found");
				if (ctx.body.size() > 8 * 1024 * 1024)
					throw AppError("scene_request_too_large", 413);
				if (op == "parts")
					return json_reply(parts(db, pid, lid));
				const std::vector<std::string> edit{"owner", "planner"};
				if (post) {
					require_edit(role, edit);
					static generation::Active analyses;
					generation::Guard guard(analyses, pid, "scene_analysis_busy");
					if (op == "suggest-parts")
						return json_reply(suggest(app, std::move(lease), pid, lid));
					lease.give_back();
					auto file = generation::multipart(ctx);
					if (!file.image || file.image->size() > 2 * 1024 * 1024)
						throw AppError::bad_request("image_required_max_2mb");
					Json runtime;
					if (file.runtime_file)
						throw AppError::bad_request("invalid_runtime");
					if (file.runtime && !file.runtime->empty()) {
						if (lapilli::text::js_length(*file.runtime) > 600000)
							throw AppError::bad_request("invalid_runtime");
						try {
							runtime = lapilli::json::parse(*file.runtime);
						} catch (const std::exception&) {
							throw AppError::bad_request("invalid_runtime");
						}
						auto parsed = zod::safe_parse(*runtime_schema(), &runtime);
						if (!parsed.success())
							throw AppError::bad_request("invalid_runtime", parsed.flatten());
						runtime = *parsed.data;
					}
					const LlmSlot slot;
					return json_reply(generation::analyze(slot, app, file, runtime));
				}
				if (op == "put") {
					require_edit(role, edit);
					return save_scene(db, pid, lid, ctx);
				}
				return json_reply(Json{
					{"document", scene_document(db, pid, lid, *name)}, {"name", *name}, {"canEdit", has_role(edit, role)}});
			});
	}
	return routes;
}
} // namespace pf::routes
