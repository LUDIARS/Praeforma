// Domain: native-server
#pragma once
//libpq の薄い包み。Node 版 (node-postgres + Drizzle) と同じく、値は文字列で渡し文字列で受ける
//  SQL の "?" は順に $1, $2, ... に置き換える (文字列・識別子の引用の中は除く)
#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "pf/numeric.hpp"

struct pg_conn;
struct pg_result;

namespace pf::db {

//SQL の失敗。what() は "postgres: …"、sqlstate() は 5 文字の番号 (サーバまで届かなければ空)
class PgError : public std::runtime_error {
public:
	PgError(const std::string& what, std::string sqlstate) : std::runtime_error(what), sqlstate_(std::move(sqlstate)) {}
	const std::string& sqlstate() const noexcept { return sqlstate_; }

private:
	std::string sqlstate_;
};

//一意の索引に当たった失敗か。文は DB の言語で変わるので、番号で見分ける
bool is_unique_violation(const std::exception& e);

//サーバが接続を受けているか (PQping。2 秒で諦める)
bool ping(const std::string& url);

//"?" を "$n" にした SQL
std::string number_placeholders(std::string_view sql);

//結果の 1 行。列は select の並び
class Row {
public:
	Row(const pg_result* result, int row) : result_(result), row_(row) {}
	int columns() const;
	bool is_null(int column) const;
	std::string_view text(int column) const;
	std::optional<std::string> optional_text(int column) const;
	//数の列。NULL か、数として読めなければ std::invalid_argument
	double number(int column) const { return to_number(text(column)); }
	std::int64_t int64(int column) const { return to_int64(text(column)); }

private:
	const pg_result* result_;
	int row_;
};

class Connection;

//1 回の問い合わせ。bind で値を足し、for_each / first で実行する (実行ごとに値は残る。reset で捨てる)
class Statement {
public:
	Statement(Connection& conn, std::string sql) : conn_(&conn), sql_(number_placeholders(sql)) {}

	void reset() { params_.clear(); }
	void bind_text(int index, std::string value) { set(index, std::move(value)); }
	void bind_null(int index) { set(index, std::nullopt); }
	//JS の数値を node-postgres と同じく String(n) で渡す
	void bind_number(int index, double value);
	void bind_int64(int index, std::int64_t value) { set(index, std::to_string(value)); }

	//文字列にできる値か、数・真偽値だけを受ける (bind_one の分け方と同じ)
	template <class... Args>
		requires((std::constructible_from<std::string, Args> || std::convertible_to<Args, double>) && ...)
	void bind_all(Args&&... args) {
		reset();
		int i = 1;
		(bind_one(i++, std::forward<Args>(args)), ...);
	}

	void for_each(const std::function<void(const Row&)>& fn);
	//結果の行を使わない実行 (INSERT / UPDATE / DELETE)
	void run() {
		for_each([](const Row&) {});
	}
	template <class F>
		requires std::invocable<F&, const Row&>
	auto first(F&& fn) -> std::optional<std::invoke_result_t<F, const Row&>> {
		std::optional<std::invoke_result_t<F, const Row&>> out;
		for_each([&](const Row& row) {
			if (!out) out = fn(row);
		});
		return out;
	}

private:
	void set(int index, std::optional<std::string> value);
	template <class T>
	void bind_one(int index, T&& value) {
		using V = std::decay_t<T>;
		if constexpr (std::is_same_v<V, std::string> || std::is_same_v<V, std::string_view> || std::is_same_v<V, const char*> || std::is_array_v<std::remove_reference_t<T>>) {
			bind_text(index, std::string(value));
		} else if constexpr (std::is_same_v<V, bool>) {
			bind_text(index, value ? "true" : "false");
		} else if constexpr (std::is_integral_v<V>) {
			bind_int64(index, static_cast<std::int64_t>(value));
		} else {
			bind_number(index, static_cast<double>(value));
		}
	}

	Connection* conn_;
	std::string sql_;
	std::vector<std::optional<std::string>> params_;
};

//接続 1 本。スレッドをまたいで同時には使わない
class Connection {
public:
	//失敗は std::runtime_error (文言は libpq のもの。接続文字列は入れない)
	static std::unique_ptr<Connection> open(const std::string& url);
	//同じ接続先で、データベースだけを替える
	static std::unique_ptr<Connection> open(const std::string& url, const std::string& database);
	~Connection();
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;

	Statement prepare(std::string sql) { return Statement(*this, std::move(sql)); }
	//結果を捨てる実行 (SELECT 1 など)
	void exec(const std::string& sql);
	bool healthy() const;
	//使っていない間に相手が閉じていないかも見る (届いている分を読むだけで、待たない)
	bool still_open();

private:
	friend class Statement;
	explicit Connection(pg_conn* conn) : conn_(conn) {}
	static std::unique_ptr<Connection> adopt(pg_conn* conn);
	pg_conn* conn_;
};

//接続の使い回し。借りた接続は Lease が消えるときに返す (壊れていれば捨てる)
//Thread-safety: thread-safe (借りた Connection は 1 つのスレッドだけで使う)
class Pool {
public:
	explicit Pool(std::string url, std::size_t max_idle = 8) : url_(std::move(url)), max_idle_(max_idle) {}
	~Pool();

	class Lease {
	public:
		Lease(Pool* pool, std::unique_ptr<Connection> conn) : pool_(pool), conn_(std::move(conn)) {}
		Lease(Lease&&) noexcept = default;
		Lease& operator=(Lease&&) noexcept = default;
		~Lease();
		//先に返す (外を待つ前に使う)。返した後は、借り直した Lease を代入するまで使わない
		void give_back();
		Connection& operator*() { return *conn_; }
		Connection* operator->() { return conn_.get(); }

	private:
		Pool* pool_;
		std::unique_ptr<Connection> conn_;
	};

	Lease acquire();

private:
	void release(std::unique_ptr<Connection> conn);
	std::string url_;
	std::size_t max_idle_;
	std::mutex mutex_;
	std::vector<std::unique_ptr<Connection>> idle_;
};

}
