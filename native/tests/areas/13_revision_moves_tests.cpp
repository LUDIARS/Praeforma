// Domain: declared-frontend
#include "check.hpp"
#include "pf/live_review/text.hpp"

using lapilli::Json;
using pf::live_review::revision_moves_view;

namespace {
Json task() {
	return Json{ { "revision", 3 }, { "layoutApplied", Json::array() } };
}
Json payload() {
	return Json::parse(R"({"annotations":[{"id":"a","kind":"layout","shotId":"s","rect":[100,200,300,400],"toRect":[110,190,300,402],"target":{"kind":"button","label":"戻る","id":"w","attrs":{"private_test":"not returned"}}},{"id":"other","kind":"pen"}]})");
}
Json ready_links() {
	return Json::parse(R"({"a":{"linked":true,"elementId":"w","sceneRevision":5}})");
}
}

TEST_CASE("配置指摘: 反映前後の値と既存の結び付き、画像や属性は返さない") {
	const Json seen = payload(), before = seen;
	const Json out = revision_moves_view(task(), seen, ready_links(), true);
	CHECK_EQ(out["revision"], Json(3));
	CHECK_EQ(out["canApply"], Json(true));
	CHECK_EQ(out["items"].size(), std::size_t{ 1 });
	const Json& a = out["items"][0];
	CHECK_EQ(a["annotation"], Json("a"));
	CHECK_EQ(a["shot"], Json("s"));
	CHECK_EQ(a["label"], Json("button / 戻る / w"));
	CHECK_EQ(a["from"], Json("(100, 200, 300, 400)"));
	CHECK_EQ(a["to"], Json("(110, 190, 300, 402) (正規化値 0..10000)"));
	CHECK_EQ(a["difference"], Json("Δx +10 / Δy -10 / Δw 0 / Δh +2"));
	CHECK_EQ(a["state"], Json("ready"));
	CHECK_EQ(a["sceneRevision"], Json(5));
	CHECK(a["why"].is_null() && a["appliedAt"].is_null());
	CHECK(!a.contains("attrs"));
	CHECK_EQ(seen, before);
}

TEST_CASE("閲覧者: 結び付きに成功しても、編集者にはならない") {
	const Json out = revision_moves_view(task(), payload(), ready_links(), false);
	CHECK_EQ(out["canApply"], Json(false));
	CHECK_EQ(out["items"][0]["state"], Json("blocked"));
	CHECK_EQ(out["items"][0]["sceneRevision"], Json(5));
	CHECK(out["items"][0]["why"].get<std::string>().find("反映はシーンを編集できる人が行います") != std::string::npos);
}

TEST_CASE("修正済み: 既存台帳の版と日時を優先、反映者は出さない") {
	Json t = task();
	t["layoutApplied"] = Json::parse(R"([{"annotationId":"a","sceneRevision":7,"appliedAt":"2027-01-01T00:00:00Z","appliedBy":"u"}])");
	const Json out = revision_moves_view(t, payload(), Json::object(), false);
	CHECK_EQ(out["items"][0]["state"], Json("applied"));
	CHECK_EQ(out["items"][0]["sceneRevision"], Json(7));
	CHECK_EQ(out["items"][0]["appliedAt"], Json("2027-01-01T00:00:00Z"));
	CHECK(!out["items"][0].contains("appliedBy"));
}

TEST_CASE("宿主の座標・小数表示、未接続と縦横比の既存理由") {
	Json seen = payload();
	seen["annotations"][0]["host"] = Json::parse(R"({"from":[1.25,2.5,3,4],"to":[1.5,2.25,3,4.125],"unit":"px"})");
	Json links = Json::parse(R"({"a":{"linked":false,"reason":"revision_layout_aspect_mismatch"}})");
	Json out = revision_moves_view(task(), seen, links, true);
	CHECK_EQ(out["items"][0]["from"], Json("(1.25, 2.5, 3, 4)"));
	CHECK_EQ(out["items"][0]["to"], Json("(1.5, 2.25, 3, 4.13) px"));
	CHECK_EQ(out["items"][0]["difference"], Json("Δx +0.25 / Δy -0.25 / Δw 0 / Δh +0.13"));
	CHECK_EQ(out["items"][0]["state"], Json("blocked"));
	CHECK(out["items"][0]["sceneRevision"].is_null());
	CHECK(out["items"][0]["why"].get<std::string>().find("縦横比") != std::string::npos);
	links["a"]["reason"] = "revision_layout_not_linked";
	CHECK(revision_moves_view(task(), seen, links, true)["items"][0]["why"].get<std::string>().find("結び付いていません") != std::string::npos);
}

TEST_CASE("空の指摘、未知の結び付き判断は反映可能にしない") {
	const Json none{ { "annotations", Json::array() } };
	CHECK(revision_moves_view(task(), none, Json::object(), true)["items"].empty());
	bool refused = false;
	try {
		const Json invalid = Json::parse(R"({"a":{"linked":false,"reason":"unknown"}})");
		(void)revision_moves_view(task(), payload(), invalid, true);
	} catch (const std::runtime_error&) { refused = true; }
	CHECK(refused);
}

PF_TEST_MAIN()
