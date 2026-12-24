// Domain: live-review
#include "pf/live_review/text.hpp"

#include <array>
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
