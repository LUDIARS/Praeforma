// Domain: service-link
#pragma once
//ほかのサービスに開く読み取り。操作ごとに、要求の項目を確かめ、同じ名前の HTTP の口と同じ関数を呼ぶ
//  定義は spec/interface/service-link.md。権限は呼ぶ側 (link.cpp) が先に見る
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "pf/http/app.hpp"
#include "portus/http.hpp"
#include "portus/json.hpp"

namespace pf::service_link {

inline constexpr std::uint16_t kContractVersion = 1;

//契約の error。番号は spec/interface/service-link.md
enum class Code : std::uint16_t {
	version_unsupported = 0x0601,
	unauthenticated = 0x0602,
	invalid_argument = 0x0603,
	forbidden = 0x0604,
	not_found = 0x0605,
	conflict = 0x0606,
	busy = 0x0607,
	unavailable = 0x0608,
	result_too_large = 0x0609,
};

//要求を断る。message は相手に見せる文で、値や SQL を入れない
class Refused : public std::runtime_error {
public:
	Refused(Code code, const std::string& message, bool retryable = false) : std::runtime_error(message), code(code), retryable(retryable) {}
	Code code;
	bool retryable;
};

struct Param {
	enum class Kind : std::uint8_t { text, integer };
	std::string_view name;	//params の key
	std::string_view http;	//HTTP の口での名前
	Kind kind = Kind::text;
	bool in_path = false;	//path の変数。必須
};

struct ReadOperation {
	std::uint16_t number;
	std::string_view name;	//API の名前
	std::string_view path;	//HTTP の口
	std::vector<Param> params;
	bool has_specs = false;	//応答に仕様の行が入る。小数になり得る値を文字列にする
};

std::span<const ReadOperation> read_operations();

//params が操作の定義に合わなければ Refused
void check_params(const ReadOperation& operation, const portus::Json& params);

//Thread-safety: thread-safe。DB の接続は呼ばれるたびに借りる
class Reader {
public:
	//app は Reader より長く生かす
	explicit Reader(const http::AppContext& app);
	//caller が読んだ結果 (CBOR の map)。params は check_params を通した物。断るときは Refused
	std::string read(const ReadOperation& operation, const std::string& caller, const portus::Json& params) const;

private:
	std::vector<portus::Handler> handlers_;	//read_operations() と同じ並び
};

}
