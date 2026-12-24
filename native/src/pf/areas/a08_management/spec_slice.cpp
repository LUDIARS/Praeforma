// Domain: management-events
#include "pf/areas/a08_management/spec_slice.hpp"

#include <map>
#include <vector>

#include "lapilli/text.hpp"

namespace pf::management {

using lapilli::Json;

namespace {

using WidgetMap = std::map<std::string, const Json*>;

//null なら fallback (JS の ??)
std::string text_or(const Json& value, const std::string& fallback) { return value.is_null() ? fallback : value.get<std::string>(); }
std::string text(const Json& value) { return value.get<std::string>(); }
std::optional<std::string> nullable(const Json& value) { return value.is_null() ? std::nullopt : std::optional(text(value)); }

const Json* find_by(const Json& list, const char* key, const std::string& value) {
	for (const Json& item : list)
		if (item.at(key) == value) return &item;
	return nullptr;
}

std::string join(const std::vector<std::string>& lines) { return lapilli::text::js_join(lines, "\n"); }

WidgetMap widgets_by_placement(const Json& model) {
	WidgetMap out;
	for (const Json& screen : model.at("screens"))
		for (const Json& widget : screen.at("widgets")) out[text(widget.at("placementId"))] = &widget;
	return out;
}

const Json* source_widget(const Json& transition, const WidgetMap& widgets) {
	const auto it = widgets.find(text_or(transition.at("sourcePlacementId"), ""));
	return it == widgets.end() ? nullptr : it->second;
}

//transitionEdgeLabel (lib/export/model.ts)
std::string edge_label(const Json& transition, const WidgetMap& widgets) {
	std::string base = lapilli::text::js_trim(text_or(transition.at("label"), ""));
	if (base.empty()) {
		if (const Json* widget = source_widget(transition, widgets)) base = "[" + text_or(widget->at("label"), text(widget->at("name"))) + "] ";
		base += text(transition.at("trigger"));
	}
	const std::string condition = text_or(transition.at("condition"), "");
	return condition.empty() ? base : base + " / " + condition;
}

std::string screen_name(const Json& model, const std::string& id) {
	const Json* screen = find_by(model.at("screens"), "id", id);
	return screen ? text(screen->at("name")) : id;
}

SpecSlice layout_slice(const Json& model, const Json& screen) {
	const std::string name = text(screen.at("name"));
	std::vector<std::string> lines{ "## 画面: " + name, "" };
	if (const std::string description = text_or(screen.at("description"), ""); !description.empty()) {
		lines.push_back(description);
		lines.emplace_back();
	}
	lines.emplace_back("### UI 要素");
	for (const Json& w : screen.at("widgets"))
		lines.push_back("- " + text(w.at("name")) + " (" + text_or(w.at("widget"), "-") + ") 表示「" + text_or(w.at("label"), "-") + "」 action="
			+ text_or(w.at("action"), "-"));
	lines.insert(lines.end(), { "", "### 要件" });
	for (const Json& r : screen.at("requirements")) {
		lines.push_back("- " + text(r.at("code")) + " " + text(r.at("title")) + ": " + text_or(r.at("description"), ""));
		for (const Json& a : r.at("acceptance")) lines.push_back("  - [ ] " + text(a));
	}
	lines.insert(lines.end(), { "", "### 遷移" });
	const WidgetMap widgets = widgets_by_placement(model);
	for (const Json& t : model.at("transitions")) {
		if (t.at("fromLayoutId") != screen.at("id")) continue;
		lines.push_back("- " + edge_label(t, widgets) + " → " + screen_name(model, text(t.at("toLayoutId"))));
	}
	return { "画面 " + name, nullable(screen.at("anatomiaDomain")), join(lines) };
}

SpecSlice transition_slice(const Json& model, const Json& t) {
	const Json* from = find_by(model.at("screens"), "id", text(t.at("fromLayoutId")));
	const WidgetMap widgets = widgets_by_placement(model);
	const std::string label = edge_label(t, widgets);
	const std::string condition = text_or(t.at("condition"), "");
	std::string origin = "(画面)";
	if (!text_or(t.at("sourcePlacementId"), "").empty()) {
		const Json* widget = source_widget(t, widgets);
		origin = widget ? text_or(widget->at("label"), text(widget->at("name"))) : "-";
	}
	return { "遷移 " + label, from ? nullable(from->at("anatomiaDomain")) : std::nullopt, join({
		"## 遷移: " + screen_name(model, text(t.at("fromLayoutId"))) + " → " + screen_name(model, text(t.at("toLayoutId"))),
		"",
		"- 起点: " + origin,
		"- trigger: " + text(t.at("trigger")),
		"- condition: " + (condition.empty() ? "(なし)" : condition),
		"- label: " + label,
	}) };
}

//owner は要件が付いている画面かドメイン
SpecSlice requirement_slice(const Json& r, const std::string& owner_line, const Json& owner) {
	std::vector<std::string> lines{ "## 要件 " + text(r.at("code")) + ": " + text(r.at("title")), "", owner_line + text(owner.at("name")), "",
		text_or(r.at("description"), ""), "", "### 受入条件" };
	for (const Json& a : r.at("acceptance")) lines.push_back("- [ ] " + text(a));
	return { "要件 " + text(r.at("code")), nullable(owner.at("anatomiaDomain")), join(lines) };
}

}

std::optional<SpecSlice> slice_spec_for_target(const Json& model, const std::string& kind, const std::string& id) {
	if (kind == "layout") {
		const Json* screen = find_by(model.at("screens"), "id", id);
		return screen ? std::optional(layout_slice(model, *screen)) : std::nullopt;
	}
	if (kind == "transition") {
		const Json* transition = find_by(model.at("transitions"), "id", id);
		return transition ? std::optional(transition_slice(model, *transition)) : std::nullopt;
	}
	//要件は code で探す。画面に付いたものが先、次にドメイン
	for (const Json& screen : model.at("screens"))
		if (const Json* r = find_by(screen.at("requirements"), "code", id)) return requirement_slice(*r, "画面: ", screen);
	for (const Json& domain : model.at("domains"))
		if (const Json* r = find_by(domain.at("requirements"), "code", id)) return requirement_slice(*r, "ドメイン: ", domain);
	return std::nullopt;
}

}
