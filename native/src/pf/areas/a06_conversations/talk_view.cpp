// Domain: screen-flow
#include "pf/areas/a06_conversations/talk_view.hpp"

#include <map>
#include <stdexcept>
#include <string>
#include <utility>

namespace pf::conversations {
namespace {

std::string field(const Json& value, const char* name, const std::string& fallback = "") {
    const auto it = value.find(name);
    return it != value.end() && it->is_string() ? it->get<std::string>() : fallback;
}

std::string required_text(const Json& value, const char* name) {
    const auto it = value.find(name);
    if (it == value.end() || !it->is_string()) throw std::runtime_error("invalid stored proposal");
    return it->get<std::string>();
}

using Names = std::map<std::string, std::string, std::less<>>;

std::string name_of(const Names& names, const std::string& id) {
    const auto it = names.find(id);
    return it == names.end() ? id : it->second;
}

struct Labels {
    Names screens;
    Names widgets;
};

Labels labels_of(const Json& model) {
    Labels result;
    if (model.is_null()) return result;
    for (const Json& screen : model.at("screens")) {
        result.screens.emplace(required_text(screen, "id"), required_text(screen, "name"));
        for (const Json& widget : screen.at("widgets"))
            result.widgets.emplace(required_text(widget, "placementId"), field(widget, "label", required_text(widget, "name")));
    }
    return result;
}

struct Caption {
    std::string title;
    std::string detail;
};

Caption caption_of(const Json& proposal, const std::string& kind, const Labels& labels) {
    if (kind == "spec") {
        Caption out{ "要件: " + required_text(proposal, "title"), required_text(proposal, "description") };
        if (const auto checks = proposal.find("acceptance"); checks != proposal.end() && !checks->is_null()) {
            if (!checks->is_array()) throw std::runtime_error("invalid stored proposal");
            for (const Json& one : *checks) {
                if (!one.is_string()) throw std::runtime_error("invalid stored proposal");
                out.detail += "\n- " + one.get<std::string>();
            }
        }
        out.detail += "\n" + field(proposal, "priority", "should") + " / " + field(proposal, "category", "behavior");
        const auto target = proposal.find("target");
        out.detail += target != proposal.end() && target->is_object()
            ? " → " + required_text(*target, "kind") + ":" + required_text(*target, "id")
            : " → (紐づけなし)";
        return out;
    }
    if (kind == "transition") {
        const std::string from = required_text(proposal, "from_layout_id"), to = required_text(proposal, "to_layout_id");
        const std::string source = field(proposal, "source_object_id"), condition = field(proposal, "condition");
        return { "遷移: " + name_of(labels.screens, from) + " → " + name_of(labels.screens, to),
            "起点 " + (source.empty() ? std::string("(画面)") : name_of(labels.widgets, source)) + " / " + required_text(proposal, "trigger")
                + (condition.empty() ? std::string() : " / " + condition) };
    }
    if (kind == "object") {
        return { "UI 要素: " + required_text(proposal, "label") + " (" + required_text(proposal, "widget") + ")",
            "画面 " + name_of(labels.screens, required_text(proposal, "layout_id")) + " / action=" + field(proposal, "action", "none") };
    }
    // 未知の種別・壊れた保存値を別種として扱わず、登録可能な見せ方を作らない。
    throw std::runtime_error("invalid stored proposal");
}

}

Json talk_overview(const Json& conversation) {
    const Json& head = conversation.at("conversation");
    Json messages = Json::array();
    for (const Json& row : conversation.at("messages")) {
        messages.push_back(Json{ { "id", row.at("id") }, { "role", row.at("role") }, { "content", row.at("content") },
            { "applied", row.at("applied") }, { "createdAt", row.at("createdAt") } });
    }
    return Json{ { "conversation", head.is_null() ? Json(nullptr) : Json{ { "id", head.at("id") }, { "title", head.at("title") } } },
        { "messages", std::move(messages) } };
}

bool proposal_labels_needed(const Json& conversation) {
    for (const Json& row : conversation.at("messages")) {
        if (row.at("role") != "assistant") continue;
        for (const Json& proposal : row.at("proposals"))
            if (proposal.is_object() && (field(proposal, "kind") == "transition" || field(proposal, "kind") == "object")) return true;
    }
    return false;
}

Json talk_proposals(const Json& conversation, const Json& model) {
    const Json& head = conversation.at("conversation");
    const Labels labels = labels_of(model);
    Json items = Json::array();
    for (const Json& message : conversation.at("messages")) {
        if (message.at("role") != "assistant") continue;
        const std::string id = required_text(message, "id");
        const Json& proposals = message.at("proposals");
        if (!proposals.is_array()) throw std::runtime_error("invalid stored proposal");
        for (std::size_t i = 0; i < proposals.size(); ++i) {
            const Json& proposal = proposals[i];
            const std::string kind = required_text(proposal, "kind");
            const Caption caption = caption_of(proposal, kind, labels);
            // 採否の状態と index は会話の持ち主が既に記録した値。再計算、書換えを行わない。
            items.push_back(Json{ { "key", id + ":" + std::to_string(i) }, { "message", id }, { "index", i },
                { "kind", kind }, { "title", caption.title }, { "detail", caption.detail },
                { "applied", proposal.contains("applied") && proposal["applied"] == true } });
        }
    }
    return Json{ { "conversation", head.is_null() ? Json(nullptr) : head.at("id") }, { "items", std::move(items) } };
}

}
