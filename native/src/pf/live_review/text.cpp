// Domain: live-review
#include "pf/live_review/text.hpp"

#include <array>
#include <stdexcept>
#include <vector>

#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"

namespace pf::live_review {

using lapilli::Json;
namespace text = lapilli::text;

namespace {

//obj[key] が文字列ならその値 (optional chaining の ?.)
std::string string_at(const Json& obj, const char* key) {
	if (!obj.is_object()) return "";
	const auto it = obj.find(key);
	return it != obj.end() && it->is_string() ? it->get<std::string>() : "";
}

const Json* object_at(const Json& obj, const char* key) {
	if (!obj.is_object()) return nullptr;
	const auto it = obj.find(key);
	return it != obj.end() && it->is_object() ? &*it : nullptr;
}

//[...value].length > max なら先頭 max 個の code point と「…」
std::string clip(const std::string& value, std::size_t max) {
	std::size_t points = 0;
	for (std::size_t i = 0; i < value.size(); ++i) {
		if ((static_cast<unsigned char>(value[i]) & 0xC0) == 0x80) continue;
		if (points == max) return value.substr(0, i) + "…";
		++points;
	}
	return value;
}

//note.replace(/\n+/g, ' ')
std::string join_lines(const std::string& note) {
	std::string out;
	bool newline = false;
	for (const char c : note) {
		if (c == '\n') {
			if (!newline) out += ' ';
			newline = true;
			continue;
		}
		newline = false;
		out += c;
	}
	return out;
}

//Math.round(value * 100) / 100 を String() にする
std::string round_text(double value) { return lapilli::json::number_to_js_string(lapilli::js_math::js_round(value * 100) / 100); }

std::string format_rect(const Json& rect) {
	std::string out = "(";
	for (std::size_t i = 0; i < rect.size(); ++i) {
		if (i) out += ", ";
		out += round_text(rect[i].get<double>());
	}
	return out + ")";
}

//targetName: "label (path または id)"、片方だけならその値
std::string target_name(const Json& item) {
	const Json* target = object_at(item, "target");
	if (!target) return "";
	const std::string label = text::js_trim(string_at(*target, "label"));
	std::string where = text::js_trim(string_at(*target, "path"));
	if (where.empty()) where = text::js_trim(string_at(*target, "id"));
	if (!label.empty() && !where.empty()) return label + " (" + where + ")";
	return label.empty() ? where : label;
}

std::string annotation_head(const Json& item) {
	const std::string kind = string_at(item, "kind");
	if (kind == "select") {
		const std::string name = target_name(item);
		return name.empty() ? "[選択]" : "[選択: " + name + "]";
	}
	if (kind == "pen") return "[赤ペン]";
	if (kind == "layout") {
		const Json& target = item.at("target");
		std::string label = text::js_trim(string_at(target, "label"));
		if (label.empty()) label = text::js_trim(string_at(target, "path"));
		if (label.empty()) label = text::js_trim(string_at(target, "id"));
		//layoutRects: host があれば host の前後、無ければ正規化値
		const Json* host = object_at(item, "host");
		const Json& from = host ? host->at("from") : item.at("rect");
		const Json& to = host ? host->at("to") : item.at("toRect");
		return (label.empty() ? std::string("[配置]") : "[配置: " + label + "]") + " " + format_rect(from) + " → " + format_rect(to);
	}
	return "[その他]";
}

std::string join(const std::string& header, const std::vector<std::string>& body, const std::string& footer) {
	std::string out = header;
	for (const std::string& line : body) out += "\n" + line;
	return out + "\n" + footer;
}

}

Json revision_moves_view(const Json& task, const Json& payload, const Json& links, bool can_apply) {
	Json items = Json::array();
	for (const Json& item : payload.at("annotations")) {
		if (item.at("kind") != "layout") continue;
		const std::string id = item.at("id").get<std::string>();
		const Json& target = item.at("target");
		std::string label;
		const auto append = [&](const std::string& value) {
			if (value.empty()) return;
			if (!label.empty()) label += " / ";
			label += value;
		};
		// RevisionShot の targetText と同じ情報 (属性の値や画像は返さない)。
		append(string_at(target, "kind"));
		append(string_at(target, "label"));
		const auto path = target.find("path");
		append(path == target.end() || path->is_null() ? string_at(target, "id") : string_at(target, "path"));
		if (label.empty()) label = "配置";
		const Json* host = object_at(item, "host");
		const Json& from = host ? host->at("from") : item.at("rect");
		const Json& to = host ? host->at("to") : item.at("toRect");
		if (!from.is_array() || !to.is_array() || from.size() != 4 || to.size() != 4) throw std::runtime_error("invalid stored layout");
		std::string difference;
		constexpr std::array<const char*, 4> names{ "Δx ", "Δy ", "Δw ", "Δh " };
		for (std::size_t i = 0; i < names.size(); ++i) {
			const double delta = to[i].get<double>() - from[i].get<double>();
			const double rounded = lapilli::js_math::js_round(delta * 100) / 100;
			if (i != 0) difference += " / ";
			difference += names[i];
			if (rounded > 0) difference += "+";
			difference += round_text(delta);
		}
		const std::string unit = host ? string_at(*host, "unit") : "";
		Json one{ { "annotation", id }, { "shot", item.at("shotId") }, { "label", label }, { "from", format_rect(from) },
			{ "to", format_rect(to) + (unit.empty() ? " (正規化値 0..10000)" : " " + unit) },
			{ "difference", difference }, { "state", "blocked" }, { "why", nullptr }, { "sceneRevision", nullptr }, { "appliedAt", nullptr } };
		// 採否と反映版は既存台帳、結び付きは既存 describe_layout_links の判断を読む。
		const Json* applied = nullptr;
		for (const Json& entry : task.at("layoutApplied")) {
			if (entry.at("annotationId") == id) { applied = &entry; break; }
		}
		if (applied) {
			one["state"] = "applied";
			one["sceneRevision"] = applied->at("sceneRevision");
			one["appliedAt"] = applied->at("appliedAt");
		} else {
			const Json& link = links.at(id);
			if (link.at("linked") == true) {
				one["sceneRevision"] = link.at("sceneRevision");
				if (can_apply) one["state"] = "ready";
				else one["why"] = "シーンの部品 " + link.at("elementId").get<std::string>() + " に結び付いています (反映はシーンを編集できる人が行います)。";
			} else {
				const std::string why = link.at("reason").get<std::string>();
				if (why == "revision_layout_not_linked") one["why"] = "Pf のシーンの部品に結び付いていません (シーン・フレーム・部品のどれかが無いか、候補が 2 つ以上あるか、変形が付いています)。アプリの資源を直してください。";
				else if (why == "revision_layout_aspect_mismatch") one["why"] = "ショットの画面とシーンのフレームの縦横比が違うため、反映できません。";
				else if (why == "revision_layout_already_applied") one["why"] = "この指摘はシーンに反映済みです。";
				else if (why == "revision_layout_apply_unavailable") one["why"] = "この構成ではシーンの書き込みを C++ 版が行うため、C++ 版に移るまで反映できません。";
				else throw std::runtime_error("invalid stored layout link");
			}
		}
		items.push_back(std::move(one));
	}
	return Json{ { "revision", task.at("revision") }, { "canApply", can_apply }, { "items", std::move(items) } };
}

std::string subject(const Json& submission) {
	const Json& shots = submission.at("shots");
	if (!shots.empty()) {
		const Json* scene = object_at(shots[0], "scene");
		const std::string name = scene ? text::js_trim(string_at(*scene, "name")) : "";
		if (!name.empty()) return name;
	}
	return submission.at("app").at("name").get<std::string>();
}

std::string title(const Json& submission) {
	return "「" + subject(submission) + "」への指摘 " + std::to_string(submission.at("annotations").size()) + " 件";
}

std::string annotation_line(const Json& item, std::size_t index) {
	const std::string line = text::js_trim_end(annotation_head(item) + " " + text::js_trim(join_lines(string_at(item, "note"))));
	return std::to_string(index + 1) + ". " + clip(line, limits::fragment_note_chars);
}

std::string fragment_content(const Json& submission, const std::string& task_id, std::size_t limit) {
	const Json& app = submission.at("app");
	const std::string build = string_at(app, "build");
	const std::string header = "[ライブレビュー] " + subject(submission) + " (" + app.at("name").get<std::string>() + (build.empty() ? "" : " " + build) + ")";
	const std::string footer = "仕様修正タスク: " + task_id;
	std::vector<std::string> lines;
	const Json& annotations = submission.at("annotations");
	for (std::size_t i = 0; i < annotations.size(); ++i) lines.push_back(annotation_line(annotations[i], i));
	const std::string all = join(header, lines, footer);
	if (text::js_length(all) <= limit) return all;
	for (std::size_t kept = lines.size(); kept-- > 0;) {
		std::vector<std::string> body(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(kept));
		body.push_back("ほか " + std::to_string(lines.size() - kept) + " 件");
		const std::string out = join(header, body, footer);
		if (text::js_length(out) <= limit) return out;
	}
	return text::js_slice(join(header, { "ほか " + std::to_string(lines.size()) + " 件" }, footer), 0, static_cast<long long>(limit));
}

}
