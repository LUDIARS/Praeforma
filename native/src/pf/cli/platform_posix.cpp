// Domain: native-server
#include "pf/cli/cli.hpp"
#include "pf/cli/platform.hpp"

namespace pf::cli {

ConsoleUtf8::ConsoleUtf8() = default;
ConsoleUtf8::~ConsoleUtf8() = default;

std::vector<std::string> utf8_args(int argc, char** argv) {
	std::vector<std::string> out;
	for (int i = 1; i < argc; ++i) out.emplace_back(argv[i]);
	return out;
}

}
