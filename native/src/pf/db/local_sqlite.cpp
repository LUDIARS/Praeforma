#include "pf/db/local_sqlite.hpp"

#include <filesystem>
#include <system_error>

#include "lapilli/sqlite.hpp"

namespace pf {

DbState probe_local_sqlite(const std::string& path) {
	std::error_code ec;
	if (!std::filesystem::is_regular_file(path, ec)) {
		//Node 版はここで作るが、native はまだ表を作れない。空の DB を作って Node 版と食い違わせない
		return { false, std::string("local sqlite database does not exist yet; start the Node server once to create it") };
	}
	try {
		lapilli::sqlite::OpenOptions options;
		options.create = false;
		//better-sqlite3 の既定に合わせる (外部キーは強制しない)。journal_mode は Node 版が WAL にした状態をそのまま使う
		options.foreign_keys = false;
		auto db = lapilli::sqlite::Database::open(path, options);
		db.exec("SELECT 1");
		db.close();
		return { true, std::nullopt };
	} catch (const lapilli::sqlite::Error& e) {
		return { false, std::string(e.what()) };
	}
}

}
