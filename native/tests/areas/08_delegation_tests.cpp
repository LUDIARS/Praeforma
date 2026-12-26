// Domain: management-events
//Concordia への委託をサービス間の接続で出す・読む。Concordia は代役 (本物の接続を通す試験は 12_service_link_tests.cpp)
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "../check.hpp"
#include "../test_db.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a08_management/cc_client.hpp"
#include "pf/areas/a08_management/cc_delegation.hpp"
#include "pf/areas/a08_management/cc_routes.hpp"
#include "pf/http/app.hpp"
#include "pf/http/app_error.hpp"
#include "portus/event_loop.hpp"
#include "portus/net.hpp"

using namespace pf;
using namespace pf::management;
using lapilli::text::js_length;
using portus::Json;

namespace {

//受けた要求を覚え、用意した答えを順に返す Concordia の代役
struct FakeConcordia {
	net::ServiceCalls calls;
	std::vector<net::ServiceRequest> seen;
	std::deque<net::ServiceAnswer> answers;

	FakeConcordia() {
		calls.open([this](const net::ServiceRequest& request) -> net::ServiceAnswer {
			seen.push_back(request);
			if (answers.empty()) return { {}, {}, "nobody" };
			auto next = std::move(answers.front());
			answers.pop_front();
			return next;
		});
	}
	void say(Json body) { answers.push_back({ std::move(body), {}, {} }); }
	void refuse(int code, bool retryable = false) {
		answers.push_back({ {}, net::ServiceAnswer::Refusal{ .code = static_cast<std::uint16_t>(code), .retryable = retryable, .message = "why" }, {} });
	}
	void lose() { answers.push_back({ {}, {}, "lost" }); }
};

Json row(const std::string& id, const std::string& state, bool final = false) {
	return Json::object({ { "id", id }, { "state", state }, { "final", final }, { "unknown", 1 } });
}
Json submitted(const std::string& id) { return Json::object({ { "delegation", row(id, "awaiting-approval") }, { "created", true } }); }

DelegationRequest request() {
	return { .request_key = "cc-link:1", .projects = { "名前", "Repo" }, .title = std::string(500, 't'), .body = "本文", .reference = "layout:L" };
}

void seed(db::Connection& db) {
	db.exec("TRUNCATE projects CASCADE");
	db.exec("INSERT INTO projects (id, name, org_id, owner_user_id, anatomia_repo) VALUES ('p', '試し', 'o', 'u', 'owner/Trial')");
	db.exec("INSERT INTO project_members (id, project_id, user_id, role) VALUES ('m', 'p', 'local-reviewer', 'owner')");
	db.exec("INSERT INTO domains (id, project_id, name, anatomia_domain) VALUES ('d', 'p', '核', 'core')");
	db.exec("INSERT INTO layouts (id, project_id, name, kind, description) VALUES ('l', 'p', '一覧', 'screen', '" + std::string(9000, 'x') + "')");
	db.exec("INSERT INTO objects (id, project_id, domain_id, label) VALUES ('o', 'p', 'd', 'ボタン')");
	db.exec("INSERT INTO layout_objects (id, layout_id, object_id) VALUES ('lo', 'l', 'o')");
}

http::AppContext context(net::ServiceCalls& calls) {
	http::AppContext app;
	app.config.local_mode = true;
	app.config.public_url = "http://localhost:1";
	app.config.port = 1;
	app.db.ok = true;
	app.pool = std::make_shared<db::Pool>(pf_test::database_url());
	app.concordia = std::shared_ptr<net::ServiceCalls>(std::shared_ptr<void>(), &calls);
	return app;
}

//同じ requestKey には同じ委託で答える Concordia の代役。落ちる所を選べる
struct Ledger {
	struct Killed {};	//Praeforma がここで落ちた。この後の処理は何も動かない
	enum class Then { answer, kill, lose };

	net::ServiceCalls calls;
	std::map<std::string, std::string> made;	//requestKey → 送られた本文
	Then then = Then::answer;

	Ledger() {
		calls.open([this](const net::ServiceRequest& request) -> net::ServiceAnswer {
			if (request.operation == 0x0c03) {
				Json rows = Json::array();
				for (const Json& id : request.params.at("ids").items()) rows.push_back(row(id.as_string(), "running"));
				return { Json::object({ { "delegations", rows }, { "missing", Json::array() } }), {}, {} };
			}
			if (request.params.at("project").as_string() != "Trial") return { {}, net::ServiceAnswer::Refusal{ .code = 0x0c07, .retryable = false, .message = "" }, {} };
			const std::string key = request.params.at("requestKey").as_string(), body = request.params.at("body").as_string();
			if (made.emplace(key, body).first->second != body) return { {}, net::ServiceAnswer::Refusal{ .code = 0x0c08, .retryable = false, .message = "" }, {} };
			if (then == Then::kill) throw Killed();
			if (then == Then::lose) return { {}, {}, "lost" };
			return { submitted("delegation of " + key), {}, {} };
		});
	}
};

//画面が押したときの POST …/cc/send
Json press(const http::AppContext& app, const std::string& note = "") {
	portus::RequestContext ctx;
	ctx.method = "POST";
	ctx.params.set("pid", "p");
	ctx.body = Json::object({ { "target_kind", "layout" }, { "target_id", "l" }, { "note", note } }).dump();
	const auto routes = cc_routes(app);
	const auto send = std::ranges::find_if(routes, [](const auto& route) { return route.path.ends_with("/cc/send"); });
	const auth::IdentityScope scope(auth::local_identity());
	return Json::parse(send->handler(ctx).body);
}

//記録と監査を「状態 番号」と件数で並べる
std::string records(db::Connection& db) {
	auto stmt = db.prepare("SELECT concat((SELECT string_agg(status || ' ' || replace(cc_id, id, '#'), ', ' ORDER BY created_at, id) FROM cc_links), ' / ', "
		"(SELECT count(*) FROM cc_submissions), ' / ', (SELECT string_agg(actor_user_id, ',') FROM audit_log WHERE action = 'cc.send'))");
	return stmt.first([](const db::Row& row) { return std::string(row.text(0)); }).value();
}
void wait_a_while(db::Connection& db, const std::string& how_long) { db.exec("UPDATE cc_submissions SET created_at = created_at - interval '" + how_long + "'"); }

template <class Act>
std::string failure(Act act) {
	try {
		act();
		return "none";
	} catch (const http::AppError& e) {
		return e.error() + " " + std::to_string(e.status());
	}
}

}

TEST_CASE("委託: Concordia の状態を、依頼の記録の 4 つに畳む") {
	for (const char* state : { "awaiting-approval", "queued", "a-new-one" }) CHECK_EQ(fold_delegation_state(state, false), std::string("queued"));
	for (const char* state : { "running", "unknown" }) CHECK_EQ(fold_delegation_state(state, false), std::string("running"));
	CHECK_EQ(fold_delegation_state("done", true), std::string("done"));
	for (const char* state : { "failed", "needs-human", "rejected", "dismissed", "expired", "withdrawn", "a-new-one" })
		CHECK_EQ(fold_delegation_state(state, true), std::string("failed"));
}

TEST_CASE("依頼文: 収まれば変えない。長い節は行の切れ目で切り、続きの場所を書く") {
	const std::string link = "http://localhost/api/projects/p/export/spec.md";
	CHECK_EQ(fit_delegation_body("頭", "節", link), "頭\n\n節\n\n---\n全体仕様書 (参考): " + link);

	std::string section = "## 画面: 一覧\n";
	for (int i = 0; i < 700; ++i) section += "- 要件 " + std::to_string(i) + " 押すと開く😀\n";
	const std::string cut = fit_delegation_body("頭", section, link);
	CHECK(js_length(cut) <= kMaxDelegationBody);
	CHECK(js_length(cut) > kMaxDelegationBody - 100);
	CHECK(cut.starts_with("頭\n\n## 画面: 一覧\n- 要件 0 押すと開く😀\n"));
	CHECK(cut.ends_with(link));
	CHECK(cut.find("押すと開く😀\n\n(**対象の節が長いので") != std::string::npos);

	const std::string one_line = fit_delegation_body("頭", std::string(9000, 'x'), link);
	CHECK_EQ(js_length(one_line), kMaxDelegationBody);
	//頭だけで超えるなら、切らずに返して、送る側に断らせる
	CHECK(js_length(fit_delegation_body(std::string(7000, 'h'), "節", link)) > kMaxDelegationBody);
}

TEST_CASE("委託を出す: 答えが届かなければ同じ番号で送り直し、登録に無ければ次の名前で探す") {
	FakeConcordia concordia;
	concordia.lose();
	concordia.refuse(0x0c07);
	concordia.say(submitted("d1"));
	bool may_exist = false;
	const auto made = submit_delegation(concordia.calls, request(), may_exist);
	CHECK_EQ(made.id, std::string("d1"));
	CHECK_EQ(made.status, std::string("queued"));
	CHECK_EQ(concordia.seen.size(), std::size_t{ 3 });
	for (const auto& seen : concordia.seen) {
		CHECK_EQ(seen.service, std::string("concordia"));
		CHECK_EQ(seen.operation, 0x0c01);
		CHECK_EQ(seen.params.at("requestKey").as_string(), std::string("cc-link:1"));
		CHECK_EQ(seen.params.at("title").as_string().size(), std::size_t{ 400 });
	}
	CHECK_EQ(concordia.seen[1].params.at("project").as_string(), std::string("名前"));
	CHECK_EQ(concordia.seen[2].params.at("project").as_string(), std::string("Repo"));
}

TEST_CASE("委託を出す: 失敗は、画面が見分けられる理由になる") {
	const auto submit = [](const std::function<void(FakeConcordia&)>& prepare, DelegationRequest value = request()) {
		FakeConcordia concordia;
		prepare(concordia);
		bool may_exist = false;
		const std::string reason = failure([&] { submit_delegation(concordia.calls, value, may_exist); });
		return reason + (may_exist ? " maybe" : "");
	};
	CHECK_EQ(submit([](auto&) {}), std::string("cc_unreachable 502 maybe"));
	CHECK_EQ(submit([](auto& c) { c.lose(); c.refuse(0x0c03); }), std::string("cc_failed 502 maybe"));
	CHECK_EQ(submit([](auto& c) { c.refuse(0x0c08); c.refuse(0x0c07); }), std::string("cc_failed 502 maybe"));
	CHECK_EQ(submit([](auto& c) { c.refuse(0x0c05, true); }), std::string("cc_busy 503"));
	CHECK_EQ(submit([](auto& c) { c.refuse(0x0c03); }), std::string("cc_failed 502"));
	CHECK_EQ(submit([](auto& c) { c.refuse(0x0c07); c.refuse(0x0c07); }), std::string("cc_project_unregistered 400"));
	CHECK_EQ(submit([](auto& c) { c.say(Json::object()); }), std::string("cc_bad_payload 502 maybe"));
	CHECK_EQ(submit([](auto& c) { c.say(Json::object({ { "delegation", Json::object({ { "id", "d" } }) } })); }), std::string("cc_bad_payload 502 maybe"));
	auto longer = request();
	longer.body = std::string(kMaxDelegationBody + 1, 'x');
	CHECK_EQ(submit([](auto& c) { c.say(submitted("d")); }, longer), std::string("cc_prompt_too_long 400"));
	const net::ServiceCalls closed;
	bool may_exist = false;
	CHECK_EQ(failure([&] { submit_delegation(closed, request(), may_exist); }), std::string("cc_unreachable 502"));
}

TEST_CASE("状態を読む: 50 件ずつ") {
	FakeConcordia concordia;
	concordia.say(Json::object({ { "delegations", Json::array({ row("d0", "running"), row("d1", "done", true) }) }, { "missing", Json::array({ "d2" }) } }));
	concordia.say(Json::object({ { "delegations", Json::array({ row("d50", "expired", true) }) }, { "missing", Json::array() } }));
	std::vector<std::string> ids;
	for (int i = 0; i < 51; ++i) ids.push_back("d" + std::to_string(i));
	const auto read = read_delegations(concordia.calls, ids);
	CHECK(read == (std::map<std::string, std::string>{ { "d0", "running" }, { "d1", "done" }, { "d50", "failed" } }));
	CHECK_EQ(concordia.seen.size(), std::size_t{ 2 });
	CHECK_EQ(concordia.seen[0].operation, 0x0c03);
	CHECK_EQ(concordia.seen[0].params.at("ids").items().size(), std::size_t{ 50 });
}

DB_TEST_CASE("今の口: 接続を使う設定では、委託と状態がサービス間の接続を通る") {
	seed(db);

	FakeConcordia concordia;
	auto app = context(concordia.calls);

	portus::LoopThread loop;
	portus::HttpServer server(loop.loop(), http::make_server_options(app));
	const std::string base = "http://127.0.0.1:" + std::to_string(server.listen(0)) + "/api/projects/p/cc/";
	const auto call = [&](const std::string& path, const std::string& body = "") {
		portus::FetchRequest fetch;
		fetch.timeout_ms = 60000;
		if (path != "status") fetch.method = "POST";
		fetch.headers = { { "content-type", "application/json" }, { "origin", app.config.public_url } };
		fetch.body = body;
		const auto answer = portus::fetch(base + path, fetch);
		return std::pair(answer.status, Json::parse(answer.body));
	};
	CHECK(call("status").second.at("configured").as_bool());

	concordia.refuse(0x0c07);
	concordia.say(submitted("d1"));
	const auto [status, sent] = call("send", R"({"target_kind":"layout","target_id":"l","note":"急ぎ"})");
	CHECK_EQ(status, 201);
	CHECK_EQ(sent.at("link").at("ccId").as_string(), std::string("d1"));
	CHECK_EQ(sent.at("link").at("status").as_string(), std::string("queued"));
	const Json& params = concordia.seen.back().params;
	CHECK_EQ(params.at("requestKey").as_string(), "cc-link:" + sent.at("link").at("id").as_string());
	CHECK_EQ(params.at("project").as_string(), std::string("Trial"));
	CHECK_EQ(params.at("title").as_string(), std::string("Praeforma 実装依頼: 画面 一覧"));
	CHECK_EQ(params.at("reference").as_string(), std::string("layout:l"));
	const std::string body = params.at("body").as_string();
	CHECK(js_length(body) <= kMaxDelegationBody);
	CHECK(body.starts_with("# Praeforma 実装依頼: 画面 一覧\n- project: 試し\n"));
	CHECK(body.find("- note: 急ぎ") != std::string::npos);
	CHECK(body.ends_with("http://localhost:1/api/projects/p/export/spec.md"));

	concordia.say(Json::object({ { "delegations", Json::array({ row("d1", "running") }) }, { "missing", Json::array() } }));
	auto synced = call("sync").second;
	CHECK_EQ(synced.at("updated").as_number(), 1);
	CHECK_EQ(synced.at("links").items().at(0).at("status").as_string(), std::string("running"));
	//Concordia に無い番号は、HTTP の設定が無ければそのまま残す
	concordia.say(Json::object({ { "delegations", Json::array() }, { "missing", Json::array({ "d1" }) } }));
	synced = call("sync").second;
	CHECK_EQ(synced.at("updated").as_number(), 0);
	CHECK_EQ(synced.at("links").items().at(0).at("status").as_string(), std::string("running"));

	//全体の仕様書を認証なしで読めない複数人モードでは、切らずに断る
	const auto before = concordia.seen.size();
	server.close();
	concordia.say(submitted("d2"));
	app.config.local_mode = false;
	const auth::IdentityScope scope({ .user_id = "local-reviewer", .role = "owner", .display_name = {}, .project_key = {} });
	portus::RequestContext ctx;
	ctx.method = "POST";
	ctx.params.set("pid", "p");
	ctx.body = R"({"target_kind":"layout","target_id":"l"})";
	const auto routes = cc_routes(app);
	const auto send = std::ranges::find_if(routes, [](const auto& route) { return route.path.ends_with("/cc/send"); });
	CHECK_EQ(failure([&] { send->handler(ctx); }), std::string("cc_prompt_too_long 400"));
	CHECK_EQ(concordia.seen.size(), before);
}

DB_TEST_CASE("落ちる: Concordia が受け付けた後に落ちても、起動し直すと番号を取り戻し、委託は一つのまま") {
	seed(db);
	db.exec("DELETE FROM audit_log");
	Ledger concordia;
	concordia.then = Ledger::Then::kill;
	bool killed = false;
	try {
		press(context(concordia.calls));
	} catch (const Ledger::Killed&) {
		killed = true;
	}
	CHECK(killed);
	CHECK_EQ(concordia.made.size(), std::size_t{ 1 });
	CHECK_EQ(records(db), std::string("queued cc-link:# / 1 / "));

	//起動し直した後。頼んだ仕様が変わっていても、前と同じ中身を送る
	db.exec("UPDATE layouts SET name = '新しい名前'");
	concordia.then = Ledger::Then::answer;
	const auto app = context(concordia.calls);
	sync_cc_links(app, {}, std::nullopt);
	CHECK_EQ(records(db), std::string("queued cc-link:# / 1 / "));	//まだ動いているかもしれない間は待つ
	wait_a_while(db, "2 minutes");
	CHECK_EQ(sync_cc_links(app, {}, std::nullopt), 1);
	CHECK_EQ(concordia.made.size(), std::size_t{ 1 });
	CHECK_EQ(records(db), std::string("running delegation of cc-link:# / 0 / local-reviewer"));
}

DB_TEST_CASE("落ちる: もう一度押しても委託は増えず、中身を変えれば別の依頼になる") {
	seed(db);
	db.exec("DELETE FROM audit_log");
	Ledger concordia;
	const auto app = context(concordia.calls);
	concordia.then = Ledger::Then::lose;
	CHECK_EQ(failure([&] { press(app); }), std::string("cc_unreachable 502"));
	CHECK_EQ(failure([&] { press(app); }), std::string("cc_unreachable 502"));
	CHECK_EQ(records(db), std::string("queued cc-link:# / 1 / "));
	concordia.then = Ledger::Then::answer;
	const std::string first = press(app).at("link").at("ccId").as_string();
	CHECK_EQ(concordia.made.size(), std::size_t{ 1 });
	CHECK_EQ(records(db), std::string("queued delegation of cc-link:# / 0 / local-reviewer"));
	//番号が分かった後に押せば、新しい依頼
	CHECK(press(app, "急ぎ").at("link").at("ccId").as_string() != first);
	CHECK(press(app, "急ぎ").at("link").at("ccId").as_string() != first);
	CHECK_EQ(concordia.made.size(), std::size_t{ 3 });
}

DB_TEST_CASE("落ちる: 断られた依頼は残さず、1 日たっても番号の分からない依頼は failed にする") {
	seed(db);
	db.exec("DELETE FROM audit_log");
	FakeConcordia refusing;
	const auto refused = context(refusing.calls);
	refusing.refuse(0x0c07);
	refusing.refuse(0x0c03);
	CHECK_EQ(failure([&] { press(refused); }), std::string("cc_failed 502"));
	CHECK_EQ(records(db), std::string(" / 0 / "));

	Ledger concordia;
	const auto app = context(concordia.calls);
	concordia.then = Ledger::Then::lose;
	CHECK_EQ(failure([&] { press(app); }), std::string("cc_unreachable 502"));
	wait_a_while(db, "23 hours");
	sync_cc_links(app, {}, std::nullopt);
	CHECK_EQ(records(db), std::string("queued cc-link:# / 1 / "));
	wait_a_while(db, "2 hours");
	sync_cc_links(app, {}, std::nullopt);
	CHECK_EQ(records(db), std::string("failed cc-link:# / 0 / "));
}

PF_TEST_MAIN()
