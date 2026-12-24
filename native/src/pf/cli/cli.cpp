// Domain: native-server
#include "pf/cli/cli.hpp"

#include <cstdio>

#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>

#include "lapilli/fs.hpp"
#endif

namespace pf::cli {

namespace {

#ifdef _WIN32
//メッセージは UTF-8。コンソールの文字コードを、実行している間だけ合わせる
class ConsoleUtf8 {
public:
	ConsoleUtf8() : previous_(GetConsoleOutputCP()) { SetConsoleOutputCP(CP_UTF8); }
	~ConsoleUtf8() {
		if (previous_) SetConsoleOutputCP(previous_);
	}
	ConsoleUtf8(const ConsoleUtf8&) = delete;
	ConsoleUtf8& operator=(const ConsoleUtf8&) = delete;

private:
	UINT previous_;
};
#endif

constexpr const char* kUsage =
	"usage: praeforma-native                 サーバを起動する\n"
	"       praeforma-native migrate         PRAEFORMA_DATABASE_URL へ migration を当てる\n"
	"       praeforma-native db-init         PRAEFORMA_DB_ADMIN_URL で role と database を作る\n"
	"       praeforma-native snapshot --project <pid> --url <Praeforma の URL> [--dir <作業ツリー>]\n";

}

std::vector<std::string> utf8_args([[maybe_unused]] int argc, [[maybe_unused]] char** argv) {
	std::vector<std::string> out;
#ifdef _WIN32
	int count = 0;
	wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
	if (!wide) return out;
	for (int i = 1; i < count; ++i) out.push_back(lapilli::fs::to_utf8(std::filesystem::path(wide[i])));
	LocalFree(wide);
#else
	for (int i = 1; i < argc; ++i) out.emplace_back(argv[i]);
#endif
	return out;
}

int run(const std::vector<std::string>& args, const EnvLookup& env) {
#ifdef _WIN32
	const ConsoleUtf8 console;
#endif
	const std::string command = args.empty() ? "" : args.front();
	const std::vector<std::string> rest(args.begin() + (args.empty() ? 0 : 1), args.end());
	int code = 2;
	if (command == "migrate") code = migrate(rest, env);
	else if (command == "db-init") code = db_init(rest, env);
	else if (command == "snapshot") code = snapshot(rest, env);
	else std::fputs(kUsage, stderr);
	std::fflush(stdout);
	return code;
}

}
