// Domain: native-server
#pragma once
//Node 版の fetch に当たる外向きの HTTP。失敗したときの what() を Node の String(error) と同じ文言にする
//  (AppError の detail.reason に入れて応答に出る値なので、ここで 1 回だけ対応を書く)
//ワーカーか背景用のスレッドから呼ぶ (イベントループからは呼ばない)
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

#include "portus/net.hpp"

namespace pf::net {

//fetch の redirect。Node の既定は follow
enum class Redirect { follow, manual, error };
//時間切れの作り方で Node の文言が変わる: AbortController + setTimeout は AbortError、AbortSignal.timeout は TimeoutError
enum class Deadline { abort_controller, abort_signal };

struct Request {
	std::string method = "GET";
	portus::HeaderList headers;
	std::string body;
	int timeout_ms = 15000;
	Redirect redirect = Redirect::follow;
	Deadline deadline = Deadline::abort_controller;
	std::size_t max_response_bytes = 16 * 1024 * 1024;
	bool ignore_body = false;	//応答の頭だけで戻る (本文は読まない)
	portus::FetchCancelFlag cancel;	//無ければプロセスの停止の印 (runtime.hpp の stop_flag) で打ち切る
};

//what(): "TypeError: fetch failed" / "AbortError: This operation was aborted" / "TimeoutError: The operation was aborted due to timeout"
class OutboundError : public std::runtime_error {
public:
	enum class Kind { failed, timed_out, cancelled };
	OutboundError(Kind kind, const std::string& what) : std::runtime_error(what), kind_(kind) {}
	Kind kind() const noexcept { return kind_; }

private:
	Kind kind_;
};

//突き合わせ用の差し替え: PRAEFORMA_TEST_ORIGIN_MAP="https://api.example=http://127.0.0.1:1234,…" なら、その origin への要求を代役へ送る。
//  行き先は 127.0.0.1 の http だけ。形が違えば std::invalid_argument (起動時に validate_test_origin_map で止める)
void validate_test_origin_map();

//応答の status は見ない (呼び出し側が ok() を見る)。通信の失敗・時間切れ・転送の失敗は OutboundError
portus::FetchResponse request(const std::string& url, const Request& request = {});

//encodeURIComponent
std::string encode_uri_component(std::string_view text);
//url.replace(/\/+$/, '')
std::string trim_trailing_slashes(std::string url);

}
