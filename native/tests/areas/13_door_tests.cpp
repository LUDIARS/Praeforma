// Domain: declared-frontend
//画面の口と、UX・原則・仕様の操作。本物の Postgres で、画面と同じ頼み方をする
#include <memory>

#include "../test_db.hpp"
#include "pf/areas/a13_frontend/door.hpp"
#include "pf/auth/identity.hpp"
#include "pf/http/app.hpp"

using namespace pf::frontend;
namespace http = pf::http;

namespace {

http::AppContext context(pf::db::Connection& db, const std::string& url) {
	db.exec("TRUNCATE projects, specs, domains CASCADE");
	db.exec("INSERT INTO projects(id, name, org_id, owner_user_id) VALUES('p1', '企画', 'local', 'u1'), ('p2', 'ほかの企画', 'local', 'u2')");
	db.exec("INSERT INTO project_members(id, project_id, user_id, role) VALUES('m1', 'p1', 'u1', 'owner'), ('m2', 'p1', 'u3', 'viewer'), ('m3', 'p2', 'u2', 'owner')");
	db.exec("INSERT INTO specs(id, project_id, code, title, created_by) VALUES('s1', 'p1', 'S-1', '仕様 1', 'u1'), ('s2', 'p1', 'S-2', '仕様 2', 'u1')");
	db.exec("INSERT INTO spec_fragments(id, project_id, content, source, source_event_id, created_by) VALUES('f1', 'p1', '断片', 'user', 'e1', 'u1')");
	http::AppContext app;
	app.pool = std::make_shared<pf::db::Pool>(url);
	app.db = { true, std::nullopt };
	return app;
}

//1 人の画面
class Screen {
public:
	Screen(Door& door, std::string who) : door_(door), who_(std::move(who)) {
		const Answer hello = ask("connect", Json{ { "contract", kContract } });
		CHECK_EQ(hello.status, 200);
		session_ = hello.body["session"];
	}
	Answer ask(const std::string& verb, const Json& body) {
		const pf::auth::IdentityScope scope(pf::auth::Identity{ .user_id = who_, .role = "member", .display_name = std::nullopt, .project_key = std::nullopt });
		return door_.handle(verb, body, who_);
	}
	Json read(const std::string& op, const Json& input = Json::object()) {
		const Answer told = ask("sync", Json{ { "session", session_ }, { "reads", Json::array({ Json{ { "key", "a" }, { "op", op }, { "input", input } } }) } });
		if (!told.body.contains("results")) return told.body;
		const Json one = told.body["results"][0];
		return one.contains("data") ? one["data"] : one;
	}
	Json act(const std::string& op, const Json& input, const std::string& request = "") {
		return ask("act", Json{ { "session", session_ }, { "requestId", request.empty() ? "r" + std::to_string(++count_) + who_ : request }, { "op", op }, { "input", input } }).body;
	}
	std::string session() const { return session_; }

private:
	Door& door_;
	std::string who_;
	std::string session_;
	int count_ = 0;
};

Json stage(const std::string& name, int valence) { return Json{ { "project", "p1" }, { "name", name }, { "valence", valence }, { "emotion", "気持ち" } }; }

}

DB_TEST_CASE("UX: 場面を足し、直し、並べ替え、感情曲線の読み取りを出す") {
	const auto app = context(db, pf_test::database_url());
	Door door(app, [] { return std::int64_t{ 1000 }; });
	Screen me(door, "u1");
	const std::string a = me.act("ux.stage.save", stage("出会う", -3))["id"], b = me.act("ux.stage.save", stage("慣れる", 4))["id"];
	me.act("ux.stage.save", stage("終わる", 1));
	Json ux = me.read("ux.show");	//project を省くと、自分が見てよい中で最後に動いた物
	CHECK_EQ(ux["project"]["id"], Json("p1"));
	CHECK_EQ(ux["curve"]["peak"]["name"], Json("慣れる"));
	CHECK_EQ(ux["curve"]["low"]["name"], Json("出会う"));
	CHECK_EQ(ux["curve"]["drop"]["by"], Json(3));
	CHECK(!ux["curve"].contains("off"));
	CHECK_EQ(ux["counts"]["without_principle"], Json(3));
	CHECK_EQ(me.act("ux.stage.move", Json{ { "project", "p1" }, { "id", b }, { "way", "up" } })["moved"], Json(true));
	CHECK_EQ(me.act("ux.stage.move", Json{ { "project", "p1" }, { "id", b }, { "way", "up" } })["moved"], Json(false));
	Json edit = stage("慣れる", 4);
	edit.update(Json{ { "id", b }, { "revision", 1 }, { "observed", -1 } });
	CHECK_EQ(me.act("ux.stage.save", edit)["id"], Json(b));
	CHECK_EQ(me.act("ux.stage.save", edit)["error"], Json("changed_by_other"));	//見ていた版が古い
	ux = me.read("ux.show", Json{ { "project", "p1" } });
	CHECK_EQ(ux["stages"][0]["id"], Json(b));
	CHECK_EQ(ux["curve"]["off"]["observed"], Json(-1));
	edit["observed"] = nullptr;
	edit["revision"] = 2;
	me.act("ux.stage.save", edit);
	CHECK(me.read("ux.show")["stages"][0]["observed"].is_null());
	CHECK_EQ(me.act("ux.stage.save", stage("外れ", 6))["error"], Json("valence_out_of_range"));
	CHECK_EQ(me.act("ux.stage.remove", Json{ { "project", "p1" }, { "id", a } })["removed"], Json(true));
}

DB_TEST_CASE("原則: 根拠の場面があれば採用でき、仕様の印が変わりに付いてくる") {
	const auto app = context(db, pf_test::database_url());
	Door door(app, [] { return std::int64_t{ 1000 }; });
	Screen me(door, "u1");
	const std::string ground = me.act("ux.stage.save", stage("出会う", -3))["id"];
	Json draft{ { "project", "p1" }, { "code", "P1" }, { "title", "戻れる" }, { "statement", "2 回で戻れる" } };
	const std::string id = me.act("principles.save", draft)["id"];
	const Json it{ { "project", "p1" }, { "id", id } };
	CHECK_EQ(me.act("principles.save", draft)["error"], Json("code_taken"));
	CHECK_EQ(me.act("principles.adopt", it)["error"], Json("principle_without_stage"));
	const Json link{ { "project", "p1" }, { "spec", "s1" }, { "principle", id }, { "stance", "follows" } };
	CHECK_EQ(me.act("specs.follow", link)["error"], Json("principle_not_adopted"));
	draft.update(Json{ { "id", id }, { "stages", Json::array({ ground }) } });
	me.act("principles.save", draft);
	CHECK_EQ(me.act("principles.adopt", it)["state"], Json("adopted"));
	CHECK_EQ(me.act("principles.save", draft)["error"], Json("adopted_principle_is_fixed"));
	CHECK_EQ(me.read("principles.list")["principles"][0]["no_spec"], Json(true));
	CHECK_EQ(me.act("specs.follow", link)["linked"], Json(true));
	Json other = link;
	other.update(Json{ { "spec", "s2" }, { "stance", "conflicts" }, { "note", "逆の動き" } });
	me.act("specs.follow", other);

	const auto marks = [&] {
		std::map<std::string, std::string> out;
		const Json page = me.read("specs.list");
		for (const Json& spec : page["specs"]) out[spec["id"]] = spec["mark"];
		return out;
	};
	CHECK_EQ(marks().at("s1"), std::string("follows"));
	CHECK_EQ(marks().at("s2"), std::string("conflicts"));
	CHECK_EQ(me.read("specs.show", Json{ { "id", "s1" } })["spec"]["principles"][0]["stages"][0]["name"], Json("出会う"));
	//仕様が変わると見直しになり、決め直すと戻る
	db.exec("UPDATE specs SET version = version + 1 WHERE id = 's1'");
	CHECK_EQ(marks().at("s1"), std::string("stale"));
	me.act("specs.follow", link);
	CHECK_EQ(marks().at("s1"), std::string("follows"));
	//原則を下書きへ戻しても見直しになる
	me.act("principles.reopen", it);
	CHECK_EQ(marks().at("s1"), std::string("stale"));
	me.act("principles.adopt", it);
	me.act("specs.unfollow", Json{ { "project", "p1" }, { "spec", "s1" }, { "principle", id } });
	CHECK_EQ(marks().at("s1"), std::string("none"));
	CHECK_EQ(me.act("principles.retire", it)["state"], Json("retired"));
	CHECK_EQ(me.act("principles.remove", it)["error"], Json("adopted_principle_is_fixed"));
	const Json fragments = me.read("fragments.list");
	CHECK_EQ(fragments["counts"]["pending"], Json(1));
	CHECK_EQ(fragments["fragments"][0]["state"], Json("pending"));
}

DB_TEST_CASE("役割: 見るだけの人は書けず、ほかの企画は見えない") {
	const auto app = context(db, pf_test::database_url());
	Door door(app, [] { return std::int64_t{ 1000 }; });
	Screen viewer(door, "u3"), other(door, "u2"), nobody(door, "u9");
	CHECK_EQ(viewer.read("ux.show")["can_edit"], Json(false));
	CHECK_EQ(viewer.act("ux.stage.save", stage("足す", 0))["error"], Json("role_required"));
	CHECK_EQ(other.read("specs.list", Json{ { "project", "p1" } })["error"], Json("role_required"));
	CHECK_EQ(other.read("projects.list")["projects"].size(), std::size_t{ 1 });
	CHECK_EQ(nobody.read("ux.show")["error"], Json("no_project"));
	//ほかの企画の場面を、根拠にも、直す相手にもできない
	const std::string theirs = other.act("ux.stage.save", Json{ { "project", "p2" }, { "name", "よそ" }, { "valence", 0 } })["id"];
	Screen me(door, "u1");
	CHECK_EQ(me.act("principles.save", Json{ { "project", "p1" }, { "code", "X" }, { "title", "x" }, { "statement", "x" }, { "stages", Json::array({ theirs }) } })["error"], Json("stage_not_found"));
	CHECK_EQ(me.act("ux.stage.remove", Json{ { "project", "p1" }, { "id", theirs } })["error"], Json("stage_not_found"));
	//個人用モードでなければ、リポの中身は見せない
	CHECK_EQ(me.read("scenes.services")["error"], Json("scenes_are_local_only"));
}

DB_TEST_CASE("口: 接続、回数、一覧、入力の形、1 回限り") {
	const auto app = context(db, pf_test::database_url());
	std::int64_t now = 1000;
	Door door(app, [&] { return now; });
	Screen me(door, "u1"), other(door, "u3");
	CHECK_EQ(me.ask("connect", Json{ { "contract", "praeforma-front/0" } }).body["error"], Json("contract_not_supported"));
	const auto sync = [&](const Json& reads, const Json& known = Json::object()) { return me.ask("sync", Json{ { "session", me.session() }, { "reads", reads }, { "known", known } }); };
	const Json one{ { "key", "a" }, { "op", "projects.list" } };
	const Json first = sync(Json::array({ one })).body["results"][0];
	CHECK_EQ(first["state"], Json("changed"));
	CHECK_EQ(sync(Json::array({ one }), Json{ { "a", first["mark"] } }).body["results"][0]["state"], Json("same"));
	CHECK_EQ(sync(Json::array({ Json{ { "key", "a" }, { "op", "ux.stage.save" } } })).status, 403);
	CHECK_EQ(sync(Json::array({ Json{ { "key", "a" }, { "op", "ux.show" }, { "input", Json{ { "who", "u1" } } } } })).status, 400);
	CHECK_EQ(sync(Json::array()).status, 400);
	//ほかの人の接続は使えない
	CHECK_EQ(other.ask("sync", Json{ { "session", me.session() }, { "reads", Json::array({ one }) } }).body["error"], Json("not_connected"));
	//同じ requestId は 1 回だけ。中身が違えば断る
	const Json id = me.act("ux.stage.save", stage("場面", 1), "same")["id"];
	const Json again = me.act("ux.stage.save", stage("場面", 1), "same");
	CHECK_EQ(again["id"], id);
	CHECK_EQ(again["repeated"], Json(true));
	CHECK_EQ(me.act("ux.stage.save", stage("別", 1), "same")["error"], Json("request_id_reused"));
	CHECK_EQ(me.read("ux.show")["stages"].size(), std::size_t{ 1 });
	Json last;
	for (int i = 0; i < 80; ++i) last = sync(Json::array({ one })).body;
	CHECK_EQ(last["error"], Json("too_fast"));
	now += 60LL * 60'000 + 1;
	CHECK_EQ(sync(Json::array({ one })).body["error"], Json("not_connected"));
	CHECK_EQ(me.ask("close", Json{ { "session", "ui_none" } }).body["closed"], Json(false));
}

DB_TEST_CASE("会話: 同じ読取台帳、役割、提案の番号を保つ") {
    const auto app = context(db, pf_test::database_url());
    db.exec("INSERT INTO spec_conversations(id,project_id,target_kind,target_id,title,created_by) VALUES ('c1','p1','project','p1','会話','u1')");
    db.exec(R"(INSERT INTO spec_messages(id,conversation_id,role,content,proposals,applied) VALUES ('msg1','c1','assistant','返事','[{"kind":"spec","title":"T","description":"D","applied":true}]'::jsonb,true))");
    Door door(app, [] { return std::int64_t{ 1000 }; });
    Screen me(door, "u1"), viewer(door, "u3"), other(door, "u2");
    const Json target{ { "project", "p1" }, { "target_kind", "project" }, { "target_id", "p1" } };
    const Json view = me.read("talk.show", target);
    CHECK_EQ(view["conversation"]["id"], Json("c1"));
    CHECK_EQ(view["messages"][0]["content"], Json("返事"));
    CHECK(!view["messages"][0].contains("proposals"));
    const Json proposals = me.read("talk.proposals", target);
    CHECK_EQ(proposals["items"][0]["index"], Json(0));
    CHECK_EQ(proposals["items"][0]["key"], Json("msg1:0"));
    CHECK_EQ(proposals["items"][0]["applied"], Json(true));
    CHECK_EQ(viewer.read("talk.proposals", target), proposals);
    CHECK_EQ(viewer.read("talk.show", target), view);
    CHECK_EQ(other.read("talk.proposals", target)["error"], Json("role_required"));
    CHECK_EQ(me.act("talk.proposals", target)["error"], Json("operation_not_listed"));
    Json absent = target;
    absent["target_id"] = "missing";
    CHECK(me.read("talk.show", absent)["conversation"].is_null());
    CHECK(me.read("talk.proposals", absent)["items"].empty());
    CHECK_EQ(me.read("talk.proposals", target), proposals);
}

DB_TEST_CASE("修正指摘の移動: 所有者と閲覧者の権限、他企画拒否、読取専用") {
	const auto app = context(db, pf_test::database_url());
	db.exec(R"(INSERT INTO spec_revision_tasks(id,project_id,source,source_event_id,title,app,payload,payload_sha256,annotation_count,revision,created_by,created_at,updated_at)
	VALUES ('r1','p1','live-review','evt1','指摘','{}','{"annotations":[{"id":"a","kind":"layout","shotId":"s","target":{"kind":"button","label":"戻る","id":"w"},"rect":[100,200,300,400],"toRect":[110,190,300,402]}],"shots":[{"id":"s"}]}','fixture',1,3,'u1','2027-01-01T00:00:00Z','2027-01-01T00:00:00Z'))");
	Door door(app, [] { return std::int64_t{ 1000 }; });
	Screen me(door, "u1"), viewer(door, "u3"), other(door, "u2");
	const Json target{ { "project", "p1" }, { "id", "r1" } };
	const Json moves = me.read("revisions.moves", target);
	CHECK_EQ(moves["revision"], Json(3));
	CHECK_EQ(moves["canApply"], Json(true));
	CHECK_EQ(moves["items"][0]["state"], Json("blocked"));
	CHECK_EQ(moves["items"][0]["annotation"], Json("a"));
	CHECK_EQ(moves["items"][0]["difference"], Json("Δx +10 / Δy -10 / Δw 0 / Δh +2"));
	CHECK_EQ(viewer.read("revisions.moves", target)["canApply"], Json(false));
	CHECK_EQ(other.read("revisions.moves", target)["error"], Json("role_required"));
	CHECK_EQ(other.read("revisions.moves", Json{ { "project", "p2" }, { "id", "r1" } })["error"], Json("revision_task_not_found"));
	CHECK_EQ(me.act("revisions.moves", target)["error"], Json("operation_not_listed"));
	CHECK_EQ(me.read("revisions.moves", target), moves);
}

PF_TEST_MAIN()
