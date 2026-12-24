// Domain: live-review
//ライブレビュー (pf-live-review/1) の純粋な部分を、Node 版 (shared/live-review.ts と server/src/lib/revision-*.ts) で作った期待値と突き合わせる。
//  期待値は native/tools/gen-live-review-fixtures.mjs が作る tests/fixtures/live-review.json
#include <fstream>
#include <sstream>

#include "check.hpp"
#include "lapilli/json.hpp"
#include "pf/http/app_error.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/live_review/images.hpp"
#include "pf/live_review/layout.hpp"
#include "pf/live_review/schema.hpp"
#include "pf/live_review/status.hpp"
#include "pf/live_review/text.hpp"
#include "pf/routes/revision_task_submit.hpp"
#include "pf/zod/zod.hpp"

using lapilli::Json;
namespace lr = pf::live_review;

namespace {

const Json& fixtures() {
	static const Json all = [] {
		std::ifstream in(PF_TEST_FIXTURES "/live-review.json", std::ios::binary);
		std::stringstream ss;
		ss << in.rdbuf();
		return lapilli::json::parse(ss.str());
	}();
	return all;
}

std::string dump(const Json& v) { return lapilli::json::stringify(v); }

std::string label(const Json& c) { return c.contains("label") ? c.at("label").get<std::string>() : c.at("text").get<std::string>(); }

//違ったときにどの入力かわかるように、ラベルを前につける
void check_same(const Json& c, const std::string& what, const std::string& got, const std::string& want) {
	CHECK_EQ(label(c) + " " + what + ": " + got, label(c) + " " + what + ": " + want);
}

}

TEST_CASE("提出の検査: zod の safeParse と error.flatten() が Node と同じ") {
	for (const Json& c : fixtures().at("submissions")) {
		const auto value = pf::json::js_parse_body(c.at("text").get<std::string>());
		check_same(c, "json", value ? "true" : "false", c.at("json").get<bool>() ? "true" : "false");
		if (!value) continue;
		const auto parsed = pf::zod::safe_parse(lr::submission_schema(), &*value);
		check_same(c, "success", parsed.success() ? "true" : "false", c.at("success").get<bool>() ? "true" : "false");
		if (parsed.success() && c.at("success").get<bool>()) check_same(c, "data", dump(*parsed.data), dump(c.at("data")));
		else if (!parsed.success() && !c.at("success").get<bool>()) check_same(c, "flatten", dump(parsed.flatten()), dump(c.at("flatten")));
	}
}

TEST_CASE("題名・断片の本文・保存する app と payload が Node と同じ") {
	for (const Json& c : fixtures().at("submissions")) {
		if (!c.value("success", false)) continue;
		const Json& data = c.at("data");
		check_same(c, "title", lr::title(data), c.at("title").get<std::string>());
		check_same(c, "fragment", lr::fragment_content(data, "TASK01"), c.at("fragment").get<std::string>());
		check_same(c, "fragment150", lr::fragment_content(data, "TASK01", 150), c.at("fragmentSmall").get<std::string>());
		check_same(c, "fragment20", lr::fragment_content(data, "TASK01", 20), c.at("fragmentTiny").get<std::string>());
		check_same(c, "app", dump(data.at("app")), c.at("appJson").get<std::string>());
		check_same(c, "payload", dump(pf::routes::revision_tasks::stored_payload(data)), c.at("payloadJson").get<std::string>());
	}
}

TEST_CASE("画像の復号: 種類・バイト数・先頭バイトの不一致が Node と同じ") {
	for (const Json& c : fixtures().at("submissions")) {
		if (!c.value("success", false)) continue;
		Json got;
		try {
			got = Json::array();
			for (const auto& image : lr::decode_submission_images(c.at("data").at("shots")))
				got.push_back(Json{ { "shotId", image.shot_id }, { "contentType", image.content_type }, { "byteLength", image.byte_length } });
		} catch (const pf::http::AppError& e) {
			const Json body = e.to_json();
			got = Json{ { "error", e.error() }, { "detail", body.contains("detail") ? body.at("detail") : Json(nullptr) } };
		}
		check_same(c, "images", dump(got), dump(c.at("images")));
	}
}

TEST_CASE("画像の保存量: 収まらなければ 1 枚も保存しない") {
	std::vector<lr::DecodedImage> images{ { "a", "image/png", "", 10 }, { "b", "image/png", "", 20 } };
	const auto fits = lr::fit_images_to_storage(images, 70, 100);
	CHECK_EQ(fits.images.size(), std::size_t(2));
	CHECK(!fits.dropped);
	const auto over = lr::fit_images_to_storage(images, 71, 100);
	CHECK_EQ(over.images.size(), std::size_t(0));
	CHECK(over.dropped);
	const auto none = lr::fit_images_to_storage({}, 1000, 100);
	CHECK(!none.dropped);
}

TEST_CASE("base64: Buffer.from(value, 'base64') と同じ読み方") {
	CHECK_EQ(lr::encode_base64(lr::decode_base64("aGVsbG8=")), std::string("aGVsbG8="));
	CHECK_EQ(lr::decode_base64("aGVsbG8"), std::string("hello"));
	CHECK_EQ(lr::decode_base64("aGVs bG8="), std::string("hello"));
	CHECK_EQ(lr::decode_base64("aGVsbG8=AAAA"), std::string("hello"));
	CHECK_EQ(lr::decode_base64("aGVs!bG8="), std::string("hello"));
	CHECK_EQ(lr::decode_base64("a"), std::string(""));
	CHECK_EQ(lr::base64_decoded_length("aGVsbG8="), 5.0);
	CHECK(lr::image_signature_matches("image/jpeg", std::string("\xFF\xD8\xFF\x00", 4)));
	CHECK(!lr::image_signature_matches("image/png", std::string("\xFF\xD8\xFF\x00", 4)));
	CHECK(lr::image_signature_matches("image/webp", std::string("RIFF\x04\x00\x00\x00WEBPV", 13)));
	CHECK(!lr::image_signature_matches("image/webp", std::string("RIFF\x04\x00\x00\x00WEBX", 12)));
}

TEST_CASE("状態の移り変わり (PF-LR-3) が Node と同じ") {
	for (const Json& c : fixtures().at("status")) {
		const std::string from = c.at("from").get<std::string>();
		const std::optional<std::string> to = c.at("to").is_null() ? std::nullopt : std::optional<std::string>(c.at("to").get<std::string>());
		const lr::StatusState state{ from, c.at("resolvedAt").is_null() ? std::nullopt : std::optional<std::string>(c.at("resolvedAt").get<std::string>()) };
		const std::string key = from + "->" + (to ? *to : "-") + (state.resolved_at ? " (resolved)" : "");
		if (to) CHECK_EQ(key + " can " + (lr::can_transition(from, *to) ? "1" : "0"), key + " can " + (c.at("can").get<bool>() ? "1" : "0"));
		const auto plan = lr::plan_status(state, to, "NOW");
		Json got = nullptr;
		if (plan) got = Json{ { "status", plan->status }, { "resolvedAt", plan->resolved_at ? Json(*plan->resolved_at) : Json(nullptr) } };
		CHECK_EQ(key + " plan " + dump(got), key + " plan " + dump(c.at("plan")));
	}
}

TEST_CASE("PATCH と「シーンに反映」の本文の検査が Node と同じ") {
	const auto run = [](const Json& cases, const pf::zod::Schema& schema) {
		for (const Json& c : cases) {
			const auto value = pf::json::js_parse_body(c.at("text").get<std::string>());
			const auto parsed = pf::zod::safe_parse(schema, &*value);
			check_same(c, "success", parsed.success() ? "true" : "false", c.at("success").get<bool>() ? "true" : "false");
			const std::string got = parsed.success() ? dump(*parsed.data) : dump(parsed.flatten());
			check_same(c, "out", got, dump(parsed.success() ? c.at("data") : c.at("flatten")));
		}
	};
	run(fixtures().at("patch"), lr::patch_schema());
	run(fixtures().at("apply"), lr::apply_request_schema());
}

TEST_CASE("シーンの部品への結び付き・位置の計算・反映後の文書が Node と同じ") {
	for (const Json& c : fixtures().at("layout")) {
		std::optional<lr::StoredScene> scene;
		if (!c.at("document").is_null()) scene = lr::StoredScene{ "L1", 9, c.at("document") };
		const Json& shot = c.at("shot");
		const Json& item = c.at("item");
		const auto link = lr::find_layout_link(shot, item, scene ? &*scene : nullptr);
		Json got_link = link.ok ? Json{ { "ok", true }, { "frameId", link.frame->at("id") }, { "elementId", link.element->at("id") } }
								: Json{ { "ok", false }, { "reason", link.reason } };
		check_same(c, "link", dump(got_link), dump(c.at("link")));
		const Json* frame = nullptr;
		const Json fallback{ { "width", 1280 }, { "height", 720 } };
		if (scene && shot.at("scene").contains("frameId"))
			for (const Json& f : scene->document.at("canvas").at("frames"))
				if (f.at("id") == shot.at("scene").at("frameId")) frame = &f;
		const auto rect = lr::layout_target_rect(item.at("toRect"), frame ? *frame : fallback);
		check_same(c, "rect", dump(Json{ { "x", rect.x }, { "y", rect.y }, { "width", rect.width }, { "height", rect.height } }), dump(c.at("rect")));
		const auto plan = lr::plan_layout_apply(shot, item, scene ? &*scene : nullptr);
		Json got_plan;
		if (plan.ok) {
			got_plan = Json{ { "ok", true }, { "document", plan.document }, { "elementId", plan.element_id }, { "frameId", plan.frame_id } };
		} else {
			got_plan = Json{ { "ok", false }, { "reason", plan.reason } };
			if (plan.reason == "invalid_scene") got_plan["detail"] = plan.detail;
		}
		check_same(c, "plan", dump(got_plan), dump(c.at("plan")));
	}
}

TEST_CASE("layout_applied の読み方と記録が Node と同じ") {
	for (const Json& c : fixtures().at("applied"))
		check_same(c, "entries", dump(lr::parse_layout_applied(c.at("text").get<std::string>())), dump(c.at("entries")));
	const Json entry{ { "annotationId", "a" }, { "sceneRevision", 2 }, { "appliedAt", "t" }, { "appliedBy", "u" } };
	const auto first = lr::record_layout_applied(Json::array(), entry);
	CHECK(first.has_value());
	CHECK_EQ(first->size(), std::size_t(1));
	CHECK(!lr::record_layout_applied(*first, entry).has_value());
}

TEST_CASE("提出の本文: 壊れた UTF-8 と JSON でないものは invalid_json、ハッシュは生のバイト列") {
	namespace rt = pf::routes::revision_tasks;
	const auto code = [](std::string_view raw) {
		try {
			(void)rt::parse_submission(raw);
			return std::string("ok");
		} catch (const pf::http::AppError& e) {
			return e.error() + " " + dump(e.to_json().value("detail", Json(nullptr)));
		}
	};
	CHECK_EQ(code("\"\xff\""), std::string("invalid_live_review {\"code\":\"invalid_json\"}"));
	CHECK_EQ(code("{"), std::string("invalid_live_review {\"code\":\"invalid_json\"}"));
	CHECK_EQ(code(fixtures().at("submissions").at(0).at("text").get<std::string>()), std::string("ok"));
	CHECK_EQ(rt::raw_body_sha256(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
	CHECK_EQ(rt::raw_body_sha256("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
	CHECK(rt::is_replay("h", "u", "h", "u"));
	CHECK(!rt::is_replay("h", "u", "h", "v"));
	CHECK(!rt::is_replay("h", "u", "g", "u"));
}

PF_TEST_MAIN()
