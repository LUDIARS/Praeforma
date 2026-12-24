// Domain: notion-sync
#include "pf/areas/a04_notion_sync/notion_content.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a04_notion_sync/js_value.hpp"
#include "pf/http/static_web.hpp"
#include "pf/net/outbound.hpp"
#include "pf/origin.hpp"
#include "portus/http.hpp"

namespace pf::notion {

namespace {

//[...].filter(Boolean).join(separator)
std::string join_present(const std::vector<std::string>& items, std::string_view separator) {
	std::string out;
	for (const std::string& item : items) {
		if (item.empty()) continue;
		if (!out.empty()) out += separator;
		out += item;
	}
	return out;
}

std::string number(double value) { return lapilli::json::number_to_js_string(value); }

std::string section(const std::string& label, const std::vector<std::string>& items) {
	if (items.empty()) return label + "\n登録なし";
	std::string out = label;
	for (const std::string& item : items) out += "\n・" + item;
	return out;
}

std::string project_url(const std::string& origin, const std::string& project_id) {
	return origin + "/projects/" + net::encode_uri_component(project_id);
}

//sprintStage の表示名 (shared/spec-sprints.ts の SPRINT_STAGE_LABELS)
std::string stage_label(const Sprint& sprint) {
	if (sprint.total == 0) return "断片なし";
	if (sprint.total - sprint.reconstructed == 0) return "体系化済";
	return sprint.pending_not_implemented == 0 ? "まとまった" : "確認中";
}

struct SourceUrl {
	std::string origin;
	std::string target;	//パス + クエリ (# より前)
};

//new URL(text) のうち http(s) の絶対 URL。IDN と % を含むホストは読まない (origin は公開 URL と比べるだけ)
std::optional<SourceUrl> parse_source(const std::string& text) {
	std::string url;
	for (const char c : text)
		if (c != '\t' && c != '\n' && c != '\r') url += c;
	const auto outside = [](char c) { return static_cast<unsigned char>(c) > 0x20; };
	const auto begin = std::find_if(url.begin(), url.end(), outside);
	const auto end = std::find_if(url.rbegin(), url.rend(), outside).base();
	if (begin >= end) return std::nullopt;
	url = std::string(begin, end);
	const auto colon = url.find(':');
	if (colon == std::string::npos) return std::nullopt;
	const std::string scheme = lapilli::text::ascii_lower(url.substr(0, colon));
	if (scheme != "http" && scheme != "https") return std::nullopt;
	//http(s) では "//" の数と "\" の違いは無視される
	const auto start = url.find_first_not_of("/\\", colon + 1);
	if (start == std::string::npos) return std::nullopt;
	const auto authority_end = std::min(url.find_first_of("/\\?#", start), url.size());
	std::string authority = url.substr(start, authority_end - start);
	if (const auto at = authority.rfind('@'); at != std::string::npos) authority = authority.substr(at + 1);
	const auto parsed = parse_http_origin(scheme + "://" + authority);
	if (!parsed) return std::nullopt;
	const std::string rest = url.substr(authority_end, url.find('#', authority_end) - authority_end);
	const auto query = rest.find('?');
	return SourceUrl{ parsed->origin, http::url_normalize_path(rest.substr(0, query)) + (query == std::string::npos ? "" : rest.substr(query)) };
}

//入れ子の上限。Node 版には無いが、C++ はスタックを使うので止める (1 段ごとに要求を 1 回送る)
constexpr int max_block_depth = 200;

void read_body_lines(Board& board, const std::string& id, std::set<std::string>& seen, std::vector<std::string>& lines) {
	if (seen.size() >= max_block_depth || !seen.insert(id).second) throw RequestError::uncertain();
	for (const Json& block : board.blocks(id)) {
		const std::string type = js::joined(js::get(&block, "type"));
		const Json* body = js::get(&block, type);
		if (const Json* text = js::opt(body, "rich_text"); js::truthy(text)) lines.push_back(plain_text(text));
		if (const Json* caption = js::opt(body, "caption"); js::truthy(caption)) lines.push_back(plain_text(caption));
		if (const Json* cells = js::opt(body, "cells"); js::truthy(cells)) {
			std::string row;
			for (std::size_t i = 0; i < js::array(cells).size(); ++i) row += (i ? "\t" : "") + plain_text(&(*cells)[i]);
			lines.push_back(row);
		}
		if (const Json* title = js::opt(body, "title"); js::truthy(title)) lines.push_back(js::joined(title));
		if (const Json* expression = js::opt(body, "expression"); js::truthy(expression)) lines.push_back(js::joined(expression));
		//リンク先や子のページは、それぞれのカードが版を持つので読まない
		const bool separate = type == "child_page" || type == "child_database" || type == "link_to_page" || type == "synced_block";
		if (js::truthy(js::get(&block, "has_children")) && !separate) read_body_lines(board, notion_id(js::get(&block, "id")), seen, lines);
	}
	seen.erase(id);
}

}

std::string Publication::payload() const {
	Json out = Json::object();
	out["title"] = title;
	out["sourceUrl"] = source_url;
	out["body"] = body;
	return lapilli::json::stringify(out);
}

std::vector<std::string> split_text(const std::string& text, std::size_t size) {
	std::vector<std::string> chunks;
	std::string chunk;
	std::size_t units = 0;
	for (std::size_t i = 0; i < text.size();) {
		const auto lead = static_cast<unsigned char>(text[i]);
		const std::size_t bytes = std::min<std::size_t>(lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4, text.size() - i);
		const std::size_t width = lead >= 0xf0 ? 2 : 1;
		if (units + width > size) {
			chunks.push_back(std::move(chunk));
			chunk.clear();
			units = 0;
		}
		chunk.append(text, i, bytes);
		units += width;
		i += bytes;
	}
	if (!chunk.empty()) chunks.push_back(std::move(chunk));
	return chunks;
}

Json notion_text(const std::string& text) {
	Json out = Json::array();
	for (std::string& content : split_text(text, 1000)) {
		Json item = Json::object();
		item["type"] = "text";
		item["text"] = Json::object();
		item["text"]["content"] = std::move(content);
		out.push_back(std::move(item));
	}
	return out;
}

Json page_properties(const Publication& publication, const std::optional<std::string>& team, const Json* tags) {
	Json out = Json::object();
	out["概要"] = Json::object();
	out["概要"]["title"] = notion_text(publication.title);
	out["出典"] = Json::object();
	out["出典"]["url"] = publication.source_url;
	const Json none = Json::array();
	const Json* selected = js::opt(tags, "multi_select");
	const Json& current = js::nullish(selected) ? none : js::array(selected);
	const bool has_design = std::any_of(current.begin(), current.end(), [](const Json& tag) { return js::equals(js::get(&tag, "name"), "設計"); });
	if (!has_design) {
		//人が付けたタグは id で残し、「設計」だけを足す
		Json next = Json::array();
		for (const Json& tag : current) {
			Json kept = Json::object();
			if (const Json* id = js::get(&tag, "id")) kept["id"] = *id;
			next.push_back(std::move(kept));
		}
		Json design = Json::object();
		design["name"] = "設計";
		next.push_back(std::move(design));
		out["タグ"] = Json::object();
		out["タグ"]["multi_select"] = std::move(next);
	}
	if (team) {
		out["チーム"] = Json::object();
		out["チーム"]["select"] = Json::object();
		out["チーム"]["select"]["name"] = *team;
	}
	return out;
}

Publication spec_publication(const std::string& origin, const std::string& project_id, const Json& spec) {
	const auto text = [&](const char* key) { return spec.at(key).get<std::string>(); };
	const auto list = [&](const char* label, const char* key) { return section(label, spec.at(key).get<std::vector<std::string>>()); };
	const std::string code = text("code");
	return {
		text("title"),
		project_url(origin, project_id) + "?tab=spec-review&focus=" + form_encode(code) + "&pfEntity=" + form_encode("spec:" + text("id")),
		join_present({
			code + " | " + text("status") + " | 仕様版 " + text("projectVersion") + " | 編集版 " + number(spec.at("version").get<double>()),
			text("description"), list("受入条件", "acceptance"), list("計測", "measurements"), list("契約", "contracts"), list("実装状態", "implementation"),
		}, "\n\n"),
	};
}

Publication sprint_publication(const std::string& origin, const Sprint& sprint) {
	return {
		sprint.title,
		project_url(origin, sprint.project_id) + "?tab=specs&spec_kind=sprint&sprint=" + form_encode(sprint.id) + "&pfEntity=" + form_encode("sprint:" + sprint.id),
		join_present({
			sprint.goal, stage_label(sprint),
			"実装済 " + number(sprint.implemented) + "/" + number(sprint.total) + " · 体系化済 " + number(sprint.reconstructed) + "/" + number(sprint.total),
			"未実装 " + number(sprint.unimplemented) + " · 未確認 " + number(sprint.unverified),
		}, "\n"),
	};
}

std::optional<std::string> url_origin(const std::string& url) {
	const auto parsed = parse_source(url);
	return parsed ? std::optional(parsed->origin) : std::nullopt;
}

bool is_pf_source(const std::string& source, const std::string& origin) {
	const auto url = parse_source(source);
	if (!url || url->origin != origin || !url->target.starts_with("/projects/")) return false;
	const std::string entity = portus::first_query_value(url->target, "pfEntity").value_or("");
	//^(sprint|spec):.+ ("." は改行に当たらない)
	const std::size_t kind = entity.starts_with("sprint:") ? 7 : entity.starts_with("spec:") ? 5 : 0;
	if (kind == 0 || entity.size() == kind) return false;
	const std::string_view id = std::string_view(entity).substr(kind);
	return !(id.starts_with('\n') || id.starts_with('\r') || id.starts_with("\u2028") || id.starts_with("\u2029"));
}

std::string read_fragment_content(Board& board, const Json& page) {
	const Json* title = js::opt(js::get(js::get(&page, "properties"), "概要"), "title");
	if (!title || !title->is_array()) throw RequestError::uncertain();
	std::vector<std::string> lines;
	std::set<std::string> seen;
	//本文を読んでから題名を足す (Node 版と同じく、本文の失敗が先に出る)
	read_body_lines(board, notion_id(js::get(&page, "id")), seen, lines);
	std::string out = plain_text(title);
	for (const std::string& line : lines) out += "\n" + line;
	return out;
}

void write_requirements(Board& board, const std::string& page_id, const std::string& entity_id, const std::string& content) {
	const std::string prefix = "Pf 仕様要件 " + entity_id + " · ";
	const std::vector<std::string> parts = split_text(content, 12000);
	std::map<double, Json> by_slot;
	std::vector<Json> surplus;	//block.id
	const Json none = Json::array();
	for (const Json& block : board.blocks(page_id)) {
		if (!js::equals(js::get(&block, "type"), "code")) continue;
		const Json* caption_value = js::opt(js::get(&block, "code"), "caption");
		const std::string caption = plain_text(js::nullish(caption_value) ? &none : caption_value);
		if (!caption.starts_with(prefix)) continue;
		const std::string slot_text = caption.substr(prefix.size());
		if (slot_text.empty() || slot_text.front() == '0' || slot_text.find_first_not_of("0123456789") != std::string::npos) continue;
		const double slot = lapilli::js_math::js_to_number(slot_text);
		if (slot > static_cast<double>(parts.size()) || by_slot.contains(slot)) {
			const Json* id = js::get(&block, "id");
			surplus.push_back(id ? *id : Json());
		} else {
			by_slot.emplace(slot, block);
		}
	}
	std::vector<Json> missing;
	for (std::size_t i = 0; i < parts.size(); ++i) {
		Json code = Json::object();
		code["language"] = "plain text";
		code["caption"] = notion_text(prefix + std::to_string(i + 1));
		code["rich_text"] = notion_text(parts[i]);
		Json entry = Json::object();
		const auto found = by_slot.find(static_cast<double>(i + 1));
		if (found == by_slot.end()) {
			entry["type"] = "code";
			entry["code"] = std::move(code);
			missing.push_back(std::move(entry));
			continue;
		}
		const Json* text = js::get(js::get(&found->second, "code"), "rich_text");
		if (plain_text(js::nullish(text) ? &none : text) != parts[i]) {
			entry["code"] = std::move(code);
			board.update_block(notion_id(js::get(&found->second, "id")), entry);
		}
	}
	//1 回の要求の大きさの上限に収まるよう 5 個ずつ足す
	for (std::size_t start = 0; start < missing.size(); start += 5) {
		Json children = Json::array();
		for (std::size_t i = start; i < std::min(start + 5, missing.size()); ++i) children.push_back(missing[i]);
		board.append(page_id, children);
	}
	for (const Json& id : surplus) board.archive_block(notion_id(&id));
}

}
