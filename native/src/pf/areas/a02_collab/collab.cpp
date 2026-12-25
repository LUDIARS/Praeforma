// Domain: collaborative-editing
#include "pf/areas/a02_collab/collab.hpp"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a02_collab/message.hpp"
#include "pf/db/rows.hpp"
#include "pf/http/api.hpp"

namespace pf::collab {

namespace {

//npm ws の maxPayload の既定。超えたら 1009 で閉じる
constexpr std::size_t max_payload = 100u * 1024 * 1024;
//読まない相手への送信待ちの上限。1 通の上限より大きくする (Node 版には上限が無い)
constexpr std::size_t max_buffered = 256u * 1024 * 1024;
//これより大きいメッセージは、イベントループを塞がないように背景のスレッドで読む
constexpr std::size_t inline_parse_bytes = 64 * 1024;
//背景の待ち行列が満杯のときに、入れ直すまでの時間
constexpr int submit_retry_ms = 50;

std::string quote(std::string_view text) { return portus::json_quote(text); }

std::string error_text(const char* code, const char* message) {
	return "{\"type\":\"error\",\"code\":" + quote(code) + ",\"message\":" + quote(message) + "}";
}

//DB の失敗は動作を変えない。2 行目からは値を含みうるので出さない
void warn(const char* what, const std::exception& e) {
	const std::string message = e.what();
	std::fprintf(stderr, "[collab] %s failed: %s\n", what, message.substr(0, message.find('\n')).c_str());
}

//project での役割。メンバーでなければ空 (HTTP の requireRole と同じ表を引く)
std::optional<std::string> member_role(const http::AppContext& app, const std::string& project_id, const std::string& user_id) {
	auto lease = http::open_db(app);
	auto stmt = lease->prepare("SELECT \"role\" FROM \"project_members\" WHERE \"project_id\" = ? AND \"user_id\" = ? LIMIT ?");
	stmt.bind_all(db_text(project_id), db_text(user_id), 1);
	return stmt.first([](const db::Row& row) { return std::string(row.text(0)); });
}

//op を送れる役割
bool can_edit(const std::string& role) { return role == "owner" || role == "planner" || role == "designer"; }

class Connection;

//project ごとの参加者。イベントループのスレッドだけが触る
struct Hub {
	const http::AppContext& app;
	Runtime& runtime;
	portus::EventLoop& loop;
	Options options;
	bool stopped = false;	//Runtime が止まった。この後は runtime と app に触らない
	std::map<std::string, std::vector<std::shared_ptr<Connection>>> projects;	//参加した順

	void broadcast_presence(const std::string& project_id);
	void broadcast_op(const std::string& project_id, const Connection* except, const std::string& text);
};

//1 接続。メンバーはイベントループのスレッドだけが触り、背景のスレッドへは値を渡す
//  届いた順に 1 通ずつ処理する (前の 1 通の DB が終わるまで次を始めない)。pong だけは届いた時に見る
class Connection : public std::enable_shared_from_this<Connection> {
public:
	Connection(std::shared_ptr<Hub> hub, std::shared_ptr<portus::WebSocket> ws, std::string project_id)
		: hub_(std::move(hub)), ws_(std::move(ws)), project_id_(std::move(project_id)) {}

	void attach() {
		//ws は閉じ切るとコールバックを手放すので、循環はそこで切れる
		ws_->on_message = [self = shared_from_this()](std::string_view data, bool) { self->receive(data); };
		ws_->on_close = [self = shared_from_this()](int, std::string_view) {
			//プロセスの停止 (ループが止まった後) では何もしない。Node 版も切断の時刻を書かずに終わる
			if (!self->hub_->loop.in_loop_thread()) return;
			self->queue_.emplace_back().closed = true;
			self->pump();
		};
	}

	void send(const std::string& text) {
		if (ws_->ready_state() == portus::WebSocket::OPEN) ws_->send(text);
	}
	//presence の users の 1 件
	std::string user_text() const {
		return "{\"user_id\":" + quote(identity_.user_id) + ",\"display_name\":"
			+ (identity_.display_name ? quote(*identity_.display_name) : "null") + ",\"session_id\":" + quote(session_id_) + ",\"cursor\":" + cursor_ + "}";
	}

private:
	struct Item {
		bool closed = false;	//切断
		std::string raw;		//まだ読んでいない大きなメッセージ
		std::optional<Message> message;
		std::size_t bytes = 0;
	};
	//背景の仕事が終わった後に、イベントループで続ける処理
	using Then = std::function<void()>;

	void receive(std::string_view data) {
		Item item;
		item.bytes = data.size();
		if (data.size() <= inline_parse_bytes) {
			item.message = parse_message(data);
			if (joined_ && item.message->type == "pong") {
				alive_ = true;
				return;
			}
		} else {
			item.raw = data;
		}
		queued_bytes_ += item.bytes;
		if (queued_bytes_ > hub_->options.max_queued) {
			std::fprintf(stderr, "[collab] too many pending messages, disconnecting\n");
			ws_->terminate();
			return;
		}
		queue_.push_back(std::move(item));
		pump();
	}

	//送信の失敗で on_close が同じスタックから呼ばれうるので、入れ子では何もしない (外側の回が続きを拾う)
	void pump() {
		if (pumping_ || hub_->stopped) return;
		pumping_ = true;
		while (!busy_ && !queue_.empty()) {
			Item item = std::move(queue_.front());
			queue_.pop_front();
			queued_bytes_ -= item.bytes;
			if (item.closed) leave();
			else if (!item.message) read_large(std::move(item));
			else handle(std::move(*item.message));
		}
		pumping_ = false;
	}

	//work を背景のスレッドで動かし、戻り値をイベントループで呼んでから、次の 1 通へ進む
	void run_background(std::function<Then()> work) {
		busy_ = true;
		submit([self = shared_from_this(), work = std::move(work)] {
			Then then;
			try {
				then = work();
			} catch (const std::exception& e) {
				warn("message handling", e);
			}
			self->hub_->loop.post([self, then = std::move(then)] {
				if (self->hub_->stopped) return;
				self->busy_ = false;
				if (then) then();
				self->pump();
			});
		});
	}

	void submit(std::function<void()> task) {
		if (hub_->stopped || hub_->runtime.submit("collab", task)) return;
		hub_->loop.set_timer(submit_retry_ms, [self = shared_from_this(), task = std::move(task)] { self->submit(task); });
	}

	void read_large(Item item) {
		run_background([self = shared_from_this(), item = std::make_shared<Item>(std::move(item))]() -> Then {
			item->message = parse_message(item->raw);
			item->raw.clear();
			return [self, item] {
				if (self->joined_ && item->message->type == "pong") {
					self->alive_ = true;
					return;
				}
				self->queued_bytes_ += item->bytes;
				self->queue_.push_front(std::move(*item));
			};
		});
	}

	void handle(Message message) {
		if (!message.is_json) return send(error_text("bad_json", "invalid json"));
		if (message.is_null) return;
		if (!joined_) return authenticate(message);
		if (message.type == "cursor") {
			cursor_ = message.payload.value_or("null");
			hub_->broadcast_presence(project_id_);
		} else if (message.type == "op") {
			record_op(std::move(message));
		}
	}

	//接続後の最初の auth で利用者を決める
	void authenticate(const Message& message) {
		if (ws_->ready_state() != portus::WebSocket::OPEN) return;	//断った後に残っていたメッセージ
		if (message.type != "auth" || !message.token) {
			return refuse("auth_required", "send auth first", 4001);
		}
		run_background([self = shared_from_this(), token = *message.token, project_id = project_id_]() -> Then {
			const http::AppContext& app = self->hub_->app;
			auto identity = app.token_verifier ? app.token_verifier->verify(token) : std::nullopt;
			if (!identity) {
				return [self] { self->refuse("invalid_token", "PASETO invalid", 4002); };
			}
			//役割を引けないときは受けない
			std::optional<std::string> role;
			try {
				role = self->hub_->options.role_of(project_id, identity->user_id);
			} catch (const std::exception& e) {
				warn("membership lookup", e);
				return [self] { self->refuse("db_unavailable", "membership check unavailable", 4013); };
			}
			if (!role) return [self] { self->refuse("forbidden", "not a member of this project", 4003); };
			const std::string session_id = http::new_ulid();
			if (app.db.ok) {
				try {
					auto lease = http::open_db(app);
					auto stmt = lease->prepare("INSERT INTO \"edit_sessions\" (\"id\", \"project_id\", \"user_id\", \"client_kind\") VALUES (?, ?, ?, ?)");
					stmt.bind_all(session_id, db_text(project_id), db_text(identity->user_id), "web");
					stmt.run();
				} catch (const std::exception& e) {
					warn("edit_session insert", e);
				}
			}
			return [self, session_id, role = *role, identity = std::move(*identity)] { self->join(session_id, identity, role); };
		});
	}

	void refuse(const char* code, const char* message, int close_code) {
		send(error_text(code, message));
		ws_->close(close_code, code);
	}

	void join(const std::string& session_id, const auth::Identity& identity, const std::string& role) {
		session_id_ = session_id;
		identity_ = identity;
		can_edit_ = can_edit(role);
		joined_ = true;
		hub_->projects[project_id_].push_back(shared_from_this());
		send("{\"type\":\"hello\",\"session_id\":" + quote(session_id_) + "}");
		hub_->broadcast_presence(project_id_);
		ping_timer_ = hub_->loop.set_timer(static_cast<int>(hub_->options.ping_interval.count()), [weak = weak_from_this()] {
			if (const auto self = weak.lock()) self->ping();
		}, true);
	}

	//前の ping から pong が無ければ切る
	void ping() {
		if (!alive_) return ws_->terminate();
		alive_ = false;
		const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		send("{\"type\":\"ping\",\"ts\":" + std::to_string(now) + "}");
	}

	//edit_ops へ足して (失敗しても) 同じ project のほかの参加者へ配る
	void record_op(Message message) {
		if (!can_edit_) return send(error_text("forbidden", "role not allowed to send ops"));
		const auto missing = [](const std::optional<std::string>& value) { return !value || value->empty(); };
		if (missing(message.op) || missing(message.target_kind) || missing(message.target_id)) {
			return send(error_text("bad_op", "op/target_kind/target_id required"));
		}
		run_background([self = shared_from_this(), message = std::move(message), project_id = project_id_, session_id = session_id_, user_id = identity_.user_id]() -> Then {
			const std::string payload = message.payload.value_or("{}");
			std::string id = "null", created_at = "null";
			if (self->hub_->app.db.ok) {
				try {
					auto lease = http::open_db(self->hub_->app);
					auto stmt = lease->prepare("INSERT INTO \"edit_ops\" (\"project_id\", \"session_id\", \"user_id\", \"op\", \"target_kind\", "
						"\"target_id\", \"payload\", \"prev_version\") VALUES (?, ?, ?, ?, ?, ?, ?, ?) RETURNING \"id\", \"created_at\"");
					stmt.bind_text(1, db_text(project_id));
					stmt.bind_text(2, session_id);
					stmt.bind_text(3, db_text(user_id));
					stmt.bind_text(4, db_text(*message.op));
					stmt.bind_text(5, db_text(*message.target_kind));
					stmt.bind_text(6, db_text(*message.target_id));
					stmt.bind_text(7, payload);
					if (message.prev_version) stmt.bind_number(8, *message.prev_version); else stmt.bind_null(8);
					stmt.for_each([&](const db::Row& row) {
						id = std::string(row.text(0));
						const auto at = db::v8_date_from_pg_timestamptz(row.text(1));
						if (at) created_at = quote(db::iso_from_ms(static_cast<std::int64_t>(*at)));
					});
				} catch (const std::exception& e) {
					warn("edit_op insert", e);
				}
			}
			std::string text = "{\"type\":\"op\",\"id\":" + id + ",\"op\":" + quote(*message.op) + ",\"target_kind\":" + quote(*message.target_kind)
				+ ",\"target_id\":" + quote(*message.target_id) + ",\"payload\":" + payload + ",\"prev_version\":"
				+ (message.prev_version ? lapilli::json::number_to_json(*message.prev_version) : "null") + ",\"user_id\":" + quote(user_id)
				+ ",\"session_id\":" + quote(session_id) + ",\"created_at\":" + created_at + "}";
			return [self, text = std::move(text)] { self->hub_->broadcast_op(self->project_id_, self.get(), text); };
		});
	}

	//切断。参加者から外し、時刻を書いてから残りの人へ知らせる
	void leave() {
		if (!joined_) return;
		joined_ = false;
		hub_->loop.cancel_timer(ping_timer_);
		if (const auto it = hub_->projects.find(project_id_); it != hub_->projects.end()) {
			std::erase(it->second, shared_from_this());
			if (it->second.empty()) hub_->projects.erase(it);
		}
		run_background([self = shared_from_this(), session_id = session_id_]() -> Then {
			if (self->hub_->app.db.ok) {
				try {
					auto lease = http::open_db(self->hub_->app);
					auto stmt = lease->prepare("UPDATE \"edit_sessions\" SET \"disconnected_at\" = ? WHERE \"id\" = ?");
					stmt.bind_all(http::now_timestamp(), session_id);
					stmt.run();
				} catch (const std::exception& e) {
					warn("edit_session close update", e);
				}
			}
			return [self] { self->hub_->broadcast_presence(self->project_id_); };
		});
	}

	std::shared_ptr<Hub> hub_;
	std::shared_ptr<portus::WebSocket> ws_;
	std::string project_id_;

	bool joined_ = false;	//auth が通り、参加者に入っている
	std::string session_id_;
	auth::Identity identity_;
	bool can_edit_ = false;
	std::string cursor_ = "null";	//JSON.stringify(cursor)
	bool alive_ = true;
	std::uint64_t ping_timer_ = 0;

	std::deque<Item> queue_;
	std::size_t queued_bytes_ = 0;
	bool busy_ = false;		//背景の仕事を待っている
	bool pumping_ = false;
};

//送信の失敗でその場で参加者が減りうるので、写しを回す
void Hub::broadcast_presence(const std::string& project_id) {
	const auto it = projects.find(project_id);
	if (it == projects.end()) return;
	const auto peers = it->second;
	std::string text = "{\"type\":\"presence\",\"users\":[";
	for (const auto& peer : peers) {
		if (peer != peers.front()) text += ',';
		text += peer->user_text();
	}
	text += "]}";
	for (const auto& peer : peers) peer->send(text);
}

void Hub::broadcast_op(const std::string& project_id, const Connection* except, const std::string& text) {
	const auto it = projects.find(project_id);
	if (it == projects.end()) return;
	const auto peers = it->second;
	for (const auto& peer : peers) {
		if (peer.get() != except) peer->send(text);
	}
}

//new URL(req.url).searchParams.get('project')。無い・空なら受けない
std::optional<std::string> project_of(std::string_view target) {
	auto project = portus::first_query_value(target.substr(0, target.find('#')), "project");
	if (!project || project->empty()) return std::nullopt;
	return lapilli::text::sanitize_utf8(*project);
}

}

portus::WebSocketUpgradeOptions make_upgrade(const http::AppContext& app, Runtime& runtime, Options options) {
	if (!options.role_of)
		options.role_of = [&app](const std::string& project_id, const std::string& user_id) { return member_role(app, project_id, user_id); };
	auto hub = std::make_shared<Hub>(app, runtime, runtime.loop(), std::move(options));
	runtime.on_stop([hub] { hub->loop.dispatch_sync([&] { hub->stopped = true; }); });
	portus::WebSocketUpgradeOptions upgrade;
	upgrade.path = "/ws/edit";
	upgrade.max_payload = max_payload;
	upgrade.max_buffered = max_buffered;
	upgrade.authorize = [](const portus::RequestHead& request, std::string_view) -> std::optional<portus::Json> {
		const auto project = project_of(request.target);
		return project ? std::optional(portus::Json(*project)) : std::nullopt;
	};
	upgrade.on_connection = [hub](const std::shared_ptr<portus::WebSocket>& ws, const portus::RequestHead&, const portus::Json& project) {
		std::make_shared<Connection>(hub, ws, project.as_string())->attach();
	};
	return upgrade;
}

}
