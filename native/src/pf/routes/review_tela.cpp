// Domain: live-review
#include "pf/routes/review_overlay.hpp"
#include "pf/http/app_error.hpp"
#include "lapilli/js_math.hpp"
#include "lapilli/text.hpp"
#include <algorithm>
#include <map>
#include <sstream>

namespace pf::routes {
namespace {
using http::AppError;
using lapilli::Json;

std::string s(const Json& v) {
	if (v.is_null())
		return "";
	return v.is_string() ? v.get<std::string>() : lapilli::json::stringify(v);
}

std::string quoted_field(const std::string& value) {
	std::string out = "\"";
	bool space = false;
	for (auto c : value) {
		if (c == '\r' || c == '\n' || c == '\t') {
			if (!space)
				out += ' ';
			space = true;
			continue;
		}
		space = false;
		if (c == '\\' || c == '"')
			out += '\\';
		out += c;
	}
	return out + '"';
}

std::string coord(double value) {
	return lapilli::json::number_to_js_string(lapilli::js_math::js_round(value * 100) / 100);
}

std::string size_of(double value) {
	return coord(std::max(0.01, value));
}

struct Layer {
	std::string id, name;
	bool visible;
	std::vector<std::string> elements;

	void add(const std::string& key, const std::string& kind, const std::string& label, double x = 0, double y = 0,
			 double width = 1, double height = 1) {
		elements.push_back("element " + quoted_field(id) + " " + quoted_field(key) + " " + quoted_field(kind) + " " +
						   quoted_field(label) + " " + coord(x) + " " + coord(y) + " " + size_of(width) + " " +
						   size_of(height) + "\n");
	}

	void section(const std::string& mode, const std::string& key, const std::string& title, const std::string& body) {
		const auto suffix = mode + "/" + uri_component(key);
		add("pf-review-heading/" + suffix, "text", title);
		std::size_t start = 0;
		int page = 0;
		while (true) {
			const auto end = body.find('\n', start);
			auto line = body.substr(start, end - start);
			if (end != std::string::npos && line.ends_with('\r'))
				line.pop_back();
			if (line.empty())
				line = " ";
			std::size_t first = 0;
			int count = 0;
			for (std::size_t i = 0; i <= line.size(); ++i) {
				if (i < line.size() && (line[i] & 0xc0) == 0x80)
					continue;
				if (count == 1000 || i == line.size()) {
					add("pf-review-body/" + suffix + "/" + std::to_string(page++), "text", line.substr(first, i - first));
					count = 0;
					first = i;
				}
				++count;
			}
			if (end == std::string::npos)
				break;
			start = end + 1;
		}
	}
};

void implementation(Layer& layer, const Json& data, const Json* scenario) {
	static const std::map<std::string, std::string> labels{{"unregistered", "タスク未登録"},
														   {"in_progress", "実装タスク未完了"},
														   {"returned", "差し戻し・追加作業あり"},
														   {"specification_changed", "仕様変更・再確認が必要"},
														   {"awaiting_confirmation", "タスク完了・人間確認待ち"},
														   {"completed", "人間確認済み・完了"}};
	for (const auto& item : data.at("implementation").at("items")) {
		if (scenario ? item.at("kind") != "scenario" || item.at("id") != scenario->at("id") : item.at("kind") != "spec")
			continue;
		std::string body;
		for (const auto& task : item.at("tasks")) {
			if (!body.empty())
				body += "\n\n";
			body += s(task.at("title")) + ": " + s(task.at("status")) + "\nActio タスク: " + s(task.at("id"));
		}
		if (body.empty())
			body = "Actio に対象タスクを関連付けてください。";
		const auto& c = item.at("confirmation");
		if (!c.is_null())
			body += "\n人間確認: " + s(c.at("confirmedAt")) + "\n" + s(c.at("note"));
		layer.section("status", "implementation-" + s(item.at("kind")) + "-" + s(item.at("id")),
					  s(item.at("title")) + ": " + labels.at(s(item.at("state"))), body);
	}
}

void project_sections(Layer& layer, const Json& data) {
	for (const auto& spec : data.at("specs")) {
		const auto body = s(spec.at("description"));
		layer.section("spec", "spec-" + s(spec.at("id")),
					  s(spec.at("code")) + " " + s(spec.at("title")) + " (" + s(spec.at("status")) + " v" +
						  s(spec.at("version")) + ")",
					  body.empty() ? "本文は未記入です。" : body);
	}
	layer.section("status", "actio", "Actio の実装状況", s(data.at("implementation").at("message")));
	implementation(layer, data, nullptr);
	const auto& summary = data.at("acceptance");
	const auto& latest = summary.at("latestRun");
	const auto& r = summary.at("results");
	std::string tests = "テスト: 未実施";
	if (!latest.is_null())
		tests = s(latest.at("status")) + "\n合格 " + s(r.at("passed")) + " / 失敗 " + s(r.at("failed")) + " / 評価不可 " +
				s(r.at("blocked")) + " / 未判定 " + s(r.at("pending")) + "\nテスト対象仕様版: 不明";
	layer.section("status", "tests", "プロジェクト全体のテスト", tests + "\n現行仕様版: " + s(summary.at("specVersion")));
}

void scenario_sections(Layer& layer, const Json& data, const Json& scenario) {
	const auto id = s(scenario.at("id"));
	const auto experience = s(scenario.at("experience"));
	std::string body = "ユーザー体験: " + (experience.empty() ? "未記入" : experience);
	for (const auto key : {"goal", "visualDirection"})
		if (!s(scenario.at(key)).empty())
			body += "\n" + s(scenario.at(key));
	body += "\n成功条件: " + s(scenario.at("successOutcome"));
	layer.section("spec", "scenario-" + id, s(scenario.at("name")) + " r" + s(scenario.at("revision")), body);
	implementation(layer, data, &scenario);
	int i = 0;
	for (const auto& e : scenario.at("evidence")) {
		layer.section("status", "evidence-" + id + "-" + std::to_string(i++),
					  s(e.at("kind")) + ": " + s(e.at("status")) + (e.at("isStale").get<bool>() ? "（再確認が必要）" : ""),
					  s(e.at("sourceRevision")) + "\n" + s(e.at("sourceRef")));
	}
}
} // namespace

std::string review_tela(const Json& data, const std::string& frame_id) {
	const auto& scene = data.at("scene");
	const Json* frame = nullptr;
	if (!scene.is_null()) {
		for (const auto& f : scene.at("canvas").at("frames"))
			if (frame_id.empty() || f.at("id") == frame_id) {
				frame = &f;
				break;
			}
	}
	if (!frame && !frame_id.empty())
		throw AppError::bad_request("指定したシーン画面がありません。");
	const auto name = frame ? s(frame->at("name")) : s(data.at("projectName"));
	const double width = frame ? frame->at("width").get<double>() : 1280;
	const double height = frame ? frame->at("height").get<double>() : 720;
	std::vector<Layer> layers{{"base", "シーンの基本要素", true, {}}, {"review-project", "シナリオなし", true, {}}};
	if (frame && scene.at("canvas").contains("elements")) {
		for (const auto& e : scene.at("canvas").at("elements"))
			if (e.at("frame_id") == frame->at("id"))
				layers[0].add(s(e.at("id")), s(e.at("kind")), s(e.at("label")), e.at("x"), e.at("y"), e.at("width"),
							  e.at("height"));
	}
	project_sections(layers[1], data);
	for (const auto& scenario : data.at("scenarios")) {
		Layer layer{"scenario-" + s(scenario.at("id")), s(scenario.at("name")), false, {}};
		const auto& canvas = scenario.at("canvas");
		for (const auto& f : canvas.at("frames")) {
			if (frame &&
				(!f.contains("scene_ref") || !f.at("scene_ref").is_object() ||
				 f.at("scene_ref").at("layout_id") != scene.at("id") || f.at("scene_ref").at("frame_id") != frame->at("id")))
				continue;
			const double w = f.at("width"), h = f.at("height"), k = std::min(width / w, height / h);
			for (const auto& e : canvas.at("elements"))
				if (e.at("frame_id") == f.at("id"))
					layer.add(s(f.at("id")) + "-" + s(e.at("id")), s(e.at("kind")), s(e.at("label")),
							  (width - w * k) / 2 + e.at("x").get<double>() * k,
							  (height - h * k) / 2 + e.at("y").get<double>() * k, e.at("width").get<double>() * k,
							  e.at("height").get<double>() * k);
		}
		scenario_sections(layer, data, scenario);
		layers.push_back(std::move(layer));
	}
	if (layers.size() > 32)
		throw AppError::bad_request("Tela へ書き出せるシーンは32件までです。");
	std::size_t n = 0;
	for (const auto& layer : layers)
		n += layer.elements.size();
	if (n > 1024)
		throw AppError::bad_request("Tela へ書き出せる要素は1024件までです（現在" + std::to_string(n) + "件）。");
	std::string out =
		"TELA_SCENE_OVERLAY 1\nframe " + quoted_field(name) + " " + size_of(width) + " " + size_of(height) + "\n";
	for (const auto& l : layers)
		out += "scene " + quoted_field(l.id) + " " + quoted_field(l.name) + (l.visible ? " 1\n" : " 0\n");
	for (const auto& l : layers)
		for (const auto& e : l.elements)
			out += e;
	return out;
}
} // namespace pf::routes
