// Domain: screen-flow
//担当07: シーンの登録候補・ドメイン定義の検査・Unity のシーンの指定を、Node で作った期待値 (fixtures/07-anatomia.json) と突き合わせる。
//期待値は native/tools/gen-07-anatomia-fixtures.mjs で作り直す。DB を使うものは tests/parity/suites/07-anatomia.mjs
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <thread>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/areas/a07_anatomia/domain_definition_schema.hpp"
#include "pf/areas/a07_anatomia/scenes.hpp"
#include "pf/areas/a07_anatomia/unity_scene_specs.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "portus/event_loop.hpp"
#include "portus/http.hpp"

using namespace pf;
using namespace pf::areas::a07;
using namespace std::chrono_literals;
using lapilli::Json;

namespace {

Json fixtures() {
	std::ifstream in(PF_TEST_FIXTURES "/07-anatomia.json", std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	return json::js_parse_body(text).value();
}
std::string dump(const Json& value) { return lapilli::json::stringify(value); }

void set_env(const char* name, const std::string& value) {
#ifdef _WIN32
	_putenv_s(name, value.c_str());
#else
	setenv(name, value.c_str(), 1);
#endif
}

std::string failure(const std::string& repo, int timeout_ms = 15000) {
	try {
		fetch_scenes(repo, timeout_ms);
		return "";
	} catch (const http::AppError& e) {
		return std::to_string(e.status()) + " " + dump(e.to_json());
	}
}

}

TEST_CASE("scenes: 種類の初期値は suggestLayoutKind と同じ") {
	for (const Json& c : fixtures().at("kinds")) CHECK_EQ(suggest_layout_kind(c[0].get<std::string>(), c[1].get<std::string>()), c[2].get<std::string>());
}

TEST_CASE("scenes: 候補は toSceneProposals と同じ (並び・形の違う要素・エラー)") {
	const Json f = fixtures();
	std::map<std::string, std::string> registered;
	for (const auto& [scene, layout] : f.at("registered").items()) registered[scene] = layout.get<std::string>();
	for (const Json& c : f.at("scenes")) {
		Json got = Json::object();
		try {
			got["result"] = to_scene_proposals(c.at("payload"), registered);
		} catch (const http::AppError& e) {
			got["error"] = Json{ { "status", e.status() }, { "message", e.error() } };
		} catch (const std::exception&) {
			got["error"] = Json{ { "status", 500 } };
		}
		const char* key = c.contains("result") ? "result" : "error";
		CHECK_EQ(dump(got.value(key, Json())), dump(c.at(key)));
	}
}

TEST_CASE("scenes: 未設定・到達不能・時間切れ・status の区別") {
	set_env("PRAEFORMA_ANATOMIA_URL", "");
	set_env("ANATOMIA_URL", "");
	CHECK_EQ(failure("repo"), std::string(R"(503 {"error":"anatomia_unconfigured"})"));
	portus::LoopThread loop;
	portus::HttpServerOptions options;
	options.routes.emplace_back("GET", "/api/projects/{id}/scenes", [](portus::RequestContext& ctx) -> portus::Reply {
		const std::string id = ctx.params.at("id").as_string();
		if (id == "slow") std::this_thread::sleep_for(400ms);
		if (id == "missing") return portus::Reply(404, "{}");
		if (id == "broken") return portus::Reply(500, "{}");
		if (id == "text") return portus::Reply("<html>");
		return portus::Reply("\xEF\xBB\xBF{\"id\":\"" + id + "\"}");
	});
	portus::HttpServer server(loop.loop(), std::move(options));
	const std::string base = "http://127.0.0.1:" + std::to_string(server.listen(0));
	set_env("PRAEFORMA_ANATOMIA_URL", base + "//");
	CHECK_EQ(dump(fetch_scenes("owner/repo")), std::string(R"({"id":"owner/repo"})"));
	CHECK_EQ(failure("a b"), std::string(R"(400 {"error":"bad_anatomia_repo"})"));
	CHECK_EQ(failure("missing"), std::string(R"(404 {"error":"anatomia_project_not_found"})"));
	CHECK_EQ(failure("broken"), std::string(R"(502 {"error":"anatomia_failed","detail":{"status":500}})"));
	CHECK_EQ(failure("text"), std::string(R"(502 {"error":"anatomia_bad_payload"})"));
	CHECK_EQ(failure("slow", 50), std::string(R"(502 {"error":"anatomia_unreachable","detail":{"reason":"AbortError: This operation was aborted"}})"));
	server.close();
	CHECK_EQ(failure("repo"), std::string(R"(502 {"error":"anatomia_unreachable","detail":{"reason":"TypeError: fetch failed"}})"));
}

TEST_CASE("domain definition: domainDefinitionSchema と同じ出力と flatten()") {
	for (const Json& c : fixtures().at("definitions")) {
		const auto parsed = zod::safe_parse(domain_definition_schema(), &c.at("input"));
		CHECK_EQ(parsed.success(), c.contains("data"));
		CHECK_EQ(dump(parsed.success() ? *parsed.data : parsed.flatten()), dump(c.at(c.contains("data") ? "data" : "flatten")));
	}
}

TEST_CASE("unity: シーンの GUID とパス") {
	CHECK_EQ(scene_guid("0123456789ABCDEFabcdef0123456789"), std::string("0123456789abcdefabcdef0123456789"));
	for (const char* bad : { "", "0123456789abcdef0123456789abcde", "0123456789abcdef0123456789abcdef0", "0123456789abcdef0123456789abcdeg", "00000000000000000000000000000000" })
		CHECK_THROWS(scene_guid(bad));
	for (const char* good : { "Assets/a.unity", "packages/x/Y.UNITY", "Assets/日本語/シーン.unity", "Assets/a b/...unity" }) CHECK(is_scene_path(good));
	for (const char* bad : { "Assets/.unity", "Assets/a.unity/", "Assets//a.unity", "Assets/./a.unity", "Assets/../a.unity", "Assets\\a.unity", "Other/a.unity",
		"/Assets/a.unity", "Assets/a.unity ", "Assets/a\n.unity", "Assets/a\xE2\x80\xA8.unity", "Assets" }) CHECK(!is_scene_path(bad));
}

PF_TEST_MAIN()
