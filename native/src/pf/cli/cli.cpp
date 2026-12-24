// Domain: native-server
#include "pf/cli/cli.hpp"

#include <cstdio>

#include "pf/cli/platform.hpp"

namespace pf::cli {

namespace {

constexpr const char* kUsage =
	"usage: praeforma-native                 サーバを起動する\n"
	"       praeforma-native migrate         PRAEFORMA_DATABASE_URL へ migration を当てる\n"
	"       praeforma-native db-init         PRAEFORMA_DB_ADMIN_URL で role と database を作る\n"
	"       praeforma-native snapshot --project <pid> --url <Praeforma の URL> [--dir <作業ツリー>]\n";

}

int run(const std::vector<std::string>& args, const EnvLookup& env) {
	const ConsoleUtf8 console;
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
