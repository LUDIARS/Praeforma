// Domain: management-events
#include "pf/areas/a08_management/cc_submissions.hpp"

#include <utility>

#include "lapilli/json.hpp"
#include "pf/http/api.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::management {

using lapilli::Json;

namespace {

constexpr const char* kKeyPrefix = "cc-link:";

}

std::string submission_key(const std::string& link) { return kKeyPrefix + link; }
bool is_submission_key(const std::string& cc_id) { return cc_id.starts_with(kKeyPrefix); }

RecordedSubmission record_submission(db::Connection& db, Submission submission) {
	bool fresh = true;
	const DelegationRequest& request = submission.request;
	const std::string projects = lapilli::json::stringify(Json(request.projects));
	routes::in_transaction(db, [&] {
		//同じ project の依頼を一つずつ通す。同時に二度押されても、記録は一つになる
		routes::lock_row(db, "projects", submission.project);
		auto same = db.prepare("SELECT l.id FROM cc_submissions s JOIN cc_links l ON l.id = s.link_id WHERE l.project_id = ? AND l.target_kind = ? AND l.target_id = ? "
			"AND s.projects = ? AND s.title = ? AND s.body = ? AND s.reference = ? ORDER BY s.created_at LIMIT 1");
		same.bind_all(submission.project, submission.target_kind, submission.target_id, projects, request.title, request.body, request.reference);
		if (auto link = same.first([](const db::Row& row) { return std::string(row.text(0)); })) {
			submission.link = *std::move(link);
			fresh = false;
			return;
		}
		submission.link = http::new_ulid();
		auto link = db.prepare("INSERT INTO cc_links (id, project_id, target_kind, target_id, cc_kind, cc_id, status) VALUES (?, ?, ?, ?, 'delegation_run', ?, 'queued')");
		link.bind_all(submission.link, submission.project, submission.target_kind, submission.target_id, submission_key(submission.link));
		link.run();
		auto insert = db.prepare("INSERT INTO cc_submissions (link_id, requested_by, projects, title, body, reference) VALUES (?, ?, ?, ?, ?, ?)");
		insert.bind_all(submission.link, submission.requested_by, projects, request.title, request.body, request.reference);
		insert.run();
	});
	submission.request.request_key = submission_key(submission.link);
	return { std::move(submission), fresh };
}

bool settle_submission(db::Connection& db, const std::string& link, const Delegation& delegation) {
	bool settled = false;
	routes::in_transaction(db, [&] {
		auto remove = db.prepare("DELETE FROM cc_submissions WHERE link_id = ? RETURNING link_id");
		remove.bind_all(link);
		settled = remove.first([](const db::Row&) { return true; }).has_value();
		if (!settled) return;
		auto update = db.prepare("UPDATE cc_links SET cc_id = ?, status = ?, updated_at = now() WHERE id = ?");
		update.bind_all(delegation.id, delegation.status, link);
		update.run();
	});
	return settled;
}

void drop_submission(db::Connection& db, const std::string& link) {
	auto remove = db.prepare("DELETE FROM cc_links WHERE id = ? AND EXISTS (SELECT 1 FROM cc_submissions WHERE link_id = cc_links.id)");
	remove.bind_all(link);
	remove.run();
}

std::vector<Submission> open_submissions(db::Connection& db, const std::optional<std::string>& project, std::int64_t min_age) {
	auto stmt = db.prepare(std::string("SELECT l.id, l.project_id, l.target_kind, l.target_id, s.requested_by, s.projects, s.title, s.body, s.reference "
		"FROM cc_submissions s JOIN cc_links l ON l.id = s.link_id WHERE s.created_at <= now() - make_interval(secs => ?)")
		+ (project ? " AND l.project_id = ?" : "") + " ORDER BY s.created_at");
	if (project) stmt.bind_all(min_age, *project);
	else stmt.bind_all(min_age);
	std::vector<Submission> out;
	stmt.for_each([&](const db::Row& row) {
		const auto text = [&](int column) { return std::string(row.text(column)); };
		out.push_back({ .link = text(0), .project = text(1), .target_kind = text(2), .target_id = text(3), .requested_by = text(4),
			.request = { .request_key = submission_key(text(0)), .projects = lapilli::json::parse(text(5)).get<std::vector<std::string>>(), .title = text(6),
				.body = text(7), .reference = text(8) } });
	});
	return out;
}

int give_up_submissions(db::Connection& db, std::int64_t max_age) {
	auto stmt = db.prepare("WITH old AS (DELETE FROM cc_submissions WHERE created_at <= now() - make_interval(secs => ?) RETURNING link_id) "
		"UPDATE cc_links SET status = 'failed', updated_at = now() FROM old WHERE cc_links.id = old.link_id RETURNING cc_links.id");
	stmt.bind_all(max_age);
	int count = 0;
	stmt.for_each([&](const db::Row&) { ++count; });
	return count;
}

}
