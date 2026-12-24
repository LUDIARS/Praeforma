// Domain: native-server
#include "pf/cli/migrate.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <set>

#include "lapilli/fs.hpp"
#include "lapilli/text.hpp"
#include "pf/cli/cli.hpp"
#include "pf/db/pg.hpp"
#include "pf/repo_root.hpp"

namespace pf::cli {

namespace stdfs = std::filesystem;

namespace {

constexpr std::size_t kMaxSqlBytes = 16 * 1024 * 1024;

//Cernere 標準: もう在る・もう無いの失敗は、適用済みとみなして先へ進む
bool skippable(const std::string& sqlstate) {
	static constexpr std::array<std::string_view, 6> codes = { "42P07", "42701", "42710", "42P01", "42704", "23505" };
	return std::find(codes.begin(), codes.end(), sqlstate) != codes.end();
}

//; の後ろが行末まで空白だけか
bool rest_of_line_is_blank(std::string_view sql, std::size_t from) {
	const std::size_t end = std::min(sql.find('\n', from), sql.size());
	return lapilli::text::js_trim(sql.substr(from, end - from)).empty();
}

//from の $ から始まるドル引用の印 ($$ / $tag$)。無ければ空
std::string_view dollar_tag(std::string_view sql, std::size_t from) {
	const auto word = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; };
	std::size_t i = from + 1;
	if (i < sql.size() && sql[i] == '$') return sql.substr(from, 2);
	if (i >= sql.size() || !word(sql[i])) return {};
	while (i < sql.size() && (word(sql[i]) || (sql[i] >= '0' && sql[i] <= '9'))) ++i;
	if (i >= sql.size() || sql[i] != '$') return {};
	return sql.substr(from, i + 1 - from);
}

//ログに出す、文の先頭 60 文字 (空白の続きは 1 つにする)
std::string head_of(const std::string& statement) {
	const std::string head = lapilli::text::js_slice(statement, 0, 60);
	std::string out;
	for (std::size_t i = 0; i < head.size(); ++i) {
		const bool space = head[i] == ' ' || (head[i] >= '\t' && head[i] <= '\r');
		if (!space) out += head[i];
		else if (out.empty() || out.back() != ' ') out += ' ';
	}
	return out;
}

void run_statements(db::Connection& db, const std::string& sql) {
	for (const std::string& statement : split_sql_statements(sql)) {
		try {
			db.exec(statement);
		} catch (const db::PgError& e) {
			if (!skippable(e.sqlstate())) throw;
			std::printf("  [skip %s] %s…\n", e.sqlstate().c_str(), head_of(statement).c_str());
		}
	}
}

void apply_all(db::Connection& db, const stdfs::path& dir) {
	db.exec("CREATE TABLE IF NOT EXISTS schema_migrations (version text PRIMARY KEY, applied_at timestamptz NOT NULL DEFAULT now())");
	std::set<std::string> applied;
	db.prepare("SELECT version FROM schema_migrations").for_each([&](const db::Row& row) { applied.emplace(row.text(0)); });

	std::vector<std::string> files;
	for (const auto& entry : stdfs::directory_iterator(dir)) {
		std::string name = lapilli::fs::to_utf8(entry.path().filename());
		if (name.ends_with(".sql")) files.push_back(std::move(name));
	}
	std::sort(files.begin(), files.end(), lapilli::text::JsLess());
	for (const std::string& file : files) {
		const std::string version = file.substr(0, file.size() - 4);
		if (applied.contains(version)) {
			std::printf("[migrate] %s (already applied)\n", file.c_str());
			continue;
		}
		std::printf("[migrate] %s applying...\n", file.c_str());
		run_statements(db, lapilli::fs::read_file_or_throw(dir / lapilli::fs::from_utf8(file), kMaxSqlBytes));
		auto insert = db.prepare("INSERT INTO schema_migrations(version) VALUES (?)");
		insert.bind_all(version);
		insert.run();
		std::printf("[migrate] %s done\n", file.c_str());
	}
	std::printf("[migrate] all up-to-date\n");
}

}

std::string strip_leading_comments(std::string_view chunk) {
	std::size_t at = 0;
	while (at < chunk.size()) {
		const std::size_t end = std::min(chunk.find('\n', at), chunk.size());
		const std::string line = lapilli::text::js_trim(chunk.substr(at, end - at));
		if (!line.empty() && !line.starts_with("--")) break;
		at = std::min(end + 1, chunk.size());
	}
	return lapilli::text::js_trim(chunk.substr(at));
}

std::vector<std::string> split_sql_statements(std::string_view sql) {
	std::vector<std::string> out;
	const auto push = [&](std::string_view chunk) {
		if (std::string statement = strip_leading_comments(chunk); !statement.empty()) out.push_back(std::move(statement));
	};
	const std::size_t n = sql.size();
	std::size_t start = 0;
	std::size_t i = 0;
	while (i < n) {
		const char c = sql[i];
		const char next = i + 1 < n ? sql[i + 1] : '\0';
		if (c == '-' && next == '-') {
			i = std::min(sql.find('\n', i), n);
		} else if (c == '/' && next == '*') {
			const std::size_t end = sql.find("*/", i + 2);
			i = end == std::string_view::npos ? n : end + 2;
		} else if (c == '\'' || c == '"') {
			++i;
			while (i < n) {
				if (sql[i] != c) {
					++i;
				} else if (i + 1 < n && sql[i + 1] == c) {
					i += 2;	//'' と "" は引用の中の 1 文字
				} else {
					++i;
					break;
				}
			}
		} else if (c == '$') {
			const std::string_view tag = dollar_tag(sql, i);
			if (tag.empty()) {
				++i;
				continue;
			}
			const std::size_t end = sql.find(tag, i + tag.size());
			i = end == std::string_view::npos ? n : end + tag.size();
		} else if (c == ';' && rest_of_line_is_blank(sql, i + 1)) {
			push(sql.substr(start, i - start));
			start = ++i;
		} else {
			++i;
		}
	}
	push(sql.substr(start));
	return out;
}

int migrate(const std::vector<std::string>& args, const EnvLookup& env) {
	try {
		if (!args.empty()) throw std::runtime_error("unexpected argument: " + args.front());
		const auto root = resolve_repo_root(env);
		if (!root) throw std::runtime_error("repository root not found (set PRAEFORMA_REPO_ROOT)");
		//既定の接続先は npm run migrate と同じ (手元の開発用)
		const auto db = db::Connection::open(env("PRAEFORMA_DATABASE_URL").value_or("postgres://praeforma:praeforma@localhost:5432/praeforma"));
		apply_all(*db, *root / "server" / "migrations");
		return 0;
	} catch (const std::exception& e) {
		std::fflush(stdout);
		std::fprintf(stderr, "[migrate] failed: %s\n", e.what());
		return 1;
	}
}

}
