// Domain: scene-editing
#include "pf/routes/scene_map.hpp"
#include <algorithm>
#include <map>
#include <set>
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/image_data.hpp"
#include "pf/routes/project_rows.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/text/collate.hpp"

namespace pf::routes {
namespace {
using lapilli::Json;
using namespace pf::http;
using namespace pf::db;
using portus::Reply;
using portus::RequestContext;
const std::vector<std::string> editors{ "owner", "planner" };

const zod::Schema& position_schema() {
	using namespace zod;
	static const auto coordinate = number()->finite()->min(-100000)->max(100000);
	static const auto schema = super_refine(object({
		{ "positions", array(object({
			{ "layoutId", string()->trim()->min(1)->max(120) }, { "x", coordinate }, { "y", coordinate },
		})->strict(), 1, 500) },
	})->strict(), [](const Json& data, Context& ctx) {
		std::set<std::string> ids;
		for (const auto& p : data.at("positions")) ids.insert(p.at("layoutId").get<std::string>());
		if (ids.size() != data.at("positions").size()) ctx.add("duplicate_layout_id");
	});
	return *schema;
}

Reply save(Connection& db, const std::string& pid, const RequestContext& ctx) {
	enforce_body_limit(ctx, 65536);
	const auto data = parse_body(ctx, position_schema(), "invalid_scene_positions");
	const auto& positions = data.at("positions");
	std::set<std::string> live;
	auto query = db.prepare("SELECT id FROM layouts WHERE project_id=? AND deleted_at IS NULL");
	query.bind_all(pid);
	query.for_each([&](const Row& row) { live.emplace(row.text(0)); });
	for (const auto& p : positions)
		if (!live.contains(p.at("layoutId").get<std::string>())) throw AppError::bad_request("unknown_scene");
	const auto at = now_timestamp();
	in_transaction(db, [&] {
		for (const auto& p : positions) {
			auto stmt = db.prepare("INSERT INTO scene_map_positions(layout_id,project_id,x,y,updated_by,updated_at) VALUES(?,?,?,?,?,?) "
				"ON CONFLICT(layout_id) DO UPDATE SET x=excluded.x,y=excluded.y,updated_by=excluded.updated_by,updated_at=excluded.updated_at");
			stmt.bind_all(p.at("layoutId").get<std::string>(), pid, p.at("x").get<double>(), p.at("y").get<double>(), current_identity().user_id, at);
			stmt.run();
		}
	});
	return json_reply(Json{{"saved", positions.size()}});
}

Reply capture(Connection& db, const std::string& pid, const std::string& lid) {
	auto stmt = db.prepare(select_from(scene_documents()) + " WHERE layout_id=? AND project_id=? LIMIT 1");
	stmt.bind_all(lid, pid);
	const auto doc = stmt.first([](const Row& row) { return read_row(row, scene_documents()).at("payload"); });
	if (!doc) throw AppError::not_found("capture_not_found");
	std::map<std::string, std::size_t> order;
	std::size_t i = 0;
	const auto& frames = doc->at("canvas").at("frames");
	const auto& sources = doc->at("sources");
	if (!frames.is_array() || !sources.is_array()) throw std::runtime_error("invalid scene");
	for (const auto& frame : frames) order[frame.at("id").get<std::string>()] = i++;
	std::string first;
	for (const auto& source : sources) {
		const auto* image = field(source, "image");
		if (!image || image->is_null() || *image == "") continue;
		const auto it = order.find(source.value("frameId", ""));
		if (it != order.end() && it->second < i) {
			i = it->second;
			first = image->get<std::string>();
		}
	}
	auto image = image_data(first);
	if (!image) throw AppError::not_found("capture_not_found");
	//最終的な Cache-Control は Node と同じく no_store_responses が設定する。
	return Reply(200, std::move(image->bytes), {{"content-type", image->mime}});
}

bool before(const Json& a, const Json& b, const char* key) {
	return text::js_locale_compare(a.at(key).get_ref<const std::string&>(), b.at(key).get_ref<const std::string&>(), text::Locale::ja) < 0;
}

Reply read_map(Connection& db, const std::string& pid, bool edit) {
	Json map = load_scene_map(db, pid);
	for (auto& scene : map.at("scenes")) scene.erase("anatomiaSceneId");
	map["canEdit"] = edit;
	return json_reply(map);
}
}

Json load_scene_map(Connection& db, const std::string& pid) {
	auto scenes = project_rows(db, layouts(), pid, "project_id=? AND deleted_at IS NULL");
	const auto requirements = project_rows(db, specs(), pid, "project_id=? AND deleted_at IS NULL");
	auto edges = project_rows(db, transitions(), pid);
	const auto targets = related_rows(db, spec_targets(), "spec_id", requirements);
	const auto placements = related_rows(db, layout_objects(), "layout_id", scenes);
	std::map<std::string, Json> positions;
	auto pos = db.prepare("SELECT layout_id,x,y FROM scene_map_positions WHERE project_id=?");
	pos.bind_all(pid);
	pos.for_each([&](const Row& r) {
		positions[std::string(r.text(0))] = Json{{"x", r.number(1)}, {"y", r.number(2)}};
	});
	std::set<std::string> captures;
	auto cap = db.prepare("SELECT layout_id FROM scene_documents WHERE project_id=? AND EXISTS "
		"(SELECT 1 FROM jsonb_array_elements(payload->'sources') s WHERE jsonb_typeof(s->'image')='string')");
	cap.bind_all(pid);
	cap.for_each([&](const Row& row) { captures.emplace(row.text(0)); });
	std::stable_sort(scenes.begin(), scenes.end(), [](const Json& a, const Json& b) {
		return a.at("isDefault") != b.at("isDefault") ? a.at("isDefault").get<bool>() : before(a,b,"name");
	});
	std::stable_sort(edges.begin(), edges.end(), [](const Json& a, const Json& b) { return a.at("ordinal") < b.at("ordinal"); });
	std::map<std::string, std::string> names;
	std::map<std::string, const Json*> by_id;
	std::map<std::string, std::set<std::string>> actors;
	for (const auto& l : scenes) names[l.at("id").get<std::string>()] = l.at("name").get<std::string>();
	for (const auto& s : requirements) by_id[s.at("id").get<std::string>()] = &s;
	for (const auto& p : placements) actors[p.at("objectId").get<std::string>()].insert(p.at("layoutId").get<std::string>());
	std::map<std::string, Json> links;
	std::set<std::string> placed;
	for (const auto& t : targets) {
		const auto sid = t.at("specId").get<std::string>(), ref = t.at("refId").get<std::string>();
		const auto attach = [&](const std::string& lid, bool direct) {
			if (direct || !links[lid].contains(sid)) links[lid][sid] = direct ? "scene" : "actor";
			placed.insert(sid);
		};
		if (t.at("kind") == "layout" && names.contains(ref)) attach(ref, true);
		if (t.at("kind") == "object") for (const auto& lid : actors[ref]) attach(lid, false);
	}
	const auto by_code = [](const Json& a, const Json& b) { return before(a,b,"code"); };
	Json items = Json::array(), unplaced = Json::array();
	for (const auto& l : scenes) {
		const auto lid = l.at("id").get<std::string>();
		Json attached = Json::array(), outgoing = Json::array();
		for (const auto& [sid, via] : links[lid].items()) {
			auto s = *by_id.at(sid);
			s["via"] = via;
			attached.push_back(std::move(s));
		}
		std::stable_sort(attached.begin(), attached.end(), by_code);
		int incoming = 0;
		for (const auto& e : edges) {
			const auto from = e.at("fromLayoutId").get<std::string>(), to = e.at("toLayoutId").get<std::string>();
			if (to == lid && names.contains(from)) ++incoming;
			if (from == lid && names.contains(to))
				outgoing.push_back(Json{{"id",e.at("id")},{"toLayoutId",to},{"toName",names.at(to)},{"trigger",e.at("trigger")},{"condition",e.at("condition")},{"label",e.at("label")}});
		}
		const auto& scene = l.at("anatomiaSceneId");
		items.push_back(Json{{"id",lid},{"name",l.at("name")},{"description",l.at("description")},{"kind",l.at("kind")},
			{"isDefault",l.at("isDefault")},{"imported",!scene.is_null() && scene != ""},{"specs",std::move(attached)},
			{"outgoing",std::move(outgoing)},{"incomingCount",incoming},{"position",positions[lid]},{"hasCapture",captures.contains(lid)},{"anatomiaSceneId",scene}});
	}
	for (const auto& s : requirements) if (!placed.contains(s.at("id").get<std::string>())) unplaced.push_back(s);
	std::stable_sort(unplaced.begin(), unplaced.end(), by_code);
	return Json{{"scenes",items},{"unplacedSpecs",unplaced}};
}

std::vector<portus::RouteDef> scene_map_routes(const AppContext& app) {
	std::vector<portus::RouteDef> routes;
	const std::string base = "/api/projects/{pid}/scene-map";
	const auto add = [&](const std::string& method, const std::string& path, auto handler) {
		routes.emplace_back(method, base + path, [&app, handler](RequestContext& ctx) {
			auto lease = open_db(app);
			const auto pid = path_param(ctx, "pid");
			const auto role = require_role(*lease, pid, all_roles());
			require_live_project(*lease, pid);
			return handler(*lease, pid, role, ctx);
		});
	};
	add("GET", "", [](auto& db, auto& pid, auto& role, auto&) { return read_map(db, pid, has_role(editors, role)); });
	add("GET", "/scenes/{lid}/capture", [](auto& db, auto& pid, auto&, auto& ctx) { return capture(db, pid, path_param(ctx, "lid")); });
	add("PUT", "/positions", [](auto& db, auto& pid, auto& role, auto& ctx) {
		require_edit(role, editors);
		return save(db, pid, ctx);
	});
	return routes;
}
}
