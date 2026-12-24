// Domain: live-review
#include "pf/routes/revision_task_submit.hpp"

#include <array>
#include <openssl/sha.h>
#include <optional>

#include "lapilli/text.hpp"
#include "pf/http/api.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/live_review/images.hpp"
#include "pf/live_review/schema.hpp"
#include "pf/live_review/text.hpp"
#include "pf/routes/revision_task_store.hpp"

namespace pf::routes::revision_tasks {

using lapilli::Json;
using http::AppError;

namespace {

//answerResend: 同じ clientSubmissionId の登録があれば、再送 (200) か 409。無ければ空
std::optional<SubmitResult> answer_resend(db::Connection& db, const std::string& pid, const std::string& event_id, const std::string& digest,
	const std::string& actor) {
	const auto existing = find_by_submission(db, pid, live_review::kSource, event_id);
	if (!existing) return std::nullopt;
	if (!is_replay(existing->payload_sha256, existing->created_by, digest, actor)) throw AppError::conflict("revision_task_event_conflict");
	auto task = read_task(db, pid, existing->id);
	if (!task) throw AppError::conflict("revision_task_event_conflict");
	return SubmitResult{ 200, Json{ { "task", std::move(*task) }, { "replayed", true } } };
}

}

std::string raw_body_sha256(std::string_view raw) {
	std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): OpenSSL の入力はバイト列 (§C2.5)
	SHA256(reinterpret_cast<const unsigned char*>(raw.data()), raw.size(), digest.data());
	static constexpr char kHex[] = "0123456789abcdef";
	std::string out;
	out.reserve(digest.size() * 2);
	for (const unsigned char c : digest) {
		out += kHex[c >> 4];
		out += kHex[c & 15];
	}
	return out;
}

Json parse_submission(std::string_view raw) {
	//TextDecoder('utf-8', { fatal: true }) → JSON.parse
	const auto value = lapilli::text::is_valid_utf8(raw) ? json::js_parse_body(raw) : std::nullopt;
	if (!value) throw AppError::bad_request("invalid_live_review", Json{ { "code", "invalid_json" } });
	const zod::Result parsed = zod::safe_parse(live_review::submission_schema(), &*value);
	if (!parsed.success()) throw AppError::bad_request("invalid_live_review", parsed.flatten());
	return *parsed.data;
}

bool is_replay(const std::string& stored_sha256, const std::string& stored_by, const std::string& digest, const std::string& actor) {
	return stored_sha256 == digest && stored_by == actor;
}

Json stored_payload(const Json& submission) {
	Json shots = Json::array();
	for (Json shot : submission.at("shots")) {
		if (shot.contains("image")) shot["image"] = Json{ { "contentType", shot.at("image").at("contentType") } };
		shots.push_back(std::move(shot));
	}
	Json payload = Json::object();
	payload["shots"] = std::move(shots);
	payload["annotations"] = submission.at("annotations");
	return payload;
}

SubmitResult submit(db::Connection& db, const std::string& pid, std::string_view raw, const std::string& actor, double image_storage_limit) {
	const Json submission = parse_submission(raw);
	auto images = live_review::decode_submission_images(submission.at("shots"));
	const std::string digest = raw_body_sha256(raw);
	const std::string event_id = submission.at("clientSubmissionId").get<std::string>();
	if (auto resend = answer_resend(db, pid, event_id, digest, actor)) return std::move(*resend);

	TaskInsert input;
	input.id = http::new_ulid();
	input.project_id = pid;
	input.source_event_id = event_id;
	input.title = live_review::title(submission);
	input.app_json = lapilli::json::stringify(submission.at("app"));
	input.payload_json = lapilli::json::stringify(stored_payload(submission));
	input.payload_sha256 = digest;
	input.annotation_count = static_cast<double>(submission.at("annotations").size());
	input.fragment_content = live_review::fragment_content(submission, input.id);
	Json warnings = Json::array();
	//最初のショットのシーンがこのプロジェクトに無ければ、拒否せず layout_id を空にして登録する
	const Json& first = submission.at("shots").at(0);
	if (first.contains("scene") && first.at("scene").contains("layoutId")) {
		const std::string layout_id = first.at("scene").at("layoutId").get<std::string>();
		if (layout_belongs_to_project(db, pid, layout_id)) input.layout_id = layout_id;
		else warnings.push_back("unknown_layout");
	}
	auto fitted = live_review::fit_images_to_storage(std::move(images), project_image_bytes(db, pid), image_storage_limit);
	if (fitted.dropped) warnings.push_back("images_dropped_storage_full");
	input.images = std::move(fitted.images);
	input.fragment_id = http::new_ulid();
	input.actor = actor;
	input.now = http::now_timestamp();
	try {
		insert_task(db, input);
	} catch (const SubmissionRace&) {
		//別の要求が同じ提出 (またはその断片) を先に登録した: 再送として答える
		if (auto raced = answer_resend(db, pid, event_id, digest, actor)) return std::move(*raced);
		throw AppError::conflict("revision_task_event_conflict");
	}
	auto task = read_task(db, pid, input.id);
	if (!task) throw AppError::internal("revision_task_missing");
	return SubmitResult{ 201, Json{ { "task", std::move(*task) }, { "replayed", false }, { "warnings", std::move(warnings) } } };
}

}
