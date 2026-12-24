// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/astra.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <thread>

#include "lapilli/fs.hpp"
#include "lapilli/one_shot.hpp"
#include "lapilli/process.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a03_concept_sheets/jobs.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"

namespace pf::concept_sheets {

namespace stdfs = std::filesystem;
namespace shot = lapilli::one_shot;
using http::AppError;

namespace {

//出力の上限。紙面は 300,000 バイトまでなので、これを超えるものは読まずに「結果なし」にする (Node 版は上限なし)
constexpr std::size_t kMaxOutput = 16 * 1024 * 1024;

class TempDir {
public:
	TempDir() {
		const stdfs::path base = stdfs::temp_directory_path();
#ifdef _WIN32
		for (int i = 0; i < 16; ++i) {
			path_ = base / ("pf-astra-" + http::new_ulid());
			if (stdfs::create_directory(path_)) return;
		}
		throw std::runtime_error("failed to create a temp dir");
#else
		std::string name = (base / "pf-astra-XXXXXX").string();
		if (!mkdtemp(name.data())) throw std::runtime_error("failed to create a temp dir");	//0700
		path_ = name;
#endif
	}
	~TempDir() {
		//時間切れで止めた直後は、子がファイルを掴んだままのことがある。片付けの失敗で本来の結果・失敗を上書きしない
		std::error_code error;
		for (int i = 0; i < 4; ++i) {
			if (i) std::this_thread::sleep_for(std::chrono::milliseconds(500 * i));
			stdfs::remove_all(path_, error);
			if (!error) return;
		}
		std::fprintf(stderr, "[astra] failed to remove temp dir: %s\n", error.message().c_str());
	}
	TempDir(const TempDir&) = delete;
	TempDir& operator=(const TempDir&) = delete;
	const stdfs::path& path() const { return path_; }

private:
	stdfs::path path_;
};

const char* extension(const std::string& mime) {
	if (mime == "image/png") return "png";
	return mime == "image/jpeg" ? "jpg" : "webp";
}

}

std::string resolve_codex_bin(const EnvLookup& env) {
	if (const auto bin = env("PRAEFORMA_CODEX_BIN"); bin && !bin->empty()) return *bin;
	if (const auto local = env("LOCALAPPDATA"); local && !local->empty()) {
		const stdfs::path installed = lapilli::fs::from_utf8(*local) / "Programs" / "OpenAI" / "Codex" / "bin" / "codex.exe";
		std::error_code error;
		if (stdfs::exists(installed, error)) return lapilli::fs::to_utf8(installed);
	}
	return "codex";
}

AstraResponse run_astra(const std::string& bin, const AstraRequest& request, const std::atomic<bool>* cancel) {
	const TempDir dir;
	std::vector<std::string> images;
	for (std::size_t i = 0; i < request.images.size(); ++i) {
		const SceneImage& image = request.images[i].image;
		const stdfs::path file = dir.path() / ("scene-" + std::to_string(i) + "." + extension(image.mime_type));
		lapilli::fs::write_file(file, image.bytes, false);
		images.push_back("--image=" + lapilli::fs::to_utf8(file));
	}
	const stdfs::path schema = dir.path() / "schema.json", out = dir.path() / "last-message.txt";
	lapilli::fs::write_file(schema, lapilli::json::stringify(request.output_schema), false);
	const std::string model = shot::resolve_model("astra", shot::Provider::codex, lapilli::process::current_environment());
	std::vector<std::string> args = { "exec", "-m", model, "-s", "read-only", "--skip-git-repo-check", "--ephemeral", "--ignore-rules",
		"-C", lapilli::fs::to_utf8(dir.path()), "-c", "model_reasoning_effort=\"" + request.effort + "\"",
		"--output-schema", lapilli::fs::to_utf8(schema), "-o", lapilli::fs::to_utf8(out) };
	//--image は値を続けて取るので、1 枚ずつ = で渡し、最後の - (標準入力から指示を読む) を画像と取り違えさせない
	args.insert(args.end(), images.begin(), images.end());
	args.push_back("-");

	const auto unavailable = [&] { return AppError("astra_unavailable", 503, Json{ { "bin", bin } }); };
	lapilli::process::Spec spec;
	try {
		shot::PrepareOptions prepare;
		prepare.policy = shot::Policy::allow_node_entry;
		shot::Launch launch = shot::prepare(bin, args, prepare);
		spec.argv.push_back(std::move(launch.file));
		spec.argv.insert(spec.argv.end(), launch.args.begin(), launch.args.end());
		spec.env = std::move(launch.env);
	} catch (const shot::ResolutionError& e) {
		//.cmd / .bat を直に指したときは、Node 版と同じく想定外の失敗にする
		if (e.kind() == shot::ResolutionErrorKind::unspawnable) throw;
		throw unavailable();
	}
	spec.env_mode = lapilli::process::EnvMode::replace;
	spec.cwd = dir.path();
	spec.stdin_data = request.prompt;
	spec.timeout = request.timeout;
	//進行ログは読んで捨てる (材料や資格情報を応答やログへ出さない)
	spec.capture_stdout = false;
	spec.stderr_tail_only = true;
	spec.max_stderr = 0;
	const lapilli::process::Result result = lapilli::process::run(spec, cancel);
	if (result.cancelled) throw Cancelled();
	if (result.spawn_error) throw unavailable();
	if (result.timed_out) throw AppError("astra_timeout", 504, Json{ { "timeoutMs", request.timeout.count() } });
	if (!result.ok()) throw AppError("astra_failed", 502, Json{ { "code", result.exit_code < 0 ? Json(nullptr) : Json(result.exit_code) } });
	const auto read = lapilli::fs::read_file(out, kMaxOutput);
	std::string text = lapilli::text::sanitize_utf8(read.bytes);
	if (lapilli::text::js_trim(text).empty()) throw AppError("astra_no_output", 502);
	return { std::move(text), model };
}

}
