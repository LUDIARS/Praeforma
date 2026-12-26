// Domain: service-link
#pragma once
//ほかのサービスに開く単発の操作。操作ごとに、要求の項目を確かめ、同じ名前の HTTP の口と同じ関数を呼ぶ
//  定義は spec/interface/service-link.md。資格、権限、だれの操作かは、呼ぶ側 (link.cpp) が先に決める
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "pf/auth/identity.hpp"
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

//口の関数が投げた例外を、契約の error にする。中の失敗は operation の名前を付けて記録し、中身を相手に見せない
Refused refused_by(const std::exception& e, std::string_view operation);

struct Param {
	enum class Kind : std::uint8_t {
		path,	//path の変数。文字列で、必須
		text,	//query の文字列
		integer,	//query の整数
		body,	//本文の項目。値は HTTP の口が確かめる
	};
	std::string_view name;	//params の key
	std::string_view http;	//HTTP の口での名前
	Kind kind = Kind::path;
};

struct ServiceOperation {
	std::uint16_t number;
	std::string_view name;	//API の名前。利用者の証明の actions と同じ
	std::string_view method;	//GET なら読み取り。ほかは書き込みで、利用者の証明が要る
	std::string_view path;	//HTTP の口
	std::vector<Param> params;
	bool has_specs = false;	//応答に仕様の行が入る。小数になり得る値を文字列にする

	bool writes() const { return method != "GET"; }
};

std::span<const ServiceOperation> service_operations();

//params が操作の定義に合わなければ Refused
void check_params(const ServiceOperation& operation, const portus::Json& params);

//Thread-safety: thread-safe。DB の接続は呼ばれるたびに借りる
class Runner {
public:
	//app は Runner より長く生かす
	explicit Runner(const http::AppContext& app);
	//caller として動かした結果 (CBOR の map)。params は check_params を通した物。断るときは Refused
	std::string run(const ServiceOperation& operation, const auth::Identity& caller, const portus::Json& params) const;

private:
	std::vector<portus::Handler> handlers_;	//service_operations() と同じ並び
};

}
