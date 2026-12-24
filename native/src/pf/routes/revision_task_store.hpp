// Domain: live-review
#pragma once
//仕様修正タスクの読み書き (lib/revision-task-reads.ts と lib/revision-task-store.ts の写し)。
//  どれも URL の project で絞る (PF-LR-4)。時刻は ISO 文字列、JSON は文字列の列 (migration 031・032)
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/live_review/images.hpp"
#include "pf/live_review/layout.hpp"

namespace pf::routes::revision_tasks {

struct ListQuery {
	std::optional<std::string> status;
	std::optional<std::string> layout_id;
	double limit = 50;
	double offset = 0;
};
struct ListResult {
	lapilli::Json items;
	bool has_more = false;
};
//listRevisionTasks: 新しい順 (created_at DESC, id DESC)。payload と画像は含めない
ListResult list_tasks(db::Connection& db, const std::string& pid, const ListQuery& query);
//countRevisionTasks: { open, in_progress, resolved, rejected }
lapilli::Json count_tasks(db::Connection& db, const std::string& pid);
//readRevisionTask (RevisionTask の形)
std::optional<lapilli::Json> read_task(db::Connection& db, const std::string& pid, const std::string& tid);
//readRevisionTaskPayload
std::optional<lapilli::Json> read_payload(db::Connection& db, const std::string& pid, const std::string& tid);
//listRevisionTaskImages: 消した画像は url が null
lapilli::Json list_images(db::Connection& db, const std::string& pid, const std::string& tid);

struct StoredImage {
	std::string content_type;
	std::string bytes;
};
//readRevisionTaskImage: 無い・消した・別 project なら空
std::optional<StoredImage> read_image(db::Connection& db, const std::string& pid, const std::string& tid, const std::string& shot_id);

struct SubmissionRow {
	std::string id;
	std::string payload_sha256;
	std::string created_by;
};
//findRevisionTaskBySubmission
std::optional<SubmissionRow> find_by_submission(db::Connection& db, const std::string& pid, const std::string& source, const std::string& event_id);
//layoutBelongsToProject (削除済みは含めない)
bool layout_belongs_to_project(db::Connection& db, const std::string& pid, const std::string& layout_id);
//projectImageBytes (消した画像を除く)
double project_image_bytes(db::Connection& db, const std::string& pid);
//readStoredScene。lock なら FOR UPDATE OF d (呼び出し側のトランザクションの中で使う)
std::optional<live_review::StoredScene> read_stored_scene(db::Connection& db, const std::string& pid, const std::string& layout_id, bool lock = false);

//別の要求が同じ提出 (またはその断片) を先に登録した (トランザクションは取り消し済み)
struct SubmissionRace : std::runtime_error {
	SubmissionRace() : std::runtime_error("revision_task_event_race") {}
};
struct TaskInsert {
	std::string id;
	std::string fragment_id;
	std::string project_id;
	std::string source_event_id;
	std::string title;
	std::optional<std::string> layout_id;
	std::string app_json;
	std::string payload_json;
	std::string payload_sha256;
	double annotation_count = 0;
	std::string fragment_content;
	std::vector<live_review::DecodedImage> images;
	std::string actor;
	std::string now;
};
//insertRevisionTask (PF-LR-2): 断片・タスク・画像を 1 つのトランザクションで。競合は SubmissionRace
void insert_task(db::Connection& db, const TaskInsert& input);

struct TaskUpdate {
	std::string status;
	std::optional<std::string> resolved_at;
	std::optional<std::string> assignee;
	std::string resolution_note;
	std::optional<std::string> external_ref;
};
//updateRevisionTask: revision が合わなければ false
bool update_task(db::Connection& db, const std::string& pid, const std::string& tid, double expected_revision, const TaskUpdate& fields,
	const std::string& actor, const std::string& now);

enum class ImageDelete { deleted, already, missing };
//deleteRevisionTaskImage: 行は残し data_base64 を空に、deleted_at を入れる
ImageDelete delete_image(db::Connection& db, const std::string& pid, const std::string& tid, const std::string& shot_id, const std::string& now);

}
