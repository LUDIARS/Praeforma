// Domain: reference-materials
#include "pf/areas/a09_references/reference_content.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>

#include "lapilli/text.hpp"
#include "lapilli/url.hpp"
#include "pf/areas/a09_references/whatwg_url.hpp"
#include "pf/areas/a10_acceptance_events/v8_json_error.hpp"
#include "pf/config.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/net/outbound.hpp"

namespace pf::references {

using http::AppError;
using lapilli::Json;

namespace {

//相手の JSON を読む途中で JS が投げる例外。message は Error の message
struct JsError : std::runtime_error {
	explicit JsError(const std::string& text) : std::runtime_error(text), message(lapilli::text::to_utf16(text)) {}
	explicit JsError(std::u16string text) : std::runtime_error("SyntaxError"), message(std::move(text)) {}
	std::u16string message;
};

ContentResult failed(std::u16string message) { return { .ok = false, .message = std::move(message), .markdown = {}, .title = {} }; }
ContentResult failed(const std::string& message) { return failed(lapilli::text::to_utf16(message)); }

//値が無い (undefined) か null
bool nullish(const Json* value) { return !value || value->is_null(); }

//value[key]。null なら JS と同じ TypeError。オブジェクトでなければ undefined
const Json* read(const Json* value, const char* key) {
	if (nullish(value)) throw JsError(std::string("Cannot read properties of ") + (value ? "null" : "undefined") + " (reading '" + key + "')");
	if (!value->is_object()) return nullptr;
	const auto it = value->find(key);
	return it == value->end() ? nullptr : &*it;
}
//value?.[key]
const Json* read_optional(const Json* value, const char* key) { return nullish(value) ? nullptr : read(value, key); }

//(value ?? []) に .map を呼ぶ。expression は V8 が文言に出す式
const Json& array_or_empty(const Json* value, const char* expression) {
	static const Json empty = Json::array();
	if (nullish(value)) return empty;
	if (!value->is_array()) throw JsError(std::string(expression) + ".map is not a function");
	return *value;
}

//Array#join が 1 つの要素に使う文字列化 (null は空)
std::string joined(const Json* value) {
	if (nullish(value)) return "";
	if (value->is_string()) return value->get<std::string>();
	if (value->is_boolean()) return value->get<bool>() ? "true" : "false";
	if (value->is_number()) return lapilli::json::number_to_js_string(lapilli::json::js_number_value(*value));
	if (value->is_array()) {
		std::string out;
		for (std::size_t i = 0; i < value->size(); ++i) out += (i ? "," : "") + joined(&(*value)[i]);
		return out;
	}
	return "[object Object]";
}

//fetch(url, { headers }) の本文。通信の失敗は fetch の Error の message にする
portus::FetchResponse get(const std::string& url, const std::string& token, portus::HeaderList headers) {
	net::Request req;
	req.headers = std::move(headers);
	//Headers は値の前後の空白と改行を落とす
	const auto last = token.find_last_not_of(" \t\r\n");
	req.headers.emplace_back("authorization", last == std::string::npos ? "Bearer" : "Bearer " + token.substr(0, last + 1));
	req.timeout_ms = open_ended_timeout_ms;
	try {
		return net::request(url, req);
	} catch (const net::OutboundError&) {
		throw JsError("fetch failed");	//時間切れも undici の内側の打ち切りなので同じ文言
	}
}

//await res.json()
Json parse_body(const std::string& body) {
	if (auto parsed = json::js_parse_body(body)) return std::move(*parsed);
	std::string text = lapilli::text::sanitize_utf8(body);
	if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
	//js_parse_body が拒むのに V8 が読めるのは、入れ子が深すぎるときだけ
	throw JsError(json::v8_json_error(text).value_or(u"Unexpected end of JSON input"));
}

//設定が空文字列なら無いのと同じ
std::optional<std::string> setting(const char* name) {
	auto value = process_env(name);
	return value && !value->empty() ? value : std::nullopt;
}

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

//url.match(/([a-f0-9]{32})/i)
std::optional<std::string> notion_page_id(const std::string& url) {
	std::size_t run = 0;
	for (std::size_t i = 0; i < url.size(); ++i) {
		run = is_hex(url[i]) ? run + 1 : 0;
		if (run == 32) return url.substr(i - 31, 32);
	}
	return std::nullopt;
}

std::string block_to_markdown(const Json& block) {
	const Json* type_value = read(&block, "type");
	const std::string type = type_value && type_value->is_string() ? type_value->get<std::string>() : "";
	//block[type]: 文字列でない type は文字列にしてキーに使う
	const std::string key = !type_value ? "undefined" : type_value->is_null() ? "null" : joined(type_value);
	const Json* data = read(&block, key.c_str());
	std::string text;
	for (const Json& item : array_or_empty(read_optional(data, "rich_text"), "rt")) text += joined(read(&item, "plain_text"));
	if (type == "heading_1") return "# " + text;
	if (type == "heading_2") return "## " + text;
	if (type == "heading_3") return "### " + text;
	if (type == "bulleted_list_item") return "- " + text;
	if (type == "numbered_list_item") return "1. " + text;
	if (type == "quote") return "> " + text;
	if (type == "code") return "```\n" + text + "\n```";
	if (type == "divider") return "---";
	return text;
}

//url.match(/\/document\/d\/([a-zA-Z0-9_-]+)/)
std::optional<std::string> google_document_id(const std::string& url) {
	constexpr std::string_view head = "/document/d/";
	for (auto at = url.find(head); at != std::string::npos; at = url.find(head, at + 1)) {
		std::size_t end = at + head.size();
		while (end < url.size() && (is_digit(url[end]) || (url[end] >= 'a' && url[end] <= 'z') || (url[end] >= 'A' && url[end] <= 'Z') || url[end] == '_' || url[end] == '-')) ++end;
		if (end > at + head.size()) return url.substr(at + head.size(), end - at - head.size());
	}
	return std::nullopt;
}

//JS の真偽
bool truthy(const Json* value) {
	if (nullish(value)) return false;
	if (value->is_boolean()) return value->get<bool>();
	if (value->is_number()) return lapilli::json::js_number_value(*value) != 0;
	return !value->is_string() || !value->get_ref<const std::string&>().empty();
}

std::string google_markdown(const Json* elements) {
	std::string out;
	if (nullish(elements) || elements->is_string()) return out;	//文字列は 1 文字ずつ回るが、段落は無い
	if (!elements->is_array()) throw JsError("elements is not iterable");
	bool first = true;
	for (const Json& element : *elements) {
		const Json* paragraph = read(&element, "paragraph");
		if (!truthy(paragraph)) continue;
		std::string text;
		for (const Json& item : array_or_empty(read(paragraph, "elements"), "(para.elements ?? [])"))
			text += joined(read_optional(read(&item, "textRun"), "content"));
		const std::string line = lapilli::text::js_trim_end(text);
		if (line.empty()) continue;	//text.trim() が空なら trimEnd も空
		if (!first) out += "\n";
		out += line;
		first = false;
	}
	return out;
}

std::string base64(std::string_view bytes) {
	static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	for (std::size_t i = 0; i < bytes.size(); i += 3) {
		const std::size_t n = std::min<std::size_t>(3, bytes.size() - i);
		unsigned v = 0;
		for (std::size_t k = 0; k < 3; ++k) v = v << 8 | (k < n ? static_cast<unsigned char>(bytes[i + k]) : 0u);
		for (std::size_t k = 0; k < 4; ++k) out += k <= n ? table[v >> (18 - 6 * k) & 63] : '=';
	}
	return out;
}

void replace_all(std::string& text, std::string_view from, std::string_view to) {
	std::string out;
	std::size_t at = 0;
	for (auto next = text.find(from); next != std::string::npos; next = text.find(from, at)) {
		out.append(text, at, next - at).append(to);
		at = next + from.size();
	}
	out.append(text, at);
	text = std::move(out);
}

//text.replace(/<head[^>]*>/g, to)。min_inner は < と > の間の最小の長さ (head を含まない)
void replace_tags(std::string& text, std::string_view head, std::size_t min_inner, std::string_view to) {
	std::string out;
	std::size_t at = 0, from = 0;
	while ((from = text.find(head, from)) != std::string::npos) {
		const auto close = text.find('>', from + head.size());
		if (close == std::string::npos) break;	//この後ろに > が無いので、もう当たらない
		if (close - from - head.size() < min_inner) {
			++from;
			continue;
		}
		out.append(text, at, from - at).append(to);
		at = from = close + 1;
	}
	out.append(text, at);
	text = std::move(out);
}

//pathname.match(/\/pages\/(\d+)(?:\/|$)/)
std::optional<std::string> confluence_page_id(const std::string& pathname) {
	constexpr std::string_view head = "/pages/";
	for (auto at = pathname.find(head); at != std::string::npos; at = pathname.find(head, at + 1)) {
		const std::size_t start = at + head.size();
		std::size_t end = start;
		while (end < pathname.size() && is_digit(pathname[end])) ++end;
		if (end > start && (end == pathname.size() || pathname[end] == '/')) return pathname.substr(start, end - start);
	}
	return std::nullopt;
}

}

ContentResult fetch_notion(const std::string& url) {
	const auto token = setting("NOTION_INTEGRATION_TOKEN");
	if (!token) return failed("NOTION_INTEGRATION_TOKEN not set");
	const auto id = notion_page_id(url);
	if (!id) return failed("page_id not detected in URL");
	const std::string page = id->substr(0, 8) + "-" + id->substr(8, 4) + "-" + id->substr(12, 4) + "-" + id->substr(16, 4) + "-" + id->substr(20);
	try {
		const auto res = get("https://api.notion.com/v1/blocks/" + page + "/children?page_size=100", *token, { { "notion-version", "2022-06-28" } });
		if (!res.ok()) return failed("Notion API " + std::to_string(res.status));
		const Json body = parse_body(res.body);
		std::string markdown;
		for (const Json& block : array_or_empty(read(&body, "results"), "(body.results ?? [])")) {
			const std::string text = block_to_markdown(block);
			if (text.empty()) continue;
			if (!markdown.empty()) markdown += "\n\n";
			markdown += text;
		}
		return { .ok = true, .message = {}, .markdown = std::move(markdown), .title = "Notion document" };
	} catch (const JsError& e) {
		return failed(e.message);
	}
}

ContentResult fetch_google_docs(const std::string& url) {
	const auto token = setting("GOOGLE_DOCS_TOKEN");
	if (!token) return failed("GOOGLE_DOCS_TOKEN not set");
	const auto id = google_document_id(url);
	if (!id) return failed("document_id not detected in URL");
	try {
		const auto res = get("https://docs.googleapis.com/v1/documents/" + *id, *token, {});
		if (!res.ok()) return failed("Google Docs API " + std::to_string(res.status));
		const Json body = parse_body(res.body);
		std::string markdown = google_markdown(read_optional(read(&body, "body"), "content"));
		const Json* title = read(&body, "title");
		return { .ok = true, .message = {}, .markdown = std::move(markdown), .title = nullish(title) ? Json("Google Doc") : *title };
	} catch (const JsError& e) {
		return failed(e.message);
	}
}

std::string build_confluence_request(const std::string& url, const std::string& origin) {
	const auto trusted = parse_whatwg_url(origin);
	const auto document = trusted ? parse_whatwg_url(url) : std::nullopt;
	if (!document) throw AppError::bad_request("confluence_origin_invalid");
	if (trusted->protocol != "https:" || !trusted->username.empty() || !trusted->password.empty()
		|| trusted->pathname != "/" || !trusted->search.empty() || !trusted->hash.empty()) {
		throw AppError::bad_request("confluence_origin_invalid");
	}
	if (document->origin != trusted->origin || !document->username.empty() || !document->password.empty()) {
		throw AppError::forbidden("confluence_origin_not_allowed");
	}
	auto page = confluence_page_id(document->pathname);
	if (!page) page = lapilli::url::query_get(lapilli::url::parse_query(document->search), "pageId");
	if (!page || page->empty() || !std::all_of(page->begin(), page->end(), is_digit)) throw AppError::bad_request("confluence_page_id_required");
	return trusted->origin + "/wiki/rest/api/content/" + *page + "?expand=body.storage";
}

std::string confluence_text(std::string_view storage) {
	std::string text(storage);
	replace_all(text, "</p>", "\n");
	replace_tags(text, "<br", 0, "\n");
	replace_tags(text, "<", 1, "");
	replace_all(text, "&nbsp;", " ");
	replace_all(text, "&amp;", "&");
	replace_all(text, "&lt;", "<");
	replace_all(text, "&gt;", ">");
	return lapilli::text::js_trim(text);
}

ContentResult fetch_confluence(const std::string& url) {
	const auto origin = setting("CONFLUENCE_ORIGIN"), user = setting("CONFLUENCE_USER"), token = setting("CONFLUENCE_TOKEN");
	if (!origin || !user || !token) return failed("confluence_unconfigured");
	const std::string target = build_confluence_request(url, *origin);
	try {
		net::Request req;
		req.redirect = net::Redirect::error;
		req.deadline = net::Deadline::abort_signal;
		req.timeout_ms = 30'000;
		req.headers = { { "authorization", "Basic " + base64(*user + ":" + *token) }, { "accept", "application/json" } };
		const auto res = net::request(target, req);
		if (!res.ok()) return failed("Confluence API " + std::to_string(res.status));
		const Json body = parse_body(res.body);
		const Json* title = read(&body, "title");
		const Json* value = read_optional(read_optional(read(&body, "body"), "storage"), "value");
		if (!nullish(value) && !value->is_string()) throw JsError("replace is not a function");
		return { .ok = true, .message = {}, .markdown = confluence_text(nullish(value) ? "" : value->get<std::string>()),
			.title = nullish(title) ? Json("Confluence page") : *title };
	} catch (const JsError&) {
		return failed("confluence_fetch_failed");
	} catch (const net::OutboundError&) {
		return failed("confluence_fetch_failed");
	}
}

}
