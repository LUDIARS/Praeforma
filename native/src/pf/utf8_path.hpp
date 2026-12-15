#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace pf {
// The server and Git use UTF-8. On Windows a narrow path uses the active ANSI code page.
inline std::filesystem::path utf8_path(std::string_view value) {
	return std::filesystem::path(std::u8string(value.begin(), value.end()));
}

inline std::string path_utf8(const std::filesystem::path& path) {
	const auto bytes = path.u8string();
	return { bytes.begin(), bytes.end() };
}
}
