// Domain: project-access
//server/src/lib/__tests__/local-access.test.ts と同じ観点
#include "check.hpp"
#include "pf/local_access.hpp"

using namespace pf;

static const char* PUBLIC = "https://pf.ai-run-do.com";
static const int PORT = 8889;

TEST_CASE("local origin: 同一ポートの loopback を許可する") {
	for (const char* origin : { "http://127.0.0.1:8889", "http://localhost:8889", "http://[::1]:8889" }) {
		CHECK(is_allowed_local_origin(origin, PUBLIC, PORT));
	}
}

TEST_CASE("local origin: 別ポート・別ホストの loopback 類似 Origin を拒否する") {
	for (const char* origin : { "http://127.0.0.1:9999", "http://127.0.0.2:8889", "http://localhost.evil.com:8889",
			 "http://evil.com:8889", "https://localhost:8889" }) {
		CHECK(!is_allowed_local_origin(origin, PUBLIC, PORT));
	}
}

TEST_CASE("local origin: 設定済み HTTPS 公開 Origin だけを許可する") {
	CHECK(is_allowed_local_origin(PUBLIC, PUBLIC, PORT));
	CHECK(!is_allowed_local_origin("http://pf.ai-run-do.com", PUBLIC, PORT));
	CHECK(!is_allowed_local_origin("https://evil.ai-run-do.com", PUBLIC, PORT));
	CHECK(!is_allowed_local_origin("https://pf.ai-run-do.com.evil.com", PUBLIC, PORT));
}

TEST_CASE("local origin: 配備設定の追加 HTTPS Origin だけを許可する") {
	const auto additional = parse_additional_origins(
		std::string(" https://web.ai-run-do.com,https://exiv.ai-run-do.com,https://web.ai-run-do.com "));
	CHECK_EQ(additional.size(), 2u);
	CHECK_EQ(additional.at(0), std::string("https://web.ai-run-do.com"));
	CHECK_EQ(additional.at(1), std::string("https://exiv.ai-run-do.com"));
	CHECK(is_allowed_local_origin("https://web.ai-run-do.com", PUBLIC, PORT, additional));
	CHECK(is_allowed_local_origin("https://exiv.ai-run-do.com", PUBLIC, PORT, additional));
	CHECK(!is_allowed_local_origin("https://evil.ai-run-do.com", PUBLIC, PORT, additional));
	CHECK(!is_allowed_local_origin("https://web.ai-run-do.com.evil.com", PUBLIC, PORT, additional));
}

TEST_CASE("local origin: 未設定の追加 Origin は空の許可リストになる") {
	CHECK(parse_additional_origins(std::nullopt).empty());
}

TEST_CASE("local origin: 追加 Origin の HTTP・path・wildcard・空要素を拒否する") {
	for (const char* value : { "", "https://web.ai-run-do.com,", "http://web.ai-run-do.com",
			 "https://web.ai-run-do.com/viewer/", "https://*.ai-run-do.com" }) {
		CHECK_THROWS(parse_additional_origins(std::string(value)));
	}
}

TEST_CASE("local origin: publicUrl が HTTP 既定値なら外部 Origin を一切許可しない") {
	const std::string http_default = "http://localhost:8889";
	CHECK(!is_allowed_local_origin("https://pf.ai-run-do.com", http_default, PORT));
	CHECK(!is_allowed_local_origin("http://evil.com", http_default, PORT));
	CHECK(is_allowed_local_origin("http://127.0.0.1:8889", http_default, PORT));
}

TEST_CASE("local origin: 不正な Origin と path 付き Origin を拒否する") {
	for (const char* origin : { "", "null", "not a url", "http://127.0.0.1:8889/path" }) {
		CHECK(!is_allowed_local_origin(origin, PUBLIC, PORT));
	}
}

TEST_CASE("local origin: publicUrl が壊れていても loopback 判定は維持する") {
	CHECK(is_allowed_local_origin("http://127.0.0.1:8889", "not a url", PORT));
	CHECK(!is_allowed_local_origin("https://pf.ai-run-do.com", "not a url", PORT));
}

TEST_CASE("local origin: 正規形でない Origin は URL の origin と食い違うので拒否する (native の追加)") {
	for (const char* origin : { "http://127.0.0.1:8889/", "HTTP://127.0.0.1:8889", "http://LOCALHOST:8889",
			 "http://127.0.0.1:08889", "http://user@127.0.0.1:8889", "http://127.1:8889", "http://127.0.0.1:" }) {
		CHECK(!is_allowed_local_origin(origin, PUBLIC, PORT));
	}
	//既定ポートは URL では省かれる。http://127.0.0.1 は port 80 の設定でだけ通る
	CHECK(is_allowed_local_origin("http://127.0.0.1", PUBLIC, 80));
	CHECK(!is_allowed_local_origin("http://127.0.0.1:80", PUBLIC, 80));
	CHECK(is_allowed_local_origin("https://pf.ai-run-do.com", "https://PF.ai-run-do.com:443/viewer/", PORT));
}

TEST_CASE("origin 必須判定: 状態変更 method のみ Origin を要求する") {
	for (const char* method : { "GET", "HEAD", "OPTIONS", "get", "head" }) CHECK(!requires_origin_header(method));
	for (const char* method : { "POST", "PUT", "PATCH", "DELETE", "post", "delete" }) CHECK(requires_origin_header(method));
}

PF_TEST_MAIN()
