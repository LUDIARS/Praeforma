// Domain: native-server
#include "pf/repo_root.hpp"

#include <system_error>

#include "lapilli/fs.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace pf {

namespace fs = std::filesystem;

bool looks_like_repo_root(const fs::path& dir) {
	std::error_code ec;
	return fs::is_regular_file(dir / "server" / "package.json", ec) && fs::is_directory(dir / "web", ec);
}

namespace {

std::optional<fs::path> executable_dir() {
#ifdef _WIN32
	std::wstring buf(32768, L'\0');
	const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
	if (n == 0 || n >= buf.size()) return std::nullopt;
	buf.resize(n);
	return fs::path(buf).parent_path();
#else
	std::error_code ec;
	const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
	if (ec) return std::nullopt;
	return exe.parent_path();
#endif
}

std::optional<fs::path> search_upwards(fs::path dir) {
	for (int depth = 0; depth < 16 && !dir.empty(); ++depth) {
		if (looks_like_repo_root(dir)) return dir;
		const fs::path parent = dir.parent_path();
		if (parent == dir) break;
		dir = parent;
	}
	return std::nullopt;
}

}

std::optional<fs::path> resolve_repo_root(const EnvLookup& env) {
	if (const auto explicit_root = env("PRAEFORMA_REPO_ROOT"); explicit_root && !explicit_root->empty()) {
		const fs::path dir = fs::absolute(lapilli::fs::from_utf8(*explicit_root));
		if (looks_like_repo_root(dir)) return dir;
		return std::nullopt;
	}
	if (const auto dir = executable_dir()) {
		if (auto found = search_upwards(*dir)) return found;
	}
	std::error_code ec;
	const fs::path cwd = fs::current_path(ec);
	if (!ec) return search_upwards(cwd);
	return std::nullopt;
}

}
