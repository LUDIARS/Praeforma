// Domain: notion-sync
//担当04 Notion 同期: 分類・検査・公開する内容が Node 版 (native/tools/gen-04-notion-sync-fixtures.mjs) と同じか
#include <fstream>
#include <iterator>
#include <set>

#include "check.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a04_notion_sync/js_value.hpp"
#include "pf/areas/a04_notion_sync/notion_sync.hpp"

using namespace pf::notion;

namespace {

const Json& fixtures() {
	static const Json data = [] {
		std::ifstream in(std::string(PF_TEST_FIXTURES) + "/04-notion-sync.json", std::ios::binary);
		return lapilli::json::parse(std::string(std::istreambuf_iterator<char>(in), {}));
	}();
	return data;
}

std::optional<std::string> optional_text(const Json& value) { return value.is_null() ? std::nullopt : std::optional(value.get<std::string>()); }
std::vector<std::string> strings(const Json& value) { return value.get<std::vector<std::string>>(); }
std::string dump(const Json& value) { return lapilli::json::stringify(value); }

}

TEST_CASE("classifyNotionFailure and its contract (C-20)") {
	for (const Json& c : fixtures().at("failures")) {
		const std::optional<int> status = c.at("status").is_null() ? std::nullopt : std::optional(c.at("status").get<int>());
		const double now = c.at("now").get<double>();
		const Failure got = classify_failure(status, optional_text(c.at("retryAfter")), now);
		const Json& want = c.at("failure");
		const std::string kind = got.kind == Failure::Kind::rate_limited ? "rate_limited" : got.kind == Failure::Kind::rejected ? "rejected" : "uncertain";
		CHECK_EQ(kind, want.at("kind").get<std::string>());
		if (kind == "rate_limited") {
			CHECK_EQ(got.retry_at, want.at("retryAt").get<double>());
			CHECK_EQ(js::iso(got.retry_at), want.at("iso").get<std::string>());
			CHECK(got.retry_at >= now + 1000);
		}
		if (kind == "rejected") CHECK_EQ(got.status, want.at("status").get<int>());
	}
}

TEST_CASE("planNotionCreate and its contract (C-18)") {
	for (const Json& c : fixtures().at("plans")) {
		const auto matches = strings(c.at("matches"));
		const bool uncertain = c.at("uncertain").get<bool>();
		const CreatePlan got = plan_create(uncertain, matches);
		const std::string kind = got.kind == CreatePlan::Kind::attach ? "attach" : got.kind == CreatePlan::Kind::hold ? "hold" : "create";
		CHECK_EQ(kind, c.at("plan").at("kind").get<std::string>());
		CHECK_EQ(got.page_id, c.at("plan").value("pageId", std::string()));
		const std::size_t pages = std::set<std::string>(matches.begin(), matches.end()).size();
		CHECK_EQ(kind, std::string(pages > 1 ? "hold" : pages == 1 ? "attach" : uncertain ? "hold" : "create"));
	}
}

TEST_CASE("classifyNotionFragment and its contract (C-17)") {
	for (const Json& c : fixtures().at("fragments")) {
		const Json& previous = c.at("previous");
		const auto got = classify_fragment(c.at("page").at("id").get<std::string>(), c.at("page").at("editedAt").get<std::string>(), c.at("isPf").get<bool>(),
			c.at("content").get<std::string>(), previous.is_null() ? std::nullopt : std::optional(ExistingFragment{ previous.at("id").get<std::string>(), previous.at("content").get<std::string>() }),
			optional_text(c.at("existing")));
		const Json& want = c.at("decision");
		const std::string kind = got.kind == FragmentDecision::Kind::insert ? "insert" : got.kind == FragmentDecision::Kind::reuse ? "reuse" : "ignore";
		CHECK_EQ(kind, want.at("kind").get<std::string>());
		CHECK_EQ(got.fragment_id, want.value("fragmentId", std::string()));
		CHECK_EQ(got.event_id, want.value("eventId", std::string()));
		if (kind == "insert") CHECK(got.corrects == optional_text(want.at("corrects")));
	}
}

TEST_CASE("notionSettingsInput") {
	for (const Json& c : fixtures().at("settings")) {
		const auto got = parse_settings(&c.at("input"));
		const Json& want = c.at("output");
		CHECK_EQ(got.has_value(), !want.is_null());
		if (!got || want.is_null()) continue;
		CHECK_EQ(got->data_source_id, want.at("dataSourceId").get<std::string>());
		CHECK_EQ(got->team, want.at("team").get<std::string>());
		CHECK_EQ(got->auto_sync, want.at("autoSync").get<bool>());
	}
	CHECK(!parse_settings(nullptr));
}

TEST_CASE("notionIntervalMs") {
	for (const Json& c : fixtures().at("intervals")) {
		const auto value = optional_text(c.at("value"));
		if (c.at("ms").is_null()) CHECK_THROWS(interval_from(value));
		else CHECK_EQ(static_cast<double>(interval_from(value).count()), c.at("ms").get<double>());
	}
}

TEST_CASE("splitText keeps surrogate pairs together") {
	for (const Json& c : fixtures().at("splits"))
		CHECK(split_text(c.at("text").get<std::string>(), c.at("size").get<std::size_t>()) == strings(c.at("parts")));
}

TEST_CASE("isPfSource") {
	for (const Json& c : fixtures().at("sources")) {
		const std::string source = c.at("source").get<std::string>();
		const bool got = is_pf_source(source, "https://pf.example.test");
		if (got != c.at("own").get<bool>()) std::fprintf(stderr, "source: %s\n", source.c_str());
		CHECK_EQ(got, c.at("own").get<bool>());
	}
	CHECK(url_origin("https://PF.example.test:443/base/") == std::optional<std::string>("https://pf.example.test"));
	CHECK(!url_origin("not a url"));
}

TEST_CASE("publications are byte-identical, so nothing is sent again when Node and C++ are switched") {
	for (const Json& c : fixtures().at("publications").at("specs")) {
		CHECK_EQ(spec_publication("https://pf.example.test", "p '1", c.at("spec")).payload(), c.at("payload").get<std::string>());
	}
	for (const Json& c : fixtures().at("publications").at("sprints")) {
		const Json& s = c.at("sprint");
		const Json& n = s.at("counts");
		const Sprint sprint{ s.at("id").get<std::string>(), s.at("projectId").get<std::string>(), s.at("title").get<std::string>(), s.at("goal").get<std::string>(), n.at("total").get<double>(),
			n.at("implemented").get<double>(), n.at("unimplemented").get<double>(), n.at("unverified").get<double>(), n.at("reconstructed").get<double>(), n.at("pendingNotImplemented").get<double>() };
		CHECK_EQ(sprint_publication("https://pf.example.test", sprint).payload(), c.at("payload").get<std::string>());
	}
}

TEST_CASE("notionPageProperties and its contract (C-19)") {
	const Publication publication{ "題", "https://x.example/", "" };
	for (const Json& c : fixtures().at("properties")) {
		const Json* tags = c.contains("tags") ? &c.at("tags") : nullptr;
		const auto team = optional_text(c.at("team"));
		if (c.at("json").is_null()) {
			CHECK_THROWS(page_properties(publication, team, tags));
			continue;
		}
		const Json got = page_properties(publication, team, tags);
		CHECK_EQ(dump(got), c.at("json").get<std::string>());
		for (auto it = got.begin(); it != got.end(); ++it) CHECK(it.key() == "概要" || it.key() == "出典" || it.key() == "タグ" || it.key() == "チーム");
		CHECK_EQ(got.contains("チーム"), team.has_value());
	}
}

TEST_CASE("Date.parse and toISOString") {
	for (const Json& c : fixtures().at("dates")) {
		const std::string value = c.at("value").get<std::string>();
		const auto got = js::date_parse(std::string_view(value));
		if (got.has_value() == c.at("ms").is_null()) std::fprintf(stderr, "date: %s\n", value.c_str());
		CHECK_EQ(got.has_value(), !c.at("ms").is_null());
		if (!got || c.at("ms").is_null()) continue;
		CHECK_EQ(*got, c.at("ms").get<double>());
		CHECK_EQ(js::iso(*got), c.at("iso").get<std::string>());
	}
}

PF_TEST_MAIN()
