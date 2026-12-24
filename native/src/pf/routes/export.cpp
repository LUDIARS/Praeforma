// Domain: screen-flow
#include "pf/routes/export.hpp"
#include <algorithm>
#include <map>
#include <set>
#include "lapilli/text.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/project_rows.hpp"
#include "pf/text/collate.hpp"

namespace pf::routes {
namespace {
using namespace pf::http;
using namespace pf::db;
using lapilli::Json;
using lapilli::text::js_trim;
using portus::Reply;
using portus::RequestContext;

std::string str(const Json& v, const std::string& fallback = "") {
	return v.is_null() ? fallback : v.get<std::string>();
}

int compare(const Json& a, const Json& b) {
	return text::js_locale_compare(str(a), str(b), text::Locale::en_US);
}

Json pick(const Json& row, std::initializer_list<const char*> keys) {
	auto out = Json::object();
	for (auto k : keys) out[k] = row.at(k);
	return out;
}

Json requirements(Connection& db, const std::string& pid) {
	const auto rows = project_rows(db, specs(), pid, "project_id=? AND deleted_at IS NULL ORDER BY code");
	const auto targets = related_rows(db, spec_targets(), "spec_id", rows);
	const auto checks = related_rows(db, spec_acceptance(), "spec_id", rows, " AND enabled=true ORDER BY ordinal");
	std::map<std::string, Json> by_spec;
	for (const auto& s : rows) {
		auto& req = by_spec[str(s.at("id"))];
		req = pick(s, {"code","title","description","priority","category"});
		req["acceptance"] = Json::array();
	}
	for (const auto& c : checks) by_spec.at(str(c.at("specId")))["acceptance"].push_back(c.at("text"));
	auto result = Json::object();
	for (const auto& t : targets)
		result[str(t.at("kind")) + ":" + str(t.at("refId"))].push_back(by_spec.at(str(t.at("specId"))));
	return result;
}

Json attr(const Json& v) {
	if (v.is_number() || v.is_boolean()) return lapilli::json::stringify(v);
	return v.is_string() ? v : Json(nullptr);
}

Json model_for(Connection& db, const std::string& pid) {
	const auto project = project_rows(db, projects(), pid, "id=? LIMIT 1");
	if (project.empty()) throw AppError::not_found("project_not_found");
	const auto ds = project_rows(db, domains(), pid, "project_id=? ORDER BY name");
	const auto ls = project_rows(db, layouts(), pid, "project_id=? AND deleted_at IS NULL ORDER BY name");
	const auto os = project_rows(db, objects(), pid, "project_id=? AND deleted_at IS NULL");
	const auto ts = project_rows(db, transitions(), pid, "project_id=? ORDER BY ordinal");
	const auto cc = project_rows(db, cc_links(), pid);
	const auto reqs = requirements(db, pid);
	const auto attrs = related_rows(db, object_attrs(), "object_id", os);
	const auto placements = related_rows(db, layout_objects(), "layout_id", ls, " ORDER BY ordinal");
	std::map<std::string, const Json*> domain, object;
	std::map<std::string, Json> values;
	for (const auto& d : ds) domain[str(d.at("id"))] = &d;
	for (const auto& o : os) object[str(o.at("id"))] = &o;
	for (const auto& a : attrs) values[str(a.at("objectId"))][str(a.at("key"))] = a.at("value");
	Json screens = Json::array(), edges = Json::array(), groups = Json::array(), links = Json::array();
	for (const auto& l : ls) {
		auto widgets = Json::array();
		std::map<std::string,int> votes;
		std::vector<std::string> order;
		for (const auto& p : placements) {
			const auto oid = str(p.at("objectId"));
			if (p.at("layoutId") != l.at("id") || !object.contains(oid)) continue;
			const auto& o = *object.at(oid);
			auto& a = values[oid];
			const auto did = str(o.at("domainId"));
			const auto* d = domain.contains(did) ? domain.at(did) : nullptr;
			if (d && ++votes[did] == 1) order.push_back(did);
			widgets.push_back(Json{{"placementId",p.at("id")},{"objectId",oid},{"name",o.at("label")},
				{"widget",attr(a["widget"])},{"label",attr(a["label"])},{"action",attr(a["action"])},{"domainName",d ? d->at("name") : Json()}});
		}
		std::stable_sort(order.begin(), order.end(), [&](const auto& a, const auto& b) {
			return votes.at(a) != votes.at(b) ? votes.at(a) > votes.at(b) : compare(a,b) < 0;
		});
		const auto* top = order.empty() || order.front().empty() ? nullptr : domain.at(order.front());
		auto s = pick(l, {"id","name","description","kind"});
		s["domainName"] = top ? top->at("name") : Json();
		s["anatomiaDomain"] = top ? top->at("anatomiaDomain") : Json();
		s["widgets"] = std::move(widgets);
		s["requirements"] = reqs.value("layout:"+str(l.at("id")), Json::array());
		screens.push_back(std::move(s));
	}
	for (const auto& t : ts) {
		auto edge = pick(t, {"id","fromLayoutId","toLayoutId"});
		edge["sourcePlacementId"] = t.at("sourceObjectId");
		for (auto k : {"trigger","condition","label","ordinal"}) edge[k] = t.at(k);
		edges.push_back(std::move(edge));
	}
	for (const auto& d : ds) {
		auto g = pick(d, {"id","name","description","anatomiaDomain"});
		g["requirements"] = reqs.value("domain:"+str(d.at("id")), Json::array());
		groups.push_back(std::move(g));
	}
	for (const auto& c : cc) links.push_back(pick(c, {"targetKind","targetId","ccKind","ccId","status"}));
	return Json{{"projectName",project.at(0).at("name")},{"anatomiaRepo",project.at(0).at("anatomiaRepo")},
		{"screens",screens},{"transitions",edges},{"domains",groups},{"ccLinks",links}};
}

std::string single_line(const std::string& s) {
	std::string out;
	bool newline = false;
	for (const char c : s) {
		if (c == '\r' || c == '\n') {
			if (!newline) out += ' ';
			newline = true;
		} else {
			out += c;
			newline = false;
		}
	}
	return out;
}

std::string mermaid_id(const std::string& s) {
	std::string out = "s_";
	for (auto c : lapilli::text::to_utf16(s))
		out += (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ? static_cast<char>(c) : '_';
	return out;
}

std::string mermaid_text(const std::string& s) {
	auto out = js_trim(single_line(s));
	std::replace(out.begin(), out.end(), '"', '\'');
	return out;
}

struct View {
	Json screens;
	std::map<std::string,std::string> names, origins;
	explicit View(const Json& model) : screens(model.at("screens")) {
		std::stable_sort(screens.begin(), screens.end(), [](const Json& a, const Json& b) {
			const int n = compare(a.at("name"), b.at("name"));
			return n ? n < 0 : compare(a.at("id"), b.at("id")) < 0;
		});
		for (const auto& s : screens) {
			names[str(s.at("id"))] = str(s.at("name"));
			for (const auto& w : s.at("widgets")) origins[str(w.at("placementId"))] = str(w.at("label"),str(w.at("name")));
		}
	}
	std::string destination(const Json& edge) const {
		const auto id = str(edge.at("toLayoutId"));
		return names.contains(id) ? names.at(id) : id;
	}
};

std::string mermaid(const Json& model, const View& view, bool group = false, bool tb = false) {
	std::string out = tb ? "flowchart TB\n" : "flowchart LR\n";
	std::map<std::string,std::string,lapilli::text::JsLess> groups;
	for (const auto& s : view.screens) {
		const std::string line = "  "+mermaid_id(str(s.at("id")))+"[\""+mermaid_text(str(s.at("name")))+"\"]\n";
		if (group) groups[str(s.at("anatomiaDomain"),"未連携")] += "  "+line;
		else out += line;
	}
	std::set<std::string> used;
	for (const auto& [key, body] : groups) {
		const auto base = mermaid_id("g_"+key);
		auto gid = base;
		for (int n = 2; !used.insert(gid).second; ++n) gid = base+"_"+std::to_string(n);
		out += "  subgraph "+gid+"[\""+mermaid_text(key)+"\"]\n"+body+"  end\n";
	}
	auto edges = model.at("transitions");
	std::stable_sort(edges.begin(), edges.end(), [](const Json& a, const Json& b) {
		if (int n = compare(a.at("fromLayoutId"), b.at("fromLayoutId"))) return n < 0;
		if (a.at("ordinal") != b.at("ordinal")) return a.at("ordinal") < b.at("ordinal");
		if (int n = compare(a.at("toLayoutId"), b.at("toLayoutId"))) return n < 0;
		return compare(a.at("id"), b.at("id")) < 0;
	});
	for (const auto& t : edges) {
		const auto from = str(t.at("fromLayoutId")), to = str(t.at("toLayoutId")), id = str(t.at("sourcePlacementId"));
		if (!view.names.contains(from) || !view.names.contains(to)) continue;
		auto label = js_trim(str(t.at("label")));
		if (label.empty()) {
			if (!id.empty() && view.origins.contains(id)) label = "["+view.origins.at(id)+"] ";
			label += str(t.at("trigger"));
		}
		if (!str(t.at("condition")).empty()) label += " / "+str(t.at("condition"));
		out += "  "+mermaid_id(from)+" -->|\""+mermaid_text(label)+"\"| "+mermaid_id(to)+"\n";
	}
	return out;
}

std::string cell(const Json& v) {
	std::string out;
	for (auto c : js_trim(single_line(str(v)))) {
		if (c == '|') out += '\\';
		out += c;
	}
	return out.empty() ? "-" : out;
}

std::string heading(const Json& obj, const char* key) {
	std::string out = str(obj.at("name"))+"  <!-- domain: "+str(obj.at(key),"-")+" (anatomia: "+str(obj.at("anatomiaDomain"),"未連携")+") -->\n\n";
	if (!str(obj.at("description")).empty()) out += js_trim(str(obj.at("description")))+"\n\n";
	return out;
}

std::string requirement_block(Json rows) {
	if (rows.empty()) return "- (要件なし)\n\n";
	std::stable_sort(rows.begin(), rows.end(), [](const Json& a, const Json& b) { return compare(a.at("code"),b.at("code")) < 0; });
	std::string out;
	for (const auto& r : rows) {
		out += "- **"+str(r.at("code"))+"** "+str(r.at("title"))+" ("+str(r.at("priority"))+" / "+str(r.at("category"))+")\n";
		if (!str(r.at("description")).empty()) out += "  - "+single_line(str(r.at("description")))+"\n";
		for (const auto& a : r.at("acceptance")) out += "  - [ ] "+single_line(str(a))+"\n";
	}
	return out+"\n";
}

std::string markdown(const Json& model, const View& view) {
	std::string out = "# "+str(model.at("projectName"))+" 画面仕様書\n\n";
	if (!str(model.at("anatomiaRepo")).empty()) out += "Anatomia project: `"+str(model.at("anatomiaRepo"))+"`\n";
	out += "\n## 1. 画面一覧\n\n| 画面 | ドメイン (anatomia) | UI 要素数 | 遷移数 |\n|---|---|---|---|\n";
	std::map<std::string,Json> outgoing;
	for (const auto& t : model.at("transitions")) outgoing[str(t.at("fromLayoutId"))].push_back(t);
	for (const auto& s : view.screens) {
		out += "| "+cell(s.at("name"))+" | "+cell(s.at("domainName"))+" ("+cell(str(s.at("anatomiaDomain"),"未連携"))+") | "+
			std::to_string(s.at("widgets").size())+" | "+std::to_string(outgoing[str(s.at("id"))].size())+" |\n";
	}
	out += "\n## 2. 画面遷移図\n\n```mermaid\n"+mermaid(model,view)+"```\n\n## 3. 画面ごとの仕様\n\n";
	int index = 0;
	for (const auto& s : view.screens) {
		out += "### 3."+std::to_string(++index)+" "+heading(s,"domainName");
		auto& edges = outgoing[str(s.at("id"))];
		if (!edges.empty()) std::stable_sort(edges.begin(),edges.end(),[](const Json& a, const Json& b) {
			return a.at("ordinal") != b.at("ordinal") ? a.at("ordinal") < b.at("ordinal") : compare(a.at("id"),b.at("id")) < 0;
		});
		out += "#### UI 要素\n\n";
		if (s.at("widgets").empty()) out += "(UI 要素なし)\n";
		else out += "| 要素 | widget | 表示文言 | action | 遷移先 |\n|---|---|---|---|---|\n";
		for (const auto& w : s.at("widgets")) {
			std::string targets;
			bool first = true;
			for (const auto& t : edges) if (t.at("sourcePlacementId") == w.at("placementId")) {
				if (!first) targets += ", ";
				targets += view.destination(t);
				first = false;
			}
			out += "| "+cell(w.at("name"))+" | "+cell(w.at("widget"))+" | "+cell(w.at("label"))+" | "+cell(w.at("action"))+" | "+cell(targets)+" |\n";
		}
		out += "\n#### 要件\n\n"+requirement_block(s.at("requirements"))+"#### 遷移\n\n";
		if (edges.empty()) out += "(遷移なし)\n";
		else out += "| 起点 | trigger | 条件 | 遷移先 |\n|---|---|---|---|\n";
		for (const auto& t : edges) {
			const auto id = str(t.at("sourcePlacementId"));
			const auto origin = !id.empty() && view.origins.contains(id) ? view.origins.at(id) : "(画面)";
			out += "| "+cell(origin)+" | "+cell(t.at("trigger"))+" | "+cell(t.at("condition"))+" | "+cell(view.destination(t))+" |\n";
		}
		out += "\n";
	}
	out += "## 4. ドメイン共通仕様\n\n";
	auto ds = model.at("domains");
	std::stable_sort(ds.begin(),ds.end(),[](const Json& a, const Json& b) { return compare(a.at("name"),b.at("name")) < 0; });
	if (ds.empty()) out += "(ドメインなし)\n";
	for (const auto& d : ds) out += "### "+heading(d,"name")+requirement_block(d.at("requirements"));
	auto links = model.at("ccLinks");
	if (!links.empty()) {
		out += "## 5. Cc 接続状況\n\n| 対象 | 種別 | Cc id | 状態 |\n|---|---|---|---|\n";
		std::stable_sort(links.begin(),links.end(),[](const Json& a, const Json& b) { return compare(a.at("ccId"),b.at("ccId")) < 0; });
		for (const auto& l : links)
			out += "| "+cell(str(l.at("targetKind"))+":"+str(l.at("targetId")))+" | "+cell(l.at("ccKind"))+" | "+cell(l.at("ccId"))+" | "+cell(l.at("status"))+" |\n";
	}
	if (links.empty()) out.pop_back(); //Cc 表の最終行だけは既に末尾の改行が 1 つ
	return out;
}
}

Json load_export_model(Connection& db, const std::string& pid) { return model_for(db, pid); }
std::string export_spec_markdown(const Json& model) { return markdown(model, View(model)); }
std::string export_flow_mermaid(const Json& model, bool group, bool top_to_bottom) { return mermaid(model, View(model), group, top_to_bottom); }

std::vector<portus::RouteDef> export_routes(const AppContext& app) {
	std::vector<portus::RouteDef> routes;
	for (const std::string file : {"flow.mmd","model.json","spec.md"}) {
		routes.emplace_back("GET", "/api/projects/{pid}/export/"+file, [&app,file](RequestContext& ctx) {
			auto lease = open_db(app);
			const auto pid = path_param(ctx,"pid");
			require_role(*lease,pid,all_roles());
			const auto model = model_for(*lease,pid);
			if (file == "model.json") return json_reply(model);
			const View view(model);
			const bool flow = file == "flow.mmd";
			Reply reply(200, flow ? mermaid(model,view,query_param(ctx,"group") == "domain",query_param(ctx,"direction") == "TB") : markdown(model,view),
				{{"content-type", flow ? "text/vnd.mermaid; charset=utf-8" : "text/markdown; charset=utf-8"}});
			if (query_param(ctx,"download") == "1") reply.headers.emplace_back("content-disposition","attachment; filename=\""+file+"\"");
			return reply;
		});
	}
	return routes;
}
}
