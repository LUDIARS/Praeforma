// Domain: live-review
#pragma once
//PF-LR-1/2: pf-live-review/1 の提出を仕様修正タスクとして登録する (lib/revision-task-submit.ts と revision-task-record.ts)
#include <string>
#include <string_view>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"

namespace pf::routes::revision_tasks {

//rawBodySha256: 受け取った本文の生のバイト列の SHA-256 (16 進の小文字)。正規化しない
std::string raw_body_sha256(std::string_view raw);

//parseSubmission: UTF-8 として厳密に読み (壊れていれば 400 { code: invalid_json })、JSON.parse して zod で検査する
lapilli::Json parse_submission(std::string_view raw);

//decideReplay: 同じハッシュで同じ作成者なら再送 (true)、違えば競合
bool is_replay(const std::string& stored_sha256, const std::string& stored_by, const std::string& digest, const std::string& actor);

//buildRevisionTaskRecord の payload: 画像のバイト列を除いた shots と annotations
lapilli::Json stored_payload(const lapilli::Json& submission);

struct SubmitResult {
	int status = 201;
	lapilli::Json body;
};
//submitRevisionTask: 201 { task, replayed: false, warnings } / 200 { task, replayed: true } / 409 revision_task_event_conflict
SubmitResult submit(db::Connection& db, const std::string& pid, std::string_view raw, const std::string& actor, double image_storage_limit);

}
