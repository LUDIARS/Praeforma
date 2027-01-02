// Domain: declared-frontend
// MONAD の端。認可と既存会話を読み、読取値だけを組み立てる。会話の書き手・既存 HTTP には変更を加えない。
#include "pf/areas/a13_frontend/operations.hpp"

#include "pf/areas/a06_conversations/routes.hpp"
#include "pf/areas/a06_conversations/talk_view.hpp"
#include "pf/http/app_error.hpp"
#include "pf/routes/export.hpp"

namespace pf::frontend {
namespace {

Json snapshot(Call& call, const std::string& project) {
    return conversations::read_conversation(call.db(), project, call.text("target_kind"), call.text("target_id"));
}

std::string explicit_project(Call& call) {
    if (call.text("project").empty()) throw http::AppError::bad_request("target_required");
    return call.project();
}

Json show(Call& call) {
    const std::string project = explicit_project(call);
    return conversations::talk_overview(snapshot(call, project));
}

Json proposals(Call& call) {
    const std::string project = explicit_project(call);
    const Json seen = snapshot(call, project);
    // 仕様提案だけなら画面モデルは読まない。遷移・部品の名前が要る時も既存のモデルから一度だけ読む。
    const Json model = conversations::proposal_labels_needed(seen) ? routes::load_export_model(call.db(), project) : Json(nullptr);
    return conversations::talk_proposals(seen, model);
}

}

std::vector<ScreenOperation> talk_operations() {
    const Json input{ { "project", "text:40" }, { "target_kind", "=project|domain|layout|object|transition" }, { "target_id", "text" } };
    return {
        { .name = "talk.show", .level = Level::read, .about = "仕様を決める会話。相手 (プロジェクト、画面、部品、遷移) ごとに 1 つ",
            .input = input, .output = { { "conversation", { { "?", true }, { "id", "text" }, { "title", "text?" } } },
                { "messages", Json::array({ { { "id", "text" }, { "role", "=user|assistant|system" }, { "content", "text" }, { "applied", "flag" }, { "createdAt", "iso" } } }) } },
            .run = show, .input_schema = {}, .output_schema = {} },
        { .name = "talk.proposals", .level = Level::read, .about = "AI の返事に付いた提案を、読める文で並べる",
            .input = input, .output = { { "conversation", "text?" },
                { "items", Json::array({ { { "key", "text" }, { "message", "text" }, { "index", "integer" }, { "kind", "=spec|transition|object" },
                    { "title", "text" }, { "detail", "text" }, { "applied", "flag" } } }) } },
            .run = proposals, .input_schema = {}, .output_schema = {} },
    };
}

}
