// Domain: native-server
#include "pf/db/pg.hpp"

#include <libpq-fe.h>

#include <stdexcept>
#include <utility>

#include "lapilli/json.hpp"

namespace pf::db {

namespace {

std::string trimmed_error(const char* message) {
	std::string s = message ? message : "";
	while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
	return s;
}

struct ResultDeleter {
	void operator()(PGresult* r) const { PQclear(r); }
};

[[noreturn]] void throw_result(const PGresult* result) {
	const char* state = PQresultErrorField(result, PG_DIAG_SQLSTATE);
	throw PgError("postgres: " + trimmed_error(PQresultErrorMessage(result)), state ? state : "");
}

}

bool is_unique_violation(const std::exception& e) {
	const auto* pg = dynamic_cast<const PgError*>(&e);
	return pg && pg->sqlstate() == "23505";
}

bool ping(const std::string& url) {
	const char* const keys[] = { "dbname", "connect_timeout", nullptr };
	const char* const values[] = { url.c_str(), "2", nullptr };
	return PQpingParams(keys, values, 1) == PQPING_OK;
}

std::string number_placeholders(std::string_view sql) {
	std::string out;
	out.reserve(sql.size() + 8);
	int n = 0;
	char quote = 0;
	for (char c : sql) {
		if (quote) {
			if (c == quote) quote = 0;
			out.push_back(c);
		} else if (c == '\'' || c == '"') {
			quote = c;
			out.push_back(c);
		} else if (c == '?') {
			out += "$" + std::to_string(++n);
		} else {
			out.push_back(c);
		}
	}
	return out;
}

int Row::columns() const { return PQnfields(result_); }
bool Row::is_null(int column) const { return PQgetisnull(result_, row_, column) != 0; }
std::string_view Row::text(int column) const {
	return std::string_view(PQgetvalue(result_, row_, column), static_cast<std::size_t>(PQgetlength(result_, row_, column)));
}
std::optional<std::string> Row::optional_text(int column) const {
	if (is_null(column)) return std::nullopt;
	return std::string(text(column));
}

void Statement::set(int index, std::optional<std::string> value) {
	if (index < 1) throw std::invalid_argument("parameter index starts at 1");
	if (params_.size() < static_cast<std::size_t>(index)) params_.resize(static_cast<std::size_t>(index));
	params_[static_cast<std::size_t>(index) - 1] = std::move(value);
}

void Statement::bind_number(int index, double value) { set(index, lapilli::json::number_to_js_string(value)); }

void Statement::for_each(const std::function<void(const Row&)>& fn) {
	std::vector<const char*> values;
	values.reserve(params_.size());
	for (const auto& p : params_) {
		//libpq へは C 文字列で渡る。NUL の後ろを黙って落とさず、Postgres が拒んだときと同じ失敗にする
		if (p && p->find('\0') != std::string::npos) throw PgError("postgres: ERROR:  invalid byte sequence for encoding \"UTF8\": 0x00", "22021");
		values.push_back(p ? p->c_str() : nullptr);
	}
	std::unique_ptr<PGresult, ResultDeleter> result(PQexecParams(conn_->conn_, sql_.c_str(), checked_narrow<int>(values.size()),
		nullptr, values.data(), nullptr, nullptr, 0));
	const auto status = PQresultStatus(result.get());
	if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK) {
		throw_result(result.get());
	}
	const int rows = PQntuples(result.get());
	for (int i = 0; i < rows; ++i) fn(Row(result.get(), i));
}

std::unique_ptr<Connection> Connection::open(const std::string& url) { return adopt(PQconnectdb(url.c_str())); }

std::unique_ptr<Connection> Connection::open(const std::string& url, const std::string& database) {
	//先の dbname に URL を書くと展開され、後ろに書いた dbname が勝つ
	const char* const keys[] = { "dbname", "dbname", nullptr };
	const char* const values[] = { url.c_str(), database.c_str(), nullptr };
	return adopt(PQconnectdbParams(keys, values, 1));
}

std::unique_ptr<Connection> Connection::adopt(pg_conn* conn) {
	if (!conn) throw std::runtime_error("postgres: out of memory");
	if (PQstatus(conn) != CONNECTION_OK) {
		const std::string message = trimmed_error(PQerrorMessage(conn));
		PQfinish(conn);
		throw std::runtime_error(message);
	}
	//"already exists, skipping" などの NOTICE は、node-postgres と同じく出さない (libpq の既定は標準エラー)
	PQsetNoticeProcessor(conn, [](void*, const char*) {}, nullptr);
	return std::unique_ptr<Connection>(new Connection(conn));
}

Connection::~Connection() { PQfinish(conn_); }

void Connection::exec(const std::string& sql) {
	std::unique_ptr<PGresult, ResultDeleter> result(PQexec(conn_, sql.c_str()));
	const auto status = PQresultStatus(result.get());
	if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK) {
		throw_result(result.get());
	}
}

bool Connection::healthy() const {
	return PQstatus(conn_) == CONNECTION_OK && PQtransactionStatus(conn_) == PQTRANS_IDLE;
}

bool Connection::still_open() {
	return PQconsumeInput(conn_) == 1 && healthy();
}

Pool::~Pool() = default;

Pool::Lease::~Lease() { give_back(); }

void Pool::Lease::give_back() {
	if (pool_ && conn_) pool_->release(std::move(conn_));
}

Pool::Lease Pool::acquire() {
	{
		std::lock_guard lock(mutex_);
		while (!idle_.empty()) {
			auto conn = std::move(idle_.back());
			idle_.pop_back();
			if (conn->still_open()) return Lease(this, std::move(conn));
		}
	}
	return Lease(this, Connection::open(url_));
}

void Pool::release(std::unique_ptr<Connection> conn) {
	if (!conn->healthy()) return;
	std::lock_guard lock(mutex_);
	if (idle_.size() < max_idle_) idle_.push_back(std::move(conn));
}

}
