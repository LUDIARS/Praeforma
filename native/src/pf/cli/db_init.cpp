// Domain: native-server
#include "pf/cli/db_init.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>

#include "lapilli/url.hpp"
#include "pf/areas/a09_references/whatwg_url.hpp"
#include "pf/cli/cli.hpp"
#include "pf/db/pg.hpp"

namespace pf::cli {

namespace {

//^[a-z_][a-z0-9_]*$
bool is_sql_identifier(const std::string& text) {
	const auto first = [](char c) { return (c >= 'a' && c <= 'z') || c == '_'; };
	return !text.empty() && first(text.front()) && std::all_of(text.begin(), text.end(), [&](char c) { return first(c) || (c >= '0' && c <= '9'); });
}

bool is_postgres(const references::WhatwgUrl& url) { return url.protocol == "postgres:" || url.protocol == "postgresql:"; }

bool exists(db::Connection& db, const char* sql, const std::string& name) {
	auto query = db.prepare(sql);
	query.bind_all(name);
	return query.first([](const db::Row&) { return true; }).has_value();
}

void initialize(const DbInitConfig& config) {
	const auto& [admin_url, role, password, database] = config;
	const auto db = db::Connection::open(admin_url);
	if (exists(*db, "SELECT 1 FROM pg_roles WHERE rolname = ?", role)) {
		std::printf("[db-init] role %s exists (password は変更しない)\n", role.c_str());
	} else {
		//CREATE ROLE は値の引数を受けないので、password は DB 自身に引用させる。role と database は識別子の文字だけと確かめてある
		auto quote = db->prepare("SELECT quote_literal(?::text) AS literal");
		quote.bind_all(password);
		const auto literal = quote.first([](const db::Row& row) { return std::string(row.text(0)); });
		if (!literal || literal->empty()) throw std::runtime_error("PostgreSQL did not quote the role password");
		db->exec("CREATE ROLE " + role + " WITH LOGIN PASSWORD " + *literal);
		std::printf("[db-init] role %s created\n", role.c_str());
	}
	if (exists(*db, "SELECT 1 FROM pg_database WHERE datname = ?", database)) {
		std::printf("[db-init] database %s exists\n", database.c_str());
	} else {
		db->exec("CREATE DATABASE " + database + " OWNER " + role);
		std::printf("[db-init] database %s created (owner %s)\n", database.c_str(), role.c_str());
	}
	db->exec("GRANT CONNECT ON DATABASE " + database + " TO " + role);
	//public スキーマの権限は、作ったデータベースの側で付ける
	db::Connection::open(admin_url, database)->exec("GRANT USAGE, CREATE ON SCHEMA public TO " + role);
	std::printf("[db-init] done。続けて praeforma-native migrate を実行してください\n");
}

}

DbInitConfig parse_db_init_config(const std::optional<std::string>& admin_text, const std::optional<std::string>& app_text) {
	if (!admin_text || admin_text->empty()) throw DbInitConfigError("PRAEFORMA_DB_ADMIN_URL が未設定です。CREATE DATABASE 権限のある接続 URL を渡してください。");
	const auto admin = references::parse_whatwg_url(*admin_text);
	if (!admin) throw DbInitConfigError("PRAEFORMA_DB_ADMIN_URL は有効な PostgreSQL URL ではありません。");
	const auto app = references::parse_whatwg_url(app_text.value_or("postgres://praeforma:praeforma@localhost:5432/praeforma"));
	if (!app) throw DbInitConfigError("PRAEFORMA_DATABASE_URL は有効な PostgreSQL URL ではありません。");
	if (!is_postgres(*admin)) throw DbInitConfigError("PRAEFORMA_DB_ADMIN_URL の scheme は postgres/postgresql に限ります。");
	if (!is_postgres(*app)) throw DbInitConfigError("PRAEFORMA_DATABASE_URL の scheme は postgres/postgresql に限ります。");

	const auto role = lapilli::url::decode_uri_component(app->username);
	const auto password = lapilli::url::decode_uri_component(app->password);
	const auto database = lapilli::url::decode_uri_component(app->pathname.starts_with('/') ? app->pathname.substr(1) : app->pathname);
	if (!role || !password || !database) throw DbInitConfigError("PRAEFORMA_DATABASE_URL に不正な percent encoding があります。");
	if (!is_sql_identifier(*role) || !is_sql_identifier(*database)) throw DbInitConfigError("role/database 名は ^[a-z_][a-z0-9_]*$ に限ります。");
	if (password->empty() || password->find('\0') != std::string::npos) throw DbInitConfigError("PRAEFORMA_DATABASE_URL の password は空または NUL を含められません。");
	return { *admin_text, *role, *password, *database };
}

int db_init(const std::vector<std::string>& args, const EnvLookup& env) {
	try {
		if (!args.empty()) throw DbInitConfigError("unexpected argument: " + args.front());
		initialize(parse_db_init_config(env("PRAEFORMA_DB_ADMIN_URL"), env("PRAEFORMA_DATABASE_URL")));
		return 0;
	} catch (const DbInitConfigError& e) {
		std::fflush(stdout);
		std::fprintf(stderr, "[db-init] %s\n", e.what());
	} catch (const std::exception& e) {
		//Postgres の文言には SQL (引用した password) が入りうるので、番号だけを出す
		const auto* pg = dynamic_cast<const db::PgError*>(&e);
		const std::string code = pg && !pg->sqlstate().empty() ? " (PostgreSQL " + pg->sqlstate() + ")" : "";
		std::fflush(stdout);
		std::fprintf(stderr, "[db-init] 初期化に失敗しました%s。接続設定と権限を確認してください。\n", code.c_str());
	}
	return 1;
}

}
