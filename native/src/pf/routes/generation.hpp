// Domain: spec-authoring
#pragma once
#include "pf/http/app.hpp"
#include "pf/http/wait_slots.hpp"
#include "lapilli/json.hpp"
#include <atomic>
#include <mutex>
#include <stdexcept>
#include <set>

namespace pf::routes::generation {
// One process-wide set per family. Only acquisition and release take the mutex.
//Thread-safety: thread-safe (Guard を通して使う。projects は mutex を持って触る)
struct Active {
	std::mutex mutex;
	std::set<std::string> projects;
};
class Guard {
	Active& active;
	std::string project;

  public:
	Guard(Active&, const std::string&, const char* error, size_t limit = SIZE_MAX);
	~Guard();
	Guard(const Guard&) = delete;
	Guard& operator=(const Guard&) = delete;
};
// 起動の形はどれも同じ。vision は画像を渡す引数が付き、writer (manual、reconstruction) は失敗のコードと出力の上限が違う
enum class Mode { parts, boundary, vision, manual, reconstruction, plain };
//呼ぶ側が取り消した (失敗ではないので AppError にしない)
class LlmCancelled : public std::runtime_error {
public:
	LlmCancelled() : std::runtime_error("llm cancelled") {}
};
//枠は呼ぶ側が、保存や 1 回目の実行より前に取る (途中で断らないため)
//cancel を渡すと、立ったときに子プロセスを止めて LlmCancelled を投げる。渡さなければ、サーバの終了だけを見る
std::string run(const http::LlmSlot&, Mode mode, const std::string& input, const http::AppContext& app, const std::atomic<bool>* cancel = nullptr);
lapilli::Json extract(std::string_view raw);
// JSON.parse。読めなければ llm_bad_json (detail は Node の String(e) と同じ reason と more)
lapilli::Json parse_model_json(std::string_view text, const lapilli::Json& more = lapilli::Json::object());
std::string digest(std::string_view text);
struct Upload {
	std::optional<std::string> image, revision, runtime;
	std::string mime;
	bool runtime_file = false;
};
Upload multipart(const portus::RequestContext&);
lapilli::Json analyze(const http::LlmSlot&, const http::AppContext&, const Upload&, const lapilli::Json& runtime = nullptr);
} // namespace pf::routes::generation
