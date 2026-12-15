#include "pf/routes/manuals.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <openssl/evp.h>

#include "lapilli/text.hpp"
#include "pf/db/rows.hpp"
#include "pf/db/schema.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/zod/zod.hpp"

namespace pf::routes {

using lapilli::Json;
using pf::db::Connection;
using portus::Reply;
using portus::RequestContext;
using namespace pf::http;

namespace {

//機能マニュアルを編集できる役割 (viewer 以外)
const std::vector<std::string>& edit_roles() {
	static const std::vector<std::string> roles = { "owner", "planner", "designer", "programmer", "reviewer" };
	return roles;
}

std::string sha256_hex(std::string_view text) {
	unsigned char hash[EVP_MAX_MD_SIZE];
	unsigned int length = 0;
	if (EVP_Digest(text.data(), text.size(), hash, &length, EVP_sha256(), nullptr) != 1) throw std::runtime_error("sha256 failed");
	static const char* hex = "0123456789abcdef";
	std::string out;
	for (unsigned int i = 0; i < length; ++i) {
		out += hex[hash[i] >> 4];
		out += hex[hash[i] & 15];
	}
	return out;
}

//--- shared/feature-manual.ts の manualLanguageIssues ---

//UTF-8 を code point に (u フラグの正規表現は code point 単位で見る)
std::vector<char32_t> code_points(const std::string& text) {
	const std::u16string units = lapilli::text::to_utf16(text);
	std::vector<char32_t> out;
	for (std::size_t i = 0; i < units.size(); ++i) {
		const char16_t u = units[i];
		if (u >= 0xD800 && u <= 0xDBFF && i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF) {
			out.push_back(0x10000 + ((static_cast<char32_t>(u) - 0xD800) << 10) + (units[i + 1] - 0xDC00));
			++i;
		} else {
			out.push_back(u);
		}
	}
	return out;
}

std::string from_code_points(const std::vector<char32_t>& cps, std::size_t begin, std::size_t end) {
	std::u16string units;
	for (std::size_t i = begin; i < end; ++i) {
		const char32_t c = cps[i];
		if (c >= 0x10000) {
			units.push_back(static_cast<char16_t>(0xD800 + ((c - 0x10000) >> 10)));
			units.push_back(static_cast<char16_t>(0xDC00 + ((c - 0x10000) & 0x3FF)));
		} else {
			units.push_back(static_cast<char16_t>(c));
		}
	}
	return lapilli::text::to_utf8(units);
}

//u・i フラグの大文字小文字の畳み込み (ASCII の範囲に畳まれるもの: ſ → s、K (ケルビン) → k)
char32_t fold(char32_t c) {
	if (c >= 'A' && c <= 'Z') return c - 'A' + 'a';
	if (c == 0x017F) return 's';
	if (c == 0x212A) return 'k';
	return c;
}

//\b の単語の文字 (u・i フラグでは ſ と K も入る)
bool word_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == 0x017F || c == 0x212A;
}

std::vector<std::string> language_terms(const std::string& text) {
	static const std::vector<std::string> ascii_terms = { "API", "DB", "SQL", "JSON", "HTML", "CSS", "HTTP", "UUID", "SDK", "CLI", "commit", "endpoint", "schema" };
	static const std::vector<std::string> katakana = { "スキーマ", "エンドポイント", "コンポーネント", "トランザクション", "データベース", "リポジトリ",
		"メソッド", "インスタンス", "バックエンド", "フロントエンド", "パラメータ", "```" };
	static const std::vector<std::vector<char32_t>> katakana_cps = [] {
		std::vector<std::vector<char32_t>> out;
		for (const auto& k : katakana) out.push_back(code_points(k));
		return out;
	}();
	const auto cps = code_points(text);
	const std::size_t n = cps.size();
	const auto boundary = [&](std::size_t i) {
		const bool before = i > 0 && word_char(cps[i - 1]);
		const bool after = i < n && word_char(cps[i]);
		return before != after;
	};
	std::vector<std::string> found;
	std::set<std::string> seen;
	std::size_t i = 0;
	while (i < n) {
		std::size_t end = 0;
		//\b(?:API|DB|...)\b
		if (boundary(i)) {
			for (const std::string& term : ascii_terms) {
				if (i + term.size() > n) continue;
				bool ok = true;
				for (std::size_t k = 0; k < term.size() && ok; ++k) ok = fold(cps[i + k]) == fold(static_cast<char32_t>(term[k]));
				if (ok && boundary(i + term.size())) {
					end = i + term.size();
					break;
				}
			}
		}
		//カタカナの語と ```
		if (!end) {
			for (const auto& k : katakana_cps) {
				if (i + k.size() <= n && std::equal(k.begin(), k.end(), cps.begin() + static_cast<std::ptrdiff_t>(i))) {
					end = i + k.size();
					break;
				}
			}
		}
		//<\/?[a-z][^>]*>
		if (!end && cps[i] == '<') {
			std::size_t j = i + 1;
			if (j < n && cps[j] == '/') ++j;
			if (j < n && fold(cps[j]) >= 'a' && fold(cps[j]) <= 'z') {
				++j;
				while (j < n && cps[j] != '>') ++j;
				if (j < n) end = j + 1;
			}
		}
		if (end) {
			const std::string term = from_code_points(cps, i, end);
			if (seen.insert(term).second) found.push_back(term);
			i = end;
		} else {
			++i;
		}
	}
	return found;
}

void manual_language_issues(const Json& doc, zod::Context& ctx) {
	std::vector<std::string> parts = { doc.at("title").get<std::string>(), doc.at("purpose").get<std::string>() };
	for (const Json& s : doc.at("sections")) {
		parts.push_back(s.at("heading").get<std::string>());
		parts.push_back(s.at("text").get<std::string>());
	}
	const Json& diagram = doc.at("diagram");
	parts.push_back(diagram.at("caption").get<std::string>());
	for (const Json& step : diagram.at("steps")) {
		parts.push_back(step.at("label").get<std::string>());
		for (const Json& b : step.at("branches")) {
			parts.push_back(b.at("condition").get<std::string>());
			parts.push_back(b.at("result").get<std::string>());
		}
	}
	for (const std::string& term : language_terms(lapilli::text::js_join(parts, "\n"))) ctx.add("「" + term + "」を身近な言葉に置き換えてください。");
}

//--- lib/manual-input.ts (上限は lib/manual-limits.ts) ---

zod::SchemaPtr sentence(double max) { return zod::string()->trim()->min(1)->max(1200)->max(max); }

const zod::Schema& manual_save_schema() {
	using namespace zod;
	static const auto schema = [] {
		const auto document = super_refine(object({
			{ "title", sentence(100) },
			{ "purpose", sentence(1200) },
			{ "sections", array(object({ { "heading", sentence(100) }, { "text", sentence(1200) } })->strict(), 1, 12) },
			{ "diagram", object({
				{ "caption", sentence(300) },
				{ "steps", array(object({
					{ "label", sentence(200) },
					{ "branches", array(object({ { "condition", sentence(150) }, { "result", sentence(250) } })->strict(), std::nullopt, 4) },
				})->strict(), 2, 12) },
			})->strict() },
		})->strict(), manual_language_issues);
		return object({
			{ "expectedRevision", number()->int_()->positive() },
			{ "basis", enum_({ "saved", "proposal" }) },
			{ "document", document },
		})->strict();
	}();
	return *schema;
}

//--- lib/manual-sources.ts ---

struct ManualSpec {
	std::string digest;
	Json material;
};

//readManualSpec: 断片 (fragment:<id>) か要件。材料の JSON の sha256 で版を見る
ManualSpec read_manual_spec(Connection& db, const std::string& pid, const std::string& id) {
	if (lapilli::text::starts_with(id, "fragment:")) {
		auto stmt = db.prepare(db::select_from(db::spec_fragments()) +
			" WHERE (\"spec_fragments\".\"id\" = ? AND \"spec_fragments\".\"project_id\" = ?) LIMIT ?");
		stmt.bind_all(id.substr(9), pid, 1);
		const auto row = stmt.first([](const db::Row& r) { return db::read_row(r, db::spec_fragments()); });
		if (!row) throw AppError::not_found("manual_spec_not_found");
		Json material = Json::object();
		for (const char* key : { "content", "revision", "implementationState", "implementationEvidence" }) material[key] = row->at(key);
		return { sha256_hex(lapilli::json::stringify(material)), material };
	}
	auto stmt = db.prepare(db::select_from(db::specs()) +
		" WHERE (\"specs\".\"id\" = ? AND \"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL) LIMIT ?");
	stmt.bind_all(id, pid, 1);
	const auto spec = stmt.first([](const db::Row& r) { return db::read_row(r, db::specs()); });
	if (!spec) throw AppError::not_found("manual_spec_not_found");
	Json acceptance = Json::array();
	auto acc = db.prepare(db::select_from(db::spec_acceptance()) + " WHERE \"spec_acceptance\".\"spec_id\" = ? ORDER BY \"spec_acceptance\".\"id\"");
	acc.bind_all(id);
	acc.for_each([&](const db::Row& r) {
		const Json a = db::read_row(r, db::spec_acceptance());
		if (a.at("enabled").is_boolean() && a.at("enabled").get<bool>()) acceptance.push_back(Json{ { "text", a.at("text") }, { "kind", a.at("kind") } });
	});
	Json material = Json::object();
	for (const char* key : { "title", "description", "version", "status", "preconditions", "postconditions" }) material[key] = spec->at(key);
	material["acceptance"] = std::move(acceptance);
	return { sha256_hex(lapilli::json::stringify(material)), material };
}

//loadManualSkill: skills/feature-manual/SKILL.md の sha256
std::string skill_digest(const AppContext& app) {
	if (!app.repo_root) throw std::runtime_error("repo root unknown");
	std::ifstream in(*app.repo_root / "skills" / "feature-manual" / "SKILL.md", std::ios::binary);
	if (!in) throw std::runtime_error("SKILL.md unreadable");
	std::ostringstream text;
	text << in.rdbuf();
	return sha256_hex(lapilli::text::sanitize_utf8(text.str()));
}

const Json* prop(const Json& value, const char* key) {
	if (!value.is_object()) return nullptr;
	const auto it = value.find(key);
	return it == value.end() ? nullptr : &*it;
}

bool same_string(const Json* a, const Json* b) { return a && b && a->is_string() && b->is_string() && *a == *b; }

//manualFreshness: 読めない根拠は current にしない
std::string manual_freshness(const AppContext& app, Connection& db, const std::string& pid, const Json& source) {
	try {
		const Json* spec_id = prop(source, "specId");
		if (!spec_id || !spec_id->is_string()) return "unavailable";
		const ManualSpec spec = read_manual_spec(db, pid, spec_id->get<std::string>());
		const Json spec_digest(spec.digest), skill(skill_digest(app));
		return same_string(&spec_digest, prop(source, "specDigest")) && same_string(&skill, prop(source, "skillDigest")) ? "current" : "outdated";
	} catch (...) {
		return "unavailable";
	}
}

bool js_truthy(const Json* v) {
	if (!v || v->is_null()) return false;
	if (v->is_boolean()) return v->get<bool>();
	if (v->is_number()) return v->get<double>() != 0;
	if (v->is_string()) return !v->get_ref<const std::string&>().empty();
	return true;
}

//a !== b (object・配列は別物)
bool js_differs(const Json* a, const Json* b) {
	if (!a || !b) return a != b;
	if (a->is_object() || a->is_array() || b->is_object() || b->is_array()) return true;
	if (a->is_number() && b->is_number()) return a->get<double>() != b->get<double>();
	return *a != *b;
}

//--- routes/manuals.ts ---

std::optional<Json> find_manual(Connection& db, const std::string& pid, const std::string& id) {
	auto stmt = db.prepare(db::select_from(db::feature_manuals()) +
		" WHERE (\"feature_manuals\".\"project_id\" = ? AND \"feature_manuals\".\"id\" = ?) LIMIT ?");
	stmt.bind_all(pid, id, 1);
	return stmt.first([](const db::Row& r) { return db::read_row(r, db::feature_manuals()); });
}

Json view_manual(const AppContext& app, Connection& db, const Json& row, bool can_edit) {
	const Json& payload = row.at("payload");
	const Json* published = prop(payload, "publishedSource");
	const Json* source = prop(payload, "source");
	//publishedSource ?? source
	const Json* basis = published && !published->is_null() ? published : source;
	//根拠が無い (undefined・null) と manualFreshness の中で TypeError になり unavailable
	std::string freshness = basis && !basis->is_null()
		? manual_freshness(app, db, row.at("projectId").get<std::string>(), *basis)
		: "unavailable";
	if (freshness == "current" && js_truthy(published)) {
		if (!source || source->is_null()) throw std::runtime_error("Cannot read properties of undefined (reading 'implementationDigest')");
		if (js_differs(prop(*basis, "implementationDigest"), prop(*source, "implementationDigest")) ||
			js_differs(prop(*basis, "specDigest"), prop(*source, "specDigest"))) {
			freshness = "outdated";
		}
	}
	Json out = Json::object();
	out["id"] = row.at("id");
	out["projectId"] = row.at("projectId");
	out["revision"] = row.at("revision");
	out["updatedAt"] = row.at("updatedAt");
	out["freshness"] = freshness;
	//undefined のキーは JSON に出ない
	if (const Json* d = prop(payload, "document")) out["document"] = *d;
	if (can_edit) {
		for (const char* key : { "proposal", "source", "publishedSource" })
			if (const Json* v = prop(payload, key)) out[key] = *v;
	}
	return out;
}

//router.use: requireRole(VIEW) と project の存在確認。役割を返す
std::string enter_manuals(Connection& db, const std::string& pid) {
	const std::string role = require_role(db, pid, all_roles());
	require_live_project(db, pid);
	return role;
}

void require_integer_page(const Page& page) {
	if (std::trunc(page.limit) != page.limit || std::trunc(page.offset) != page.offset) throw AppError::bad_request("invalid_page");
}

Reply list_sources(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_manuals(db, pid), edit_roles());
	const Page page = parse_pagination(ctx);
	require_integer_page(page);
	Json items = Json::array();
	std::size_t rows = 0;
	if (hono_query(ctx.raw_query, "kind").value_or("") == "fragment") {
		auto stmt = db.prepare("SELECT \"id\", \"content\" FROM \"spec_fragments\" WHERE \"spec_fragments\".\"project_id\" = ? "
			"ORDER BY \"spec_fragments\".\"id\" LIMIT ? OFFSET ?");
		stmt.bind_text(1, pid);
		bind_number(stmt, 2, page.limit + 1);
		bind_number(stmt, 3, page.offset);
		stmt.for_each([&](const db::Row& row) {
			if (++rows > page.limit) return;
			items.push_back(Json{ { "id", "fragment:" + std::string(row.text(0)) },
				{ "title", lapilli::text::js_slice(row.text(1), 0, 80) + "（断片）" } });
		});
	} else {
		auto stmt = db.prepare("SELECT \"id\", \"title\" FROM \"specs\" WHERE (\"specs\".\"project_id\" = ? AND \"specs\".\"deleted_at\" IS NULL) "
			"ORDER BY \"specs\".\"id\" LIMIT ? OFFSET ?");
		stmt.bind_text(1, pid);
		bind_number(stmt, 2, page.limit + 1);
		bind_number(stmt, 3, page.offset);
		stmt.for_each([&](const db::Row& row) {
			if (++rows > page.limit) return;
			items.push_back(Json{ { "id", std::string(row.text(0)) }, { "title", std::string(row.text(1)) } });
		});
	}
	return json_reply(Json{ { "items", std::move(items) }, { "hasMore", rows > page.limit } });
}

Reply list_manuals(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_manuals(db, pid);
	const Page page = parse_pagination(ctx);
	require_integer_page(page);
	auto stmt = db.prepare(db::select_from(db::feature_manuals()) + " WHERE \"feature_manuals\".\"project_id\" = ? "
		"ORDER BY \"feature_manuals\".\"updated_at\" desc, \"feature_manuals\".\"id\" LIMIT ? OFFSET ?");
	stmt.bind_text(1, pid);
	bind_number(stmt, 2, page.limit + 1);
	bind_number(stmt, 3, page.offset);
	std::vector<Json> rows;
	stmt.for_each([&](const db::Row& row) { rows.push_back(db::read_row(row, db::feature_manuals())); });
	const bool can_edit = has_role(edit_roles(), role);
	Json items = Json::array();
	for (std::size_t i = 0; i < rows.size() && static_cast<double>(i) < page.limit; ++i) {
		const Json& payload = rows[i].at("payload");
		const Json* document = prop(payload, "document");
		if (!can_edit && !js_truthy(document)) continue;
		//(document ?? proposal).title
		const Json* shown = document && !document->is_null() ? document : prop(payload, "proposal");
		if (!shown || shown->is_null()) throw std::runtime_error("Cannot read properties of null (reading 'title')");
		const Json* title = prop(*shown, "title");
		Json item = Json::object();
		item["id"] = rows[i].at("id");
		if (title) item["title"] = *title;
		item["published"] = js_truthy(document);
		items.push_back(std::move(item));
	}
	Json body = Json::object();
	body["canEdit"] = can_edit;
	body["hasMore"] = static_cast<double>(rows.size()) > page.limit;
	body["items"] = std::move(items);
	return json_reply(body);
}

Reply get_manual(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	const std::string role = enter_manuals(db, pid);
	const auto row = find_manual(db, pid, path_param(ctx, "id"));
	const bool can_edit = has_role(edit_roles(), role);
	if (!row || (!can_edit && !js_truthy(prop(row->at("payload"), "document")))) throw AppError::not_found("manual_not_found");
	Json body = Json::object();
	body["manual"] = view_manual(app, db, *row, can_edit);
	body["canEdit"] = can_edit;
	return json_reply(body);
}

Reply save_manual(const AppContext& app, RequestContext& ctx) {
	auto lease = open_db(app);
	Connection& db = *lease;
	const std::string pid = path_param(ctx, "pid");
	require_edit(enter_manuals(db, pid), edit_roles());
	enforce_body_limit(ctx, 100000);
	const Json input = parse_body(ctx, manual_save_schema(), "invalid_manual_document");
	const std::string id = path_param(ctx, "id");
	const auto row = find_manual(db, pid, id);
	if (!row) throw AppError::not_found("manual_not_found");
	const Json& payload = row->at("payload");
	const Json* basis = prop(payload, input.at("basis") == "saved" ? "publishedSource" : "source");
	if (!js_truthy(basis)) throw AppError::conflict("manual_basis_missing");
	if (manual_freshness(app, db, pid, *basis) != "current") throw AppError::conflict("manual_source_changed");
	//{ ...payload, document, publishedSource: basis }
	Json next = payload.is_object() ? payload : Json::object();
	const Json basis_copy = *basis;
	next["document"] = input.at("document");
	next["publishedSource"] = basis_copy;
	const double expected = input.at("expectedRevision").get<double>();
	//persistManual: 版一致と project が生きていることを 1 文で確かめる
	auto update = db.prepare("UPDATE feature_manuals SET payload=?::jsonb,revision=revision+1,updated_at=? WHERE id=? AND project_id=? AND revision=? "
		"AND EXISTS(SELECT 1 FROM projects WHERE id=? AND deleted_at IS NULL) RETURNING id");
	update.bind_text(1, lapilli::json::stringify(next));
	update.bind_text(2, now_timestamp());
	update.bind_text(3, id);
	update.bind_text(4, pid);
	bind_number(update, 5, expected);
	update.bind_text(6, pid);
	std::size_t changes = 0;
	update.for_each([&](const db::Row&) { ++changes; });
	if (changes != 1) throw AppError::conflict("manual_revision_conflict");
	record_audit(db, { pid, "manual.save", "manual", id, Json{ { "revision", Json(expected + 1) } } });
	Json body = Json::object();
	body["id"] = id;
	body["revision"] = Json(expected + 1);
	return json_reply(body);
}

}

std::vector<portus::RouteDef> manual_routes(const AppContext& app) {
	std::vector<portus::RouteDef> r;
	const std::string base = "/api/projects/{pid}/manuals";
	r.emplace_back("GET", base + "/sources", [&app](RequestContext& ctx) { return list_sources(app, ctx); });
	r.emplace_back("GET", base, [&app](RequestContext& ctx) { return list_manuals(app, ctx); });
	r.emplace_back("GET", base + "/{id}", [&app](RequestContext& ctx) { return get_manual(app, ctx); });
	r.emplace_back("PUT", base + "/{id}", [&app](RequestContext& ctx) { return save_manual(app, ctx); });
	return r;
}

}
