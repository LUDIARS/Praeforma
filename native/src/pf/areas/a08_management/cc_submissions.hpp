// Domain: management-events
#pragma once
//委託の番号を受け取るまでの記録 (表は spec/schema/cc-submissions.md)。送る前に書き、途中で落ちたら同じ要求を送り直す
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pf/areas/a08_management/cc_delegation.hpp"
#include "pf/db/pg.hpp"

namespace pf::management {

struct Submission {
	std::string link;	//cc_links.id
	std::string project, target_kind, target_id;
	std::string requested_by;
	DelegationRequest request;	//request_key は submission_key(link)
};

//番号が分かるまで cc_links.cc_id に入れておく値で、Concordia に送る requestKey
std::string submission_key(const std::string& link);
bool is_submission_key(const std::string& cc_id);

struct RecordedSubmission {
	Submission submission;	//link と request_key を埋めた物
	bool fresh = true;	//偽なら、前に送った依頼
};
//送る前に記録する。同じ対象に同じ中身の、まだ番号の分からない依頼があれば、新しく作らずにそれを使う
RecordedSubmission record_submission(db::Connection& db, Submission submission);
//番号が分かった。ほかが先に書いていれば false
bool settle_submission(db::Connection& db, const std::string& link, const Delegation& delegation);
//作られなかったと分かった依頼を、記録ごと消す
void drop_submission(db::Connection& db, const std::string& link);

//頼んでから min_age 秒たっても番号の分からない依頼。古い順
std::vector<Submission> open_submissions(db::Connection& db, const std::optional<std::string>& project, std::int64_t min_age);
//max_age 秒たっても番号の分からない依頼をあきらめ、記録を failed にする。数を返す
int give_up_submissions(db::Connection& db, std::int64_t max_age);

}
