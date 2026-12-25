// Domain: scene-editing
#include "pf/routes/generation.hpp"
#include "pf/routes/generation_prompts.hpp"
#include "pf/routes/route_util.hpp"
#include "pf/http/app_error.hpp"
#include "pf/http/hono_query.hpp"
#include "pf/numeric.hpp"
#include "lapilli/text.hpp"
#include <openssl/evp.h>
#include <algorithm>

namespace pf::routes::generation {
using http::AppError;
using lapilli::Json;
namespace {
std::string lower(std::string_view s) {
	std::string out(s);
	for (char& c : out)
		if (c >= 'A' && c <= 'Z')
			c += 32;
	return out;
}
std::optional<std::string> param(std::string_view s, std::string_view key) {
	while (!s.empty()) {
		auto sep = s.find(';');
		if (sep == s.npos)
			break;
		s.remove_prefix(sep + 1);
		auto eq = s.find('=');
		if (eq == s.npos)
			break;
		auto name = lower(lapilli::text::js_trim(std::string(s.substr(0, eq))));
		s.remove_prefix(eq + 1);
		auto quoted = s.starts_with('"');
		if (quoted)
			s.remove_prefix(1);
		auto end = s.find(quoted ? '"' : ';');
		if (name == key)
			return std::string(s.substr(0, end));
		if (end == s.npos)
			break;
		s.remove_prefix(end);
	}
	return {};
}
zod::SchemaPtr layout_schema() {
	using namespace zod;
	auto id = string()->min(1)->max(120), name = string()->min(1)->max(200);
	auto pos = number()->finite()->min(-100000)->max(100000), size = number()->finite()->positive()->max(100000);
	auto state =
		object({{"id", id}, {"name", name}, {"condition", string()->max(1000)}, {"content", string()->max(4000)}})->strict();
	auto frame = object({{"id", id},
						 {"name", name},
						 {"description", string()->max(4000)},
						 {"states", array(state, std::nullopt, 50)},
						 {"x", pos},
						 {"y", pos},
						 {"width", size},
						 {"height", size},
						 {"viewport", object({{"width", size}, {"height", size}})->strict()}})
					 ->strict();
	auto dynamic = object({{"enabled", boolean()},
						   {"source", nullable(string()->max(500))},
						   {"update_condition", nullable(string()->max(1000))}})
					   ->strict();
	auto follow = object({{"target_element_id", id}, {"condition", string()->min(1)->max(1000)}})->strict();
	auto element = object({{"id", id},
						   {"frame_id", id},
						   {"kind", enum_({"box", "text", "button", "input", "image", "list"})},
						   {"label", string()->min(1)->max(300)},
						   {"x", pos},
						   {"y", pos},
						   {"width", size},
						   {"height", size},
						   {"sample_text", nullable(string()->max(2000))},
						   {"dynamic", nullable(dynamic)},
						   {"follow", nullable(follow)}})
					   ->strict();
	auto candidate = object({{"id", id},
							 {"label", name},
							 {"confidence", number()->min(0)->max(1)},
							 {"frame", frame},
							 {"elements", array(element, std::nullopt, 500)},
							 {"notes", array(string()->min(1)->max(1000), std::nullopt, 50)}})
						 ->strict();
	return object({{"candidates", array(candidate, 1, 8)}})->strict();
}
Json vision_result(const std::string& raw) {
	const auto record = parse_model_json(raw);
	if (!record.is_object())
		throw AppError("llm_bad_json", 502);
	const auto field = [&](const char* key) { return record.contains(key) ? record.at(key) : Json(); };
	const auto result = field("result");
	if (field("is_error") == true || field("subtype") == "error")
		throw AppError("llm_failed", 502, Json{{"result", result.is_string() ? result.get<std::string>() : ""}});
	if (record.contains("structured_output"))
		return record.at("structured_output");
	if (!result.is_string())
		throw AppError("llm_bad_json", 502);
	return parse_model_json(result.get<std::string>());
}
} // namespace
// Retain the last part of each name. File contents are never converted to UTF-8.
Upload multipart(const portus::RequestContext& ctx) {
	Upload out;
	auto type = ctx.headers.get("content-type");
	if (lower(type).starts_with("application/x-www-form-urlencoded")) {
		// A form without a file can still have a revision, checked before the file.
		std::string_view rest = ctx.body;
		while (!rest.empty()) {
			auto end = rest.find('&');
			if (auto value = http::hono_query(rest.substr(0, end), "expected_canvas_revision")) out.revision = *value;
			if (end == rest.npos) break;
			rest.remove_prefix(end + 1);
		}
		return out;
	}
	if (!lower(type).starts_with("multipart/form-data"))
		return out;
	auto boundary = param(type, "boundary");
	if (!boundary || boundary->empty() || boundary->size() > 70)
		return out;
	auto marker = "--" + *boundary;
	std::string_view body = ctx.body;
	while (body.starts_with(marker + "\r\n")) {
		body.remove_prefix(marker.size() + 2);
		auto end = body.find("\r\n\r\n");
		if (end == body.npos)
			break;
		auto headers = body.substr(0, end);
		body.remove_prefix(end + 4);
		auto next = body.find("\r\n" + marker);
		if (next == body.npos)
			break;
		std::string_view value = body.substr(0, next);
		body.remove_prefix(next + 2);
		std::string mime = "application/octet-stream", name;
		bool file = false;
		while (!headers.empty()) {
			auto line = headers.substr(0, headers.find("\r\n"));
			auto colon = line.find(':');
			auto key = lower(line.substr(0, colon));
			if (key == "content-disposition") {
				name = param(line, "name").value_or("");
				file = param(line, "filename").has_value() || param(line, "filename*").has_value();
			} else if (key == "content-type" && colon != line.npos)
				mime = lower(lapilli::text::js_trim(std::string(line.substr(colon + 1))));
			if (line.size() == headers.size())
				break;
			headers.remove_prefix(line.size() + 2);
		}
		if (name == "image") {
			out.image.reset();
			if (file)
				out.image = std::string(value);
			out.mime = mime;
		} else if (name == "runtime") {
			out.runtime = std::string(value);
			out.runtime_file = file;
		} else if (name == "expected_canvas_revision")
			out.revision = file ? "NaN" : std::string(value);
	}
	return out;
}

Json analyze(const http::LlmSlot& slot, const http::AppContext& app, const Upload& file, const Json& runtime) {
	using lapilli::json::stringify;
	const auto& bytes = file.image.value();
	if (!has_role({"image/png", "image/jpeg", "image/webp"}, file.mime))
		throw AppError::bad_request("unsupported_image_type");
	if (bytes.empty() || bytes.size() > 10 * 1024 * 1024)
		throw AppError::bad_request("image_size_out_of_range");
	if (!(file.mime == "image/png" && bytes.starts_with("\x89PNG\r\n\x1a\n")) &&
		!(file.mime == "image/jpeg" && bytes.starts_with("\xff\xd8\xff")) &&
		!(file.mime == "image/webp" && bytes.starts_with("RIFF") && bytes.size() >= 12 && bytes.compare(8, 4, "WEBP") == 0))
		throw AppError::bad_request("image_signature_mismatch");
	std::string data(4 * ((bytes.size() + 2) / 3) + 1, '\0');
	// NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast): OpenSSL の入出力はバイト列 (§C2.5)
	auto length = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(data.data()),
								  reinterpret_cast<const unsigned char*>(bytes.data()), checked_narrow<int>(bytes.size()));
	// NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
	data.resize(length);
	std::string prompt = prompts::vision;
	if (!runtime.is_null())
		prompt += prompts::runtime + stringify(runtime) + "\n";
	prompt += prompts::example;
	Json source = {{"type", "base64"}, {"media_type", file.mime}, {"data", std::move(data)}};
	Json content = Json::array({Json{{"type", "text"}, {"text", prompt}}, Json{{"type", "image"}, {"source", source}}});
	Json message = {{"type", "user"}, {"message", Json{{"role", "user"}, {"content", content}}}};
	auto value = vision_result(run(slot, Mode::vision, stringify(message) + "\n", app));
	static const auto schema = layout_schema();
	auto parsed = zod::safe_parse(*schema, &value);
	if (!parsed.success())
		throw AppError("llm_bad_image_layout", 502, parsed.flatten());
	std::set<std::string> observed;
	if (!runtime.is_null())
		for (const auto& n : runtime.at("nodes"))
			observed.insert(n.at("id").get<std::string>());
	for (auto& candidate : parsed.data->at("candidates")) {
		std::set<std::string> ids;
		auto& elements = candidate.at("elements");
		for (auto& e : elements)
			ids.insert(e.at("id").get<std::string>());
		for (auto& e : elements) {
			auto& follow = e.at("follow");
			if (ids.size() != elements.size() || e.at("frame_id") != candidate.at("frame").at("id") ||
				(!follow.is_null() && !ids.contains(follow.at("target_element_id").get<std::string>())))
				throw AppError("llm_bad_image_layout", 502, Json{{"reason", "invalid_element_reference"}});
			if (runtime.is_null() || e.at("dynamic").is_null())
				continue;
			auto& ref = e.at("dynamic").at("source");
			if (ref.is_string() && ref != "" && !observed.contains(ref.get<std::string>())) {
				ref = nullptr;
				if (candidate.at("notes").size() < 50)
					candidate.at("notes").push_back(e.at("label").get<std::string>() +
													": 対応する観測ノードを確認できないため、対応付けを外しました。");
			}
		}
	}
	return Json{{"fingerprint", "sha256:" + digest(bytes)}, {"candidates", parsed.data->at("candidates")}};
}
} // namespace pf::routes::generation
