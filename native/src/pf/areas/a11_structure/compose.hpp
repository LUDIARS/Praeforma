// Domain: spec-authoring
#pragma once
//spec.structure.compose: 体系の組み立ての段 (stages.hpp) を、一つのチェーンとして動かす
//  定義は spec/interface/spec-structure.md。受付、規定時間、push、期限は持たず、木を進めるだけ。木への道は advance で受ける
//  LLM を待つ間は DB の接続を持たない。案は保存するだけで、確定しない
//  Thread-safety: thread-safe。作業はチェーンごとに 1 本のスレッドで順に進める
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"
#include "pf/routes/generation.hpp"
#include "portus/chain_host.hpp"
#include "portus/log.hpp"

namespace pf::structure {

inline constexpr std::size_t kSceneDetails = 32;

struct ComposeRequest {
	std::string project;
	std::string sprint;	//空なら、未処理の断片のすべて
	std::optional<std::vector<std::string>> scenes;	//詳細を返すシーン。無ければこちらで選ぶ
};

//params (ctx を除く項目) が定義に合わなければ空
std::optional<ComposeRequest> parse_compose_request(const portus::Json& params);
//受け付ける前に確かめる。project かスプリントが無ければ false (PF_NOT_FOUND)。権限は呼ぶ側が見る
bool compose_target_exists(db::Connection& db, const ComposeRequest& request);
//宣言。番号は spec/interface/service-link.md
portus::ChainOperation compose_operation(std::uint16_t number);

//同じ project の組み立てを一つに限る印。今の口 (POST …/spec-versions/reconstructions) と分け合う
routes::generation::Active& composing();
//同じ project の組み立てが動いているか、全体で LLM を使える数だけ動いている
bool compose_busy(const std::string& project);

class Composer {
public:
	//木を進める。もう無いチェーンなら false で、act を呼ばない
	using Advance = std::function<bool(const portus::ChainKey& key, const std::function<void(portus::ChainTree& tree, std::int64_t now_ms)>& act)>;

	Composer(const http::AppContext& app, Advance advance, portus::Logger log = portus::Logger());
	//動いている物をすべて取り消し、終わるのを待つ
	~Composer();
	Composer(const Composer&) = delete;
	Composer& operator=(const Composer&) = delete;

	//受け付けた後に一度だけ呼ぶ。すぐ返る。同じ project が動いていれば AppError 429 (受け付ける前に断る所で使う)
	void begin(const portus::ChainKey& key, ComposeRequest request);
	//取消か期限。LLM の子プロセスを止め、止まった単位を confirm_cancelled で知らせる
	void stop(const portus::ChainKey& key);

private:
	struct Job {
		Job(portus::ChainKey key, ComposeRequest request) : key(std::move(key)), request(std::move(request)) { guard.emplace(composing(), this->request.project, "reconstruction_busy"); }
		portus::ChainKey key;
		ComposeRequest request;
		std::optional<routes::generation::Guard> guard;	//作業が終わったら放す。片付け (reap) は次の begin まで来ない
		std::atomic<bool> cancel{ false };
		std::atomic<bool> done{ false };
		std::thread worker;
	};

	void run(Job& job);
	void compose(Job& job);
	//単位を始め、work の結果を入れて終える。始められなかったか、失敗したら false
	bool step(Job& job, const std::string& unit, portus::UnitEffect effect, const std::function<portus::Json()>& work);
	void reap();

	const http::AppContext& app_;
	Advance advance_;
	portus::Logger log_;
	std::mutex mutex_;
	std::map<portus::ChainKey, std::unique_ptr<Job>> jobs_;
};

}
