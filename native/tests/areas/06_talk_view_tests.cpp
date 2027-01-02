// Domain: screen-flow
#include "check.hpp"
#include "pf/areas/a06_conversations/talk_view.hpp"

using namespace pf::conversations;
namespace {
Json message(const std::string& role, const Json& proposals) {
    return Json{ { "id", "m1" }, { "role", role }, { "content", "返事" }, { "applied", false },
        { "createdAt", "2027-01-01T00:00:00Z" }, { "proposals", proposals } };
}
Json snapshot(const Json& messages) {
    return Json{ { "conversation", { { "id", "c1" }, { "title", "会話" }, { "createdBy", "u1" } } }, { "messages", messages } };
}
}

TEST_CASE("会話なし: 空の読取値") {
    const Json seen{ { "conversation", nullptr }, { "messages", Json::array() } };
    CHECK(talk_overview(seen)["conversation"].is_null());
    CHECK(talk_overview(seen)["messages"].empty());
    CHECK(talk_proposals(seen, nullptr)["conversation"].is_null());
    CHECK(talk_proposals(seen, nullptr)["items"].empty());
    CHECK(!proposal_labels_needed(seen));
}

TEST_CASE("会話を読む: 許可された項目以外は返さない") {
    const Json seen = snapshot(Json::array({ message("user", Json::array()) }));
    const Json before = seen;
    const Json out = talk_overview(seen);
    CHECK_EQ(out["conversation"].size(), std::size_t{ 2 });
    CHECK_EQ(out["conversation"]["title"], Json("会話"));
    CHECK_EQ(out["messages"][0].size(), std::size_t{ 5 });
    CHECK(!out["messages"][0].contains("proposals"));
    CHECK(!out["conversation"].contains("createdBy"));
    CHECK_EQ(seen, before);
}

TEST_CASE("提案: 保存された番号、状態、画面名を読み取る") {
    const Json spec{ { "kind", "spec" }, { "title", "S" }, { "description", "D" },
        { "acceptance", Json::array({ "試験" }) }, { "applied", true } };
    const Json transition{ { "kind", "transition" }, { "from_layout_id", "l1" }, { "to_layout_id", "l2" },
        { "source_object_id", "w1" }, { "trigger", "click" } };
    const Json object{ { "kind", "object" }, { "label", "次" }, { "widget", "button" }, { "layout_id", "l1" }, { "applied", 1 } };
    const Json seen = snapshot(Json::array({ message("assistant", Json::array({ spec, transition, object })) }));
    const Json before = seen;
    const Json model = Json::parse(R"({"screens":[{"id":"l1","name":"入口","widgets":[{"placementId":"w1","name":"押す","label":"次へ"}]}]})");
    CHECK(proposal_labels_needed(seen));
    const Json out = talk_proposals(seen, model);
    CHECK_EQ(out["conversation"], Json("c1"));
    CHECK_EQ(out["items"].size(), std::size_t{ 3 });
    CHECK_EQ(out["items"][0]["key"], Json("m1:0"));
    CHECK_EQ(out["items"][0]["index"], Json(0));
    CHECK_EQ(out["items"][0]["title"], Json("要件: S"));
    CHECK_EQ(out["items"][0]["detail"], Json("D\n- 試験\nshould / behavior → (紐づけなし)"));
    CHECK_EQ(out["items"][0]["applied"], Json(true));
    CHECK_EQ(out["items"][1]["title"], Json("遷移: 入口 → l2"));
    CHECK_EQ(out["items"][1]["detail"], Json("起点 次へ / click"));
    CHECK_EQ(out["items"][2]["detail"], Json("画面 入口 / action=none"));
    CHECK_EQ(out["items"][2]["applied"], Json(false));
    CHECK_EQ(seen, before);
}

TEST_CASE("利用者の発言を提案として扱わない・未知種別を断る") {
    const Json proposal{ { "kind", "unknown" } };
    const Json user = snapshot(Json::array({ message("user", Json::array({ proposal })) }));
    CHECK(!proposal_labels_needed(user));
    CHECK(talk_proposals(user, nullptr)["items"].empty());
    bool refused = false;
    try {
        (void)talk_proposals(snapshot(Json::array({ message("assistant", Json::array({ proposal })) })), nullptr);
    } catch (const std::runtime_error&) { refused = true; }
    CHECK(refused);
}

PF_TEST_MAIN()
