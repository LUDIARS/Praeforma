// Domain: spec-authoring
#include "pf/routes/generation.hpp"
#include "pf/json/v8_json_error.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/runtime/runtime.hpp"
#include "lapilli/one_shot.hpp"
#include "lapilli/text.hpp"
#include <openssl/evp.h>

namespace pf::routes::generation {
using http::AppError;
using lapilli::Json;
Guard::Guard(Active& a, const std::string& pid, const char* error, size_t limit) : active(a), project(pid) {
	std::lock_guard lock(active.mutex);
	if (active.projects.size() >= limit || !active.projects.insert(pid).second)
		throw AppError(error, 429);
}
Guard::~Guard() {
	std::lock_guard lock(active.mutex);
	active.projects.erase(project);
}

std::string run(const http::LlmSlot&, Mode mode, const std::string& input, const http::AppContext& app, const std::atomic<bool>* cancel) {
	namespace shot = lapilli::one_shot;
	const bool writer = mode == Mode::manual || mode == Mode::reconstruction;
	const std::string prefix = mode == Mode::manual ? "manual_" : "llm_";
	const std::string bin = process_env("PRAEFORMA_CLAUDE_BIN").value_or("claude");
	auto model = process_env("PRAEFORMA_CLAUDE_MODEL").value_or("");
	if (model.empty())
		model = "sonnet";
	//どの用途でも同じ起動の形: 道具・コマンド・利用者の設定・MCP を使わせず、会話を残さない。作業フォルダはリポの根
	std::vector<std::string> args = {"-p", "--tools", "", "--disable-slash-commands", "--no-session-persistence", "--setting-sources",
									 "", "--strict-mcp-config", "--mcp-config", R"({"mcpServers":{}})"};
	shot::RunOptions opts;
	opts.timeout = std::chrono::seconds(120);
	opts.cwd = app.repo_root;
	opts.max_stdout = writer ? 300000 : 1024 * 1024;
	opts.max_stderr = 64 * 1024;
	if (mode == Mode::vision) {
		args.insert(
			args.end(),
			{"--input-format", "stream-json", "--output-format", "json", "--json-schema",
			 R"({"type":"object","properties":{"candidates":{"type":"array","minItems":1,"maxItems":8,"items":{"type":"object"}}},"required":["candidates"],"additionalProperties":false})"});
		opts.max_stdout = 5 * 1024 * 1024;
	}
	args.insert(args.end(), {"--model", model});
	shot::PrepareOptions prepare;
	prepare.policy = shot::Policy::allow_node_entry;
	lapilli::process::Result result;
	//応答には、標準エラーも実行ファイルの場所も入れない
	const auto unavailable = [&](const std::string& code) {
		if (writer) return AppError(prefix + "writer_unavailable", 503);
		return AppError("llm_unavailable", 503, Json{{"reason", code}});
	};
	try {
		auto launch = shot::prepare(bin, args, prepare);
		result = shot::run(launch, input, opts, cancel ? cancel : stop_flag().get());
	} catch (const shot::ResolutionError&) {
		throw unavailable("ENOENT");
	} catch (const shot::OneShotError&) {
		throw AppError(prefix + (writer ? "writer_unavailable" : "spawn_failed"), 503);
	}
	if (cancel && result.cancelled)
		throw LlmCancelled();
	if (result.spawn_error)
		throw unavailable(result.spawn_error->errno_name);
	if (result.timed_out) {
		if (writer)
			throw AppError(prefix + "generation_timeout", 504);
		throw AppError("llm_timeout", 504, Json{{"timeoutMs", 120000}});
	}
	auto out = lapilli::text::sanitize_utf8(result.out);
	if (result.output_overflow || (writer && lapilli::text::js_length(out) > 100000))
		throw AppError(prefix + (writer ? "generation_too_large" : "output_too_large"), 502);
	if (!result.ok()) {
		if (writer)
			throw AppError(prefix + "generation_failed", 502);
		throw AppError("llm_failed", 502,
					   Json{{"code", result.exit_code < 0 ? Json() : Json(result.exit_code)}});
	}
	return out;
}

// 絵文字の途中で切れた文言は U+FFFD になる (Node 版の応答は \ud83d の表記。Json の文字列は UTF-8 なので持てない)
Json parse_model_json(std::string_view text, const Json& more) {
	if (const auto message = json::v8_json_error(text)) {
		Json detail{{"reason", "SyntaxError: " + json::utf16_to_utf8(*message)}};
		detail.update(more);
		throw AppError("llm_bad_json", 502, std::move(detail));
	}
	auto value = json::js_parse_body(text);
	if (!value) throw AppError("llm_bad_json", 502, more);
	return std::move(*value);
}

Json extract(std::string_view raw) {
	auto trimmed = lapilli::text::js_trim(std::string(raw));
	std::string_view body = trimmed;
	auto fence = body.find("```");
	if (fence != body.npos) {
		auto end = body.find("```", fence + 3);
		if (end != body.npos)
			body = body.substr(fence + 3, end - fence - 3);
	}
	auto start = body.find_first_of("[{");
	auto end = start == body.npos ? body.npos : body.rfind(body[start] == '{' ? '}' : ']');
	if (end == body.npos || end <= start)
		throw AppError("llm_no_json", 502, Json{{"excerpt", lapilli::text::js_slice(trimmed, 0, 500)}});
	auto slice = body.substr(start, end - start + 1);
	return parse_model_json(slice, Json{{"excerpt", lapilli::text::js_slice(std::string(slice), 0, 500)}});
}
std::string digest(std::string_view text) {
	unsigned char hash[EVP_MAX_MD_SIZE];
	unsigned int length = 0;
	if (EVP_Digest(text.data(), text.size(), hash, &length, EVP_sha256(), nullptr) != 1)
		throw std::runtime_error("sha256 failed");
	static const char* hex = "0123456789abcdef";
	std::string out;
	for (unsigned int i = 0; i < length; ++i) {
		out += hex[hash[i] >> 4];
		out += hex[hash[i] & 15];
	}
	return out;
}
} // namespace pf::routes::generation
