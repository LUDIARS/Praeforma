// Domain: live-review
#include "pf/routes/revision_task_store.hpp"

#include <cstdio>

#include "pf/json/js_parse.hpp"
#include "pf/live_review/schema.hpp"
#include "pf/live_review/status.hpp"
#include "pf/routes/route_util.hpp"

namespace pf::routes::revision_tasks {

using lapilli::Json;
using db::Row;

namespace {

const char* const kTaskColumns =
	"t.id,t.project_id,t.source,t.source_event_id,t.title,t.status,t.layout_id,l.name AS scene_name,t.app,"
	"t.annotation_count,t.assignee,t.resolution_note,t.external_ref,t.fragment_id,t.revision,t.created_by,t.created_at,"
	"t.updated_by,t.updated_at,t.resolved_at,t.layout_applied";
const char* const kTaskFrom = " FROM spec_revision_tasks t LEFT JOIN layouts l ON l.id=t.layout_id";

Json nullable(const Row& row, int column) { return row.is_null(column) ? Json(nullptr) : Json(std::string(row.text(column))); }

//Number(text) (整数・numeric のテキスト出力)
double number(const Row& row, int column) { return row.is_null(column) ? 0 : std::stod(std::string(row.text(column))); }

//parseStored: JSON.parse。読めなければ Node と同じく 500 にする
Json parse_stored(std::string_view text) {
	auto parsed = json::js_parse_body(text);
	if (!parsed) throw std::runtime_error("stored JSON is not readable");
	return std::move(*parsed);
}

void bind_optional(db::Statement& stmt, int index, const std::optional<std::string>& value) {
	if (value) stmt.bind_text(index, *value);
	else stmt.bind_null(index);
}

//encodeURIComponent
std::string encode_uri_component(std::string_view text) {
	static constexpr char kHex[] = "0123456789ABCDEF";
	std::string out;
	for (const char ch : text) {
		const auto c = static_cast<unsigned char>(ch);
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '!'
			|| c == '~' || c == '*' || c == '\'' || c == '(' || c == ')') {
			out += ch;
		} else {
			out += '%';
			out += kHex[c >> 4];
			out += kHex[c & 15];
		}
	}
	return out;
}

//toRevisionTask
Json task_from_row(const Row& row) {
	Json t = Json::object();
	t["id"] = std::string(row.text(0));
	t["projectId"] = std::string(row.text(1));
	t["source"] = std::string(row.text(2));
	t["sourceEventId"] = std::string(row.text(3));
	t["title"] = std::string(row.text(4));
	t["status"] = std::string(row.text(5));
	t["layoutId"] = nullable(row, 6);
	t["sceneName"] = nullable(row, 7);
	t["app"] = parse_stored(row.text(8));
	t["annotationCount"] = number(row, 9);
	t["assignee"] = nullable(row, 10);
	t["resolutionNote"] = row.is_null(11) ? std::string() : std::string(row.text(11));
	t["externalRef"] = nullable(row, 12);
	t["fragmentId"] = nullable(row, 13);
	t["revision"] = number(row, 14);
	t["createdBy"] = std::string(row.text(15));
	t["createdAt"] = std::string(row.text(16));
	t["updatedBy"] = nullable(row, 17);
	t["updatedAt"] = std::string(row.text(18));
	t["resolvedAt"] = nullable(row, 19);
	t["layoutApplied"] = live_review::parse_layout_applied(row.is_null(20) ? std::string_view() : row.text(20));
	return t;
}

}

ListResult list_tasks(db::Connection& db, const std::string& pid, const ListQuery& query) {
	std::string where = "t.project_id=?";
	if (query.status) where += " AND t.status=?";
	if (query.layout_id) where += " AND t.layout_id=?";
	auto stmt = db.prepare(std::string("SELECT ") + kTaskColumns + kTaskFrom + " WHERE " + where + " ORDER BY t.created_at DESC, t.id DESC LIMIT ? OFFSET ?");
	int index = 1;
	stmt.bind_text(index++, pid);
	if (query.status) stmt.bind_text(index++, *query.status);
	if (query.layout_id) stmt.bind_text(index++, *query.layout_id);
	stmt.bind_number(index++, query.limit + 1);
	stmt.bind_number(index, query.offset);
	ListResult result{ Json::array(), false };
	double rows = 0;
	stmt.for_each([&](const Row& row) {
		rows += 1;
		if (rows <= query.limit) result.items.push_back(task_from_row(row));
	});
	result.has_more = rows > query.limit;
	return result;
}

Json count_tasks(db::Connection& db, const std::string& pid) {
	Json counts = Json::object();
	for (const std::string& status : live_review::status_names()) counts[status] = 0;
	auto stmt = db.prepare("SELECT status, COUNT(*) AS n FROM spec_revision_tasks WHERE project_id=? GROUP BY status");
	stmt.bind_all(pid);
	stmt.for_each([&](const Row& row) {
		const std::string status(row.text(0));
		if (counts.contains(status)) counts[status] = number(row, 1);
	});
	return counts;
}

std::optional<Json> read_task(db::Connection& db, const std::string& pid, const std::string& tid) {
	auto stmt = db.prepare(std::string("SELECT ") + kTaskColumns + kTaskFrom + " WHERE t.project_id=? AND t.id=?");
	stmt.bind_all(pid, tid);
	return stmt.first([](const Row& row) { return task_from_row(row); });
}

std::optional<Json> read_payload(db::Connection& db, const std::string& pid, const std::string& tid) {
	auto stmt = db.prepare("SELECT payload FROM spec_revision_tasks WHERE project_id=? AND id=?");
	stmt.bind_all(pid, tid);
	return stmt.first([](const Row& row) { return parse_stored(row.text(0)); });
}

Json list_images(db::Connection& db, const std::string& pid, const std::string& tid) {
	auto stmt = db.prepare("SELECT i.shot_id,i.content_type,i.byte_length,i.deleted_at FROM spec_revision_task_images i "
		"JOIN spec_revision_tasks t ON t.id=i.task_id WHERE t.project_id=? AND i.task_id=? ORDER BY i.shot_id");
	stmt.bind_all(pid, tid);
	const std::string base = "/api/projects/" + encode_uri_component(pid) + "/revision-tasks/" + encode_uri_component(tid) + "/images/";
	Json images = Json::array();
	stmt.for_each([&](const Row& row) {
		const std::string shot_id(row.text(0));
		Json image = Json::object();
		image["shotId"] = shot_id;
		image["contentType"] = std::string(row.text(1));
		image["byteLength"] = number(row, 2);
		image["deletedAt"] = nullable(row, 3);
		image["url"] = row.is_null(3) ? Json(base + encode_uri_component(shot_id)) : Json(nullptr);
		images.push_back(std::move(image));
	});
	return images;
}

std::optional<StoredImage> read_image(db::Connection& db, const std::string& pid, const std::string& tid, const std::string& shot_id) {
	auto stmt = db.prepare("SELECT i.content_type,i.data_base64 FROM spec_revision_task_images i JOIN spec_revision_tasks t ON t.id=i.task_id "
		"WHERE t.project_id=? AND i.task_id=? AND i.shot_id=? AND i.deleted_at IS NULL");
	stmt.bind_all(pid, tid, shot_id);
	return stmt.first([](const Row& row) { return StoredImage{ std::string(row.text(0)), live_review::decode_base64(row.text(1)) }; });
}

std::optional<SubmissionRow> find_by_submission(db::Connection& db, const std::string& pid, const std::string& source, const std::string& event_id) {
	auto stmt = db.prepare("SELECT id,payload_sha256,created_by FROM spec_revision_tasks WHERE project_id=? AND source=? AND source_event_id=?");
	stmt.bind_all(pid, source, event_id);
	return stmt.first([](const Row& row) {
		return SubmissionRow{ std::string(row.text(0)), std::string(row.text(1)), std::string(row.text(2)) };
	});
}

bool layout_belongs_to_project(db::Connection& db, const std::string& pid, const std::string& layout_id) {
	auto stmt = db.prepare("SELECT id FROM layouts WHERE id=? AND project_id=? AND deleted_at IS NULL");
	stmt.bind_all(layout_id, pid);
	int rows = 0;
	stmt.for_each([&](const Row&) { ++rows; });
	return rows == 1;
}

double project_image_bytes(db::Connection& db, const std::string& pid) {
	auto stmt = db.prepare("SELECT COALESCE(SUM(i.byte_length),0) AS total FROM spec_revision_task_images i "
		"JOIN spec_revision_tasks t ON t.id=i.task_id WHERE t.project_id=? AND i.deleted_at IS NULL");
	stmt.bind_all(pid);
	return stmt.first([](const Row& row) { return number(row, 0); }).value_or(0);
}

std::optional<live_review::StoredScene> read_stored_scene(db::Connection& db, const std::string& pid, const std::string& layout_id, bool lock) {
	auto stmt = db.prepare(std::string("SELECT d.payload,d.revision FROM scene_documents d JOIN layouts l ON l.id=d.layout_id "
		"WHERE d.layout_id=? AND d.project_id=? AND l.project_id=? AND l.deleted_at IS NULL") + (lock ? " FOR UPDATE OF d" : ""));
	stmt.bind_all(layout_id, pid, pid);
	return stmt.first([&](const Row& row) { return live_review::to_stored_scene(layout_id, parse_stored(row.text(0)), number(row, 1)); });
}

void insert_task(db::Connection& db, const TaskInsert& input) {
	in_transaction(db, [&] {
		//spec_fragments は既存の時刻の型 (timestamptz) のまま
		auto fragment = db.prepare("INSERT INTO spec_fragments(id,project_id,content,source,source_event_id,created_by,created_at) "
			"VALUES(?,?,?,?,?,?,?) ON CONFLICT DO NOTHING RETURNING id");
		fragment.bind_all(input.fragment_id, input.project_id, input.fragment_content, std::string(live_review::kSource), input.source_event_id,
			input.actor, input.now);
		if (!fragment.first([](const Row&) { return true; })) throw SubmissionRace();
		auto task = db.prepare("INSERT INTO spec_revision_tasks(id,project_id,source,source_event_id,title,status,layout_id,app,payload,payload_sha256,"
			"annotation_count,resolution_note,fragment_id,revision,created_by,created_at,updated_at) "
			"VALUES(?,?,?,?,?,'open',?,?,?,?,?,'',?,1,?,?,?) ON CONFLICT DO NOTHING RETURNING id");
		task.bind_text(1, input.id);
		task.bind_text(2, input.project_id);
		task.bind_text(3, live_review::kSource);
		task.bind_text(4, input.source_event_id);
		task.bind_text(5, input.title);
		bind_optional(task, 6, input.layout_id);
		task.bind_text(7, input.app_json);
		task.bind_text(8, input.payload_json);
		task.bind_text(9, input.payload_sha256);
		task.bind_number(10, input.annotation_count);
		task.bind_text(11, input.fragment_id);
		task.bind_text(12, input.actor);
		task.bind_text(13, input.now);
		task.bind_text(14, input.now);
		if (!task.first([](const Row&) { return true; })) throw SubmissionRace();
		for (const live_review::DecodedImage& image : input.images) {
			auto stmt = db.prepare("INSERT INTO spec_revision_task_images(task_id,shot_id,content_type,data_base64,byte_length) VALUES(?,?,?,?,?)");
			stmt.bind_all(input.id, image.shot_id, image.content_type, image.data_base64, image.byte_length);
			stmt.run();
		}
	});
}

bool update_task(db::Connection& db, const std::string& pid, const std::string& tid, double expected_revision, const TaskUpdate& fields,
	const std::string& actor, const std::string& now) {
	auto stmt = db.prepare("UPDATE spec_revision_tasks SET status=?,resolved_at=?,assignee=?,resolution_note=?,external_ref=?,"
		"revision=revision+1,updated_by=?,updated_at=? WHERE project_id=? AND id=? AND revision=? RETURNING id");
	stmt.bind_text(1, fields.status);
	bind_optional(stmt, 2, fields.resolved_at);
	bind_optional(stmt, 3, fields.assignee);
	stmt.bind_text(4, fields.resolution_note);
	bind_optional(stmt, 5, fields.external_ref);
	stmt.bind_text(6, actor);
	stmt.bind_text(7, now);
	stmt.bind_text(8, pid);
	stmt.bind_text(9, tid);
	stmt.bind_number(10, expected_revision);
	return stmt.first([](const Row&) { return true; }).has_value();
}

ImageDelete delete_image(db::Connection& db, const std::string& pid, const std::string& tid, const std::string& shot_id, const std::string& now) {
	bool cleared = false;
	bool present = false;
	in_transaction(db, [&] {
		auto clear = db.prepare("UPDATE spec_revision_task_images SET data_base64='',deleted_at=? WHERE task_id=? AND shot_id=? AND deleted_at IS NULL "
			"AND EXISTS(SELECT 1 FROM spec_revision_tasks t WHERE t.id=? AND t.project_id=?) RETURNING shot_id");
		clear.bind_all(now, tid, shot_id, tid, pid);
		cleared = clear.first([](const Row&) { return true; }).has_value();
		auto exists = db.prepare("SELECT i.shot_id FROM spec_revision_task_images i JOIN spec_revision_tasks t ON t.id=i.task_id "
			"WHERE t.project_id=? AND i.task_id=? AND i.shot_id=?");
		exists.bind_all(pid, tid, shot_id);
		present = exists.first([](const Row&) { return true; }).has_value();
	});
	if (cleared) return ImageDelete::deleted;
	return present ? ImageDelete::already : ImageDelete::missing;
}

}
