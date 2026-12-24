// Domain: native-server
#include "pf/cli/cli.hpp"
#include "pf/cli/platform.hpp"

#include <windows.h>

#include <shellapi.h>

#include "lapilli/fs.hpp"

namespace pf::cli {

ConsoleUtf8::ConsoleUtf8() : previous_(GetConsoleOutputCP()) { SetConsoleOutputCP(CP_UTF8); }

ConsoleUtf8::~ConsoleUtf8() {
	if (previous_) SetConsoleOutputCP(previous_);
}

std::vector<std::string> utf8_args(int, char**) {
	std::vector<std::string> out;
	int count = 0;
	wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
	if (!wide) return out;
	for (int i = 1; i < count; ++i) out.push_back(lapilli::fs::to_utf8(std::filesystem::path(wide[i])));
	LocalFree(wide);
	return out;
}

}
