// Domain: screen-flow
#include "pf/areas/a06_conversations/apply.hpp"

#include <cmath>

#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a06_conversations/js_value.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/routes/transition_schemas.hpp"
#include "pf/routes/write_core.hpp"

namespace pf::conversations {

using db::Connection;
using http::AppError;
using http::new_ulid;
using lapilli::Json;

namespace {

//採番がぶつかったとき (uq_specs_project_code) に採番からやり直す回数
constexpr int kSpecCodeAttempts = 5;

//名前を bind にすると、std::optional の引数から std::bind が選ばれて何も渡らない
void bind_param(db::Statement& stmt, int index, const std::optional<std::string>& value) {
	if (value) stmt.bind_text(index, *value);
	else stmt.bind_null(index);
}
std::optional<std::string> value_or_null(const Json& p, const char* key) {
	const Json* v = present(p, key);
	return v ? pg_value(*v) : std::nullopt;
}
Json value_or(const Json& p, const char* key, const char* fallback) {
	const Json* v = present(p, key);
	return v ? *v : Json(fallback);
}

bool exists(Connection& db, const std::string& sql, const std::string& id, const std::string& pid) {
	auto stmt = db.prepare(sql + " LIMIT ?");
	stmt.bind_all(id, pid, 1);
	return stmt.first([](const db::Row&) { return true; }).has_value();
}
bool live_layout(Connection& db, const std::string& id, const std::string& pid) {
	return exists(db, "SELECT \"id\" FROM \"layouts\" WHERE (\"id\" = ? AND \"project_id\" = ? AND \"deleted_at\" IS NULL)", id, pid);
}

//紐づけ先が本当にこの project のものか。LLM が履歴の中の他の project の id を復唱しても、またいで書けないようにする
void assert_target_in_project(Connection& db, const std::string& pid, const Json& kind, const Json& id) {
	const std::string name = kind.is_string() ? kind.get<std::string>() : std::string();
	const std::string ref = pg_value(id).value_or("");
	bool found = false;
	if (name == "project") found = id == pid;
	else if (name == "domain") found = exists(db, "SELECT \"id\" FROM \"domains\" WHERE (\"id\" = ? AND \"project_id\" = ?)", ref, pid);
	else if (name == "layout") found = live_layout(db, ref, pid);
	else if (name == "transition") found = exists(db, "SELECT \"id\" FROM \"transitions\" WHERE (\"id\" = ? AND \"project_id\" = ?)", ref, pid);
	else if (name == "object") {
		//会話の文脈では配置 (layout_objects.id) を指すが、objects.id も受ける
		auto placement = db.prepare("SELECT \"object_id\" FROM \"layout_objects\" WHERE \"id\" = ? LIMIT ?");
		placement.bind_all(ref, 1);
		const auto object_id = placement.first([](const db::Row& row) { return std::string(row.text(0)); });
		found = exists(db, "SELECT \"id\" FROM \"objects\" WHERE (\"id\" = ? AND \"project_id\" = ?)", object_id.value_or(ref), pid);
	} else throw AppError::bad_request("proposal_target_kind_unknown");
	if (!found) throw AppError::bad_request("proposal_target_not_in_project");
}

std::string select_next_spec_code(Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT \"code\" FROM \"specs\" WHERE (\"project_id\" = ? AND \"code\" LIKE ?)");
	stmt.bind_all(pid, "SF-%");
	std::vector<std::string> codes;
	stmt.for_each([&](const db::Row& row) { codes.emplace_back(row.text(0)); });
	return next_spec_code(codes);
}

std::string apply_spec(Connection& db, const std::string& pid, const std::string& user_id, const Json& p) {
	const Json* raw_title = present(p, "title");
	if (raw_title && !raw_title->is_string()) throw JsTypeError("p.title?.trim");
	const std::string title = raw_title ? lapilli::text::js_trim(raw_title->get_ref<const std::string&>()) : std::string();
	if (title.empty()) throw AppError::bad_request("proposal_spec_title_required");
	const Json* target = present(p, "target");
	const Json* target_id = target ? present(*target, "id") : nullptr;
	const Json* target_kind = target ? present(*target, "kind") : nullptr;
	const bool targeted = truthy(target_id) && truthy(target_kind);
	if (targeted) assert_target_in_project(db, pid, *target_kind, *target_id);
	const Json* acceptance = present(p, "acceptance");
	if (acceptance && !acceptance->is_array()) throw JsTypeError("(p.acceptance ?? []).filter");
	std::vector<std::string> texts;
	for (const Json& a : acceptance ? *acceptance : Json::array()) {
		if (!a.is_string()) continue;
		const std::string text = lapilli::text::js_trim(a.get_ref<const std::string&>());
		if (!text.empty()) texts.push_back(lapilli::text::js_slice(text, 0, 2000));
	}
	const std::string sid = new_ulid();
	//仕様、紐づけ先、受け入れ条件を 1 つにまとめて書く
	const auto write = [&](const std::string& code) {
		auto spec = db.prepare("INSERT INTO \"specs\" (\"id\", \"project_id\", \"code\", \"title\", \"description\", \"priority\", \"category\", "
			"\"preconditions\", \"postconditions\", \"status\", \"created_by\") VALUES (?, ?, ?, ?, ?, ?, ?, '[]', '[]', 'draft', ?)");
		spec.bind_text(1, sid);
		spec.bind_text(2, pid);
		spec.bind_text(3, code);
		spec.bind_text(4, lapilli::text::js_slice(title, 0, 200));
		bind_param(spec, 5, value_or_null(p, "description"));
		bind_param(spec, 6, pg_value(value_or(p, "priority", "should")));
		bind_param(spec, 7, pg_value(value_or(p, "category", "behavior")));
		spec.bind_text(8, user_id);
		spec.run();
		if (targeted) {
			auto link = db.prepare("INSERT INTO \"spec_targets\" (\"spec_id\", \"kind\", \"ref_id\") VALUES (?, ?, ?)");
			link.bind_text(1, sid);
			bind_param(link, 2, pg_value(*target_kind));
			bind_param(link, 3, pg_value(*target_id));
			link.run();
		}
		if (texts.empty()) return;
		std::string sql = "INSERT INTO \"spec_acceptance\" (\"id\", \"spec_id\", \"ordinal\", \"text\", \"level\", \"expression\", \"kind\", \"enabled\") VALUES ";
		for (std::size_t i = 0; i < texts.size(); ++i) sql += std::string(i ? ", " : "") + "(?, ?, ?, ?, 'manual', NULL, 'positive', true)";
		auto insert = db.prepare(sql);
		int column = 1;
		for (std::size_t i = 0; i < texts.size(); ++i) {
			insert.bind_text(column++, new_ulid());
			insert.bind_text(column++, sid);
			insert.bind_int64(column++, static_cast<std::int64_t>(i));
			insert.bind_text(column++, texts[i]);
		}
		insert.run();
	};
	for (int attempt = 1;; ++attempt) {
		try {
			const std::string code = select_next_spec_code(db, pid);
			routes::in_transaction(db, [&] { write(code); });
			return sid;
		} catch (const std::runtime_error& e) {
			if (attempt >= kSpecCodeAttempts || !db::is_unique_violation(e)) throw;
		}
	}
}

std::string apply_transition(Connection& db, const std::string& pid, const Json& p) {
	const Json* raw_trigger = present(p, "trigger");
	//TRIGGER_PATTERN.test は文字列にしてから当てる (["tap"] も当たる)
	const Json trigger = raw_trigger && routes::is_transition_trigger(to_js_string(*raw_trigger)) ? *raw_trigger : Json("tap");
	const Json condition = slice_head(present(p, "condition"), 500, "(p.condition ?? \"\").slice");
	//文字列でない id はどの画面にも当たらない (空文字も同じ)
	const auto layout_id = [&](const char* key) {
		const Json* v = present(p, key);
		return v && v->is_string() ? v->get<std::string>() : std::string();
	};
	const std::string from = layout_id("from_layout_id"), to = layout_id("to_layout_id");
	const Json* source = present(p, "source_object_id");
	routes::check_transition_refs(db, pid, from, truthy(source) ? pg_value(*source) : std::nullopt, to);
	const std::string id = new_ulid();
	auto insert = db.prepare("INSERT INTO \"transitions\" (\"id\", \"project_id\", \"from_layout_id\", \"source_object_id\", \"to_layout_id\", "
		"\"trigger\", \"condition\", \"label\", \"ordinal\") VALUES (?, ?, ?, ?, ?, ?, ?, ?, 0)");
	insert.bind_text(1, id);
	insert.bind_text(2, pid);
	insert.bind_text(3, from);
	bind_param(insert, 4, value_or_null(p, "source_object_id"));
	insert.bind_text(5, to);
	bind_param(insert, 6, pg_value(trigger));
	bind_param(insert, 7, pg_value(condition));
	bind_param(insert, 8, value_or_null(p, "label"));
	try {
		insert.run();
	} catch (const std::runtime_error& e) {
		if (db::is_unique_violation(e)) throw AppError::conflict("transition_exists");
		throw;
	}
	return id;
}

//UI 要素を 1 つ作って画面に置く (object + attrs + layout_objects)。戻り値は配置の id
std::string apply_object(Connection& db, const std::string& pid, const Json& p) {
	const std::string lid = value_or_null(p, "layout_id").value_or("");
	if (!live_layout(db, lid, pid)) throw AppError::bad_request("proposal_layout_not_found");
	const std::string domain_id = routes::require_ui_domain(db, pid);
	const std::string oid = new_ulid();
	const Json* raw_label = present(p, "label");
	if (raw_label && !raw_label->is_string()) throw JsTypeError("(p.label ?? \"\").trim");
	const Json* widget = present(p, "widget");
	Json label = raw_label ? lapilli::text::js_trim(raw_label->get_ref<const std::string&>()) : std::string();
	if (!truthy(&label)) label = truthy(widget) ? *widget : Json("widget");
	auto last = db.prepare("SELECT \"ordinal\" FROM \"layout_objects\" WHERE \"layout_id\" = ? ORDER BY \"ordinal\" DESC LIMIT ?");
	last.bind_all(lid, 1);
	const double ordinal = last.first([](const db::Row& row) { return row.number(0); }).value_or(-1) + 1;
	const std::string placement = new_ulid();
	routes::in_transaction(db, [&] {
		auto object = db.prepare("INSERT INTO \"objects\" (\"id\", \"project_id\", \"domain_id\", \"label\", \"placeholder_shape\", \"placeholder_color\") "
			"VALUES (?, ?, ?, ?, 'plane', '#4f7cff')");
		object.bind_all(oid, pid, domain_id);
		bind_param(object, 4, pg_value(slice_head(&label, 200, "label.slice")));
		object.run();
		auto attrs = db.prepare("INSERT INTO \"object_attrs\" (\"object_id\", \"key\", \"value\") VALUES (?, 'widget', ?), (?, 'label', ?), (?, 'action', ?)");
		attrs.bind_all(oid, lapilli::json::stringify(value_or(p, "widget", "custom")), oid, lapilli::json::stringify(label), oid,
			lapilli::json::stringify(value_or(p, "action", "none")));
		attrs.run();
		auto insert = db.prepare("INSERT INTO \"layout_objects\" (\"id\", \"layout_id\", \"object_id\", \"position\", \"rotation\", \"scale\", \"ordinal\") "
			"VALUES (?, ?, ?, '[0,0,0]', '[0,0,0]', '[1,1,1]', ?)");
		insert.bind_all(placement, lid, oid, ordinal);
		insert.run();
	});
	return placement;
}

}

Json ApplyResult::to_json() const {
	Json list = Json::array();
	for (const Applied& a : applied) list.push_back(Json{ { "index", a.index }, { "kind", a.kind }, { "id", a.id } });
	return Json{ { "applied", std::move(list) }, { "failed", failed ? Json{ { "index", failed->index }, { "error", failed->error } } : Json(nullptr) } };
}

const Json* proposal_at(const Json& proposals, double index) {
	return index < static_cast<double>(proposals.size()) ? &proposals[static_cast<std::size_t>(index)] : nullptr;
}

std::string next_spec_code(const std::vector<std::string>& codes) {
	double max = 0;
	for (const std::string& code : codes) {
		const double n = lapilli::js_math::js_to_number(lapilli::text::js_slice(code, 3));
		if (std::isfinite(n) && n > max) max = n;
	}
	std::string number = lapilli::json::number_to_js_string(max + 1);
	if (number.size() < 3) number.insert(0, 3 - number.size(), '0');
	return "SF-" + number;
}

ApplyResult apply_proposals(Connection& db, const std::string& pid, const std::string& user_id, const Json& proposals, const std::vector<double>& indices) {
	ApplyResult out;
	for (const double index : indices) {
		const Json* p = proposal_at(proposals, index);
		if (!truthy(p)) {
			out.failed = { index, "proposal_index_out_of_range" };
			return out;
		}
		const Json* raw_kind = present(*p, "kind");
		const std::string kind = raw_kind && raw_kind->is_string() ? raw_kind->get<std::string>() : std::string();
		try {
			std::string id;
			if (kind == "spec") id = apply_spec(db, pid, user_id, *p);
			else if (kind == "transition") id = apply_transition(db, pid, *p);
			else if (kind == "object") id = apply_object(db, pid, *p);
			else {
				out.failed = { index, "proposal_kind_unknown" };
				return out;
			}
			out.applied.push_back({ index, kind, id });
		} catch (const AppError& e) {
			out.failed = { index, e.error() };
			return out;
		} catch (const std::exception& e) {
			out.failed = { index, error_string(e) };
			return out;
		}
	}
	return out;
}

}
