// Domain: declared-frontend
#include "pf/areas/a13_frontend/scene_report.hpp"

#include <algorithm>
#include <optional>

#include "lapilli/text.hpp"
#include "pf/areas/a13_frontend/shapes.hpp"

namespace pf::frontend {

namespace {

constexpr std::size_t kMaxNest = 4;	//FORMAT_SCREEN.md: パーツの入れ子は 4 段まで

std::string text_at(const Json& one, const char* name) {
	const auto it = one.find(name);
	return it == one.end() || !it->is_string() ? std::string() : it->get<std::string>();
}
const Json& at_or(const Json& one, const char* name, const Json& other) {
	const auto it = one.find(name);
	return it == one.end() ? other : *it;
}
const Json& no_items() {
	static const Json none = Json::object();
	return none;
}

//値がどこから来たか。use の無い物は、答えの外から来た値
struct Source {
	OperationUse* use = nullptr;
	const Operation* operation = nullptr;
	std::string path;
};

//いま見ている宣言と、その中で使える値
struct Scope {
	const Json* unit = nullptr;
	std::string where;	//"scene cards"、"part card-list"
	std::string part = {};	//パーツの名前。シーンなら空
	std::vector<Source> items = {};	//list などの中。後ろほど内側
	std::map<std::string, Source> reads = {};
	std::map<std::string, Source> props = {};
	std::optional<Source> result = {};

	bool is_scene() const { return part.empty(); }
};

class Inspector {
public:
	Inspector(const Declared& set, SceneReport& out) : set_(set), out_(out) {}

	void run(const Json& scene) {
		Scope scope{ .unit = &scene, .where = "scene " + out_.name };
		own_ = scene.value("own", false);
		body(at_or(scene, "body", no_items()), scope);
		for (const Json& need : at_or(scene, "needs", no_items())) {
			if (!placed_.contains(text_at(need, "part"))) out_.missing.push_back(Json{ { "part", text_at(need, "part") }, { "why", text_at(need, "why") } });
		}
		for (auto* uses : { &reads_, &acts_ }) {
			for (auto& [op, use] : *uses) {
				required(use);
				(uses == &reads_ ? out_.reads : out_.acts).push_back(std::move(use));
			}
		}
	}

private:
	void say(const std::string& where, const std::string& what) {
		const std::string line = where + ": " + what;
		if (std::ranges::find(out_.problems, line) == out_.problems.end()) out_.problems.push_back(line);
	}
	const Operation* operation(const std::string& op) const {
		const auto it = set_.operations.find(op);
		return it == set_.operations.end() ? nullptr : &it->second;
	}

	OperationUse& use_of(std::map<std::string, OperationUse>& uses, const std::string& op, const Scope& scope) {
		OperationUse& use = uses[op];
		use.op = op;
		if (!scope.part.empty()) use.parts.insert(scope.part);
		const Operation* known = operation(op);
		if (!known) say(scope.where, "無い操作 " + op);
		else if ((known->level == "read") != (&uses == &reads_)) say(scope.where, op + (known->level == "read" ? " は読む操作なので、reads に書く" : " は読む操作ではない"));
		return use;
	}
	void give(OperationUse& use, const std::string& name, const std::string& from, const Scope& scope) {
		use.given[name].insert(from);
		const Operation* known = operation(use.op);
		if (known && known->input.contains("properties") && !known->input["properties"].contains(name)) say(scope.where, use.op + " の入力に無い " + name);
	}
	void required(const OperationUse& use) {
		const Operation* known = operation(use.op);
		if (!known) return;
		for (const Json& name : at_or(known->input, "required", no_items())) {
			if (name.is_string() && !use.given.contains(name.get<std::string>())) say("scene " + out_.name, use.op + " の入力 " + name.get<std::string>() + " を渡していない");
		}
	}

	//--- 値 ---
	//"steps.0.label" の番号は、並びの 1 件を指す ("steps[].label")
	static Source step(Source from, const std::string& more) {
		if (!from.use || more.empty()) return from;
		for (const std::string& name : lapilli::text::split(more, '.')) {
			if (!name.empty() && name.find_first_not_of("0123456789") == std::string::npos) from.path += "[]";
			else from.path += (from.path.empty() ? "" : ".") + name;
		}
		return from;
	}
	static Source each(Source from) {
		if (from.use) from.path += "[]";
		return from;
	}
	Source at(const std::string& path, const Scope& scope) const {
		const std::size_t dot = path.find('.');
		const std::string head = path.substr(0, dot), rest = dot == std::string::npos ? "" : path.substr(dot + 1);
		const auto inside = [&](const std::map<std::string, Source>& from) {
			const std::size_t next = rest.find('.');
			const auto it = from.find(rest.substr(0, next));
			return it == from.end() ? Source{} : step(it->second, next == std::string::npos ? "" : rest.substr(next + 1));
		};
		if (!head.starts_with('$')) return scope.items.empty() ? Source{} : step(scope.items.back(), path);
		if (head == "$item") return scope.items.empty() ? Source{} : step(scope.items.back(), rest);
		if (head == "$up") return scope.items.size() < 2 ? Source{} : step(scope.items[scope.items.size() - 2], rest);
		if (head == "$reads") return inside(scope.reads);
		if (head == "$props") return inside(scope.props);
		if (head == "$result" && scope.result) return step(*scope.result, rest);
		return {};
	}
	//見せた欄として数え、答えの形に無ければ知らせる
	void use(Source from, const Scope& scope) {
		while (from.path.ends_with("[]")) from.path.resize(from.path.size() - 2);
		if (!from.use || from.path.empty()) return;
		from.use->fields.insert(from.path);
		if (from.operation && from.operation->output && !shape_at(*from.operation->output, from.path)) say(scope.where, from.use->op + " の答えに無い欄 " + from.path);
	}
	void words(const std::string& text, const Scope& scope) {
		for (std::size_t open = text.find('{'); open != std::string::npos; open = text.find('{', open + 1)) {
			const std::size_t close = text.find('}', open);
			if (close == std::string::npos) return;
			const std::string inner = text.substr(open + 1, close - open - 1);
			std::string paths = inner.substr(0, inner.find('|'));
			for (std::size_t from = 0; from != std::string::npos;) {
				const std::size_t cut = paths.find("??", from);
				use(at(lapilli::text::js_trim(paths.substr(from, cut == std::string::npos ? cut : cut - from)), scope), scope);
				from = cut == std::string::npos ? cut : cut + 2;
			}
		}
	}
	//文字、場合分け、with や input の入れ子の、どの深さの印も読む
	void deep(const Json& one, const Scope& scope) {
		if (one.is_string()) return words(one.get_ref<const std::string&>(), scope);
		if (one.is_array()) {
			for (const Json& each : one) deep(each, scope);
		} else if (one.is_object()) {
			for (const auto& [name, each] : one.items()) {
				if (name == "when") when(each, scope);
				else deep(each, scope);
			}
		}
	}
	void when(const Json& one, const Scope& scope) {
		if (one.is_array()) {
			for (const Json& each : one) when(each, scope);
			return;
		}
		if (!one.is_object()) return;
		if (one.contains("any")) return when(one["any"], scope);
		use(at(text_at(one, "path"), scope), scope);
		for (const char* how : { "is", "not", "in", "notIn", "has" }) if (one.contains(how)) deep(one[how], scope);
	}

	//--- 要素 ---
	std::vector<Scope> rows(const Json& from, const Scope& scope) {
		std::vector<Scope> out;
		const Json paths = from.is_array() ? from : Json::array({ from });
		for (const Json& path : paths) {
			if (!path.is_string()) continue;
			const Source list = at(path.get<std::string>(), scope);
			use(list, scope);
			Scope inner = scope;
			inner.items.push_back(each(list));
			out.push_back(std::move(inner));
		}
		return out;
	}
	void options(const Json& one, const Scope& scope) {
		if (!one.is_object()) return;
		for (const Scope& row : rows(at_or(one, "from", no_items()), scope)) {
			//並びの中身が文字だけの時は {value} で指す。答えの欄ではない
			const Source& item = row.items.back();
			const Json* shape = item.operation && item.operation->output ? shape_at(*item.operation->output, item.path) : nullptr;
			if (shape && shape->contains("type") && !shape->contains("properties") && !shape->contains("additionalProperties")) continue;
			deep(at_or(one, "value", no_items()), row);
			deep(at_or(one, "label", no_items()), row);
		}
	}
	void go(const std::string& to, const Json& with, const Scope& scope) {
		const auto scene = set_.scenes.find(to);
		link({ .to = to, .scene = true, .exists = scene != set_.scenes.end() });
		if (scene == set_.scenes.end()) return say(scope.where, "無いシーン " + to);
		const Json& state = at_or(scene->second, "state", no_items());
		for (const auto& [name, each] : with.items()) if (!state.contains(name)) say(scope.where, "シーン " + to + " が受けない値 " + name);
	}
	void link(SceneLink one) {
		const auto known = std::ranges::find_if(out_.links, [&](const SceneLink& each) { return each.to == one.to && each.scene == one.scene; });
		if (known == out_.links.end()) out_.links.push_back(std::move(one));
	}
	void act(const Json& one, const Scope& scope, const Json& fields) {
		const std::string op = text_at(one, "op");
		OperationUse& use = use_of(acts_, op, scope);
		use.confirms = use.confirms || one.contains("confirm");
		for (const Json& field : fields) give(use, text_at(field, "name"), "入力欄「" + (field.contains("label") && field["label"].is_string() ? text_at(field, "label") : text_at(field, "name")) + "」", scope);
		for (const auto& [name, each] : at_or(one, "input", no_items()).items()) {
			give(use, name, each.is_string() ? each.get<std::string>() : lapilli::json::stringify(each), scope);
			deep(each, scope);
		}
		for (const char* name : { "label", "confirm", "screen" }) if (one.contains(name)) deep(one[name], scope);
		Scope after = scope;
		after.result = Source{ &use, operation(op), "" };
		if (one.contains("done")) deep(one["done"], after);
		if (one.contains("show")) body(one["show"], after);
		if (one.contains("emit")) deep(at_or(one["emit"], "with", no_items()), after);
	}
	void place(const Json& one, const Scope& scope) {
		const std::string called = text_at(one, "part");
		placed_.insert(called);
		const std::string name = text_at(at_or(set_.app, "swap", no_items()), called.c_str()).empty() ? called : text_at(set_.app["swap"], called.c_str());
		const auto found = set_.parts.find(name);
		if (found == set_.parts.end()) return say(scope.where, "無いパーツ " + name);
		const Json& part = found->second;
		out_.parts[name] = called;
		if (part.value("own", false) && !own_) say(scope.where, name + " は、own のシーンにだけ置ける");
		const Json& with = at_or(one, "with", no_items());
		const Json& props = at_or(part, "props", no_items());
		Scope inner{ .unit = &part, .where = "part " + name, .part = name };
		for (const auto& [key, each] : with.items()) {
			if (!props.contains(key)) say(scope.where, name + " が受けない値 " + key);
			//渡した所では見せたことにしない。パーツの中で見せた欄だけを数える
			const std::string spec = each.is_string() ? each.get<std::string>() : "";
			const bool whole = spec.size() > 2 && spec.front() == '{' && spec.find('}') == spec.size() - 1 && !spec.contains('|') && !spec.contains("??");
			if (whole) inner.props[key] = at(lapilli::text::js_trim(spec.substr(1, spec.size() - 2)), scope);
			else deep(each, scope);
		}
		for (const auto& [key, each] : props.items()) if (!each.contains("default") && !with.contains(key)) say(scope.where, name + " に渡す " + key + " が足りない");
		for (const auto& [event, how] : at_or(one, "on", no_items()).items()) {
			if (!at_or(part, "emits", no_items()).contains(event)) say(scope.where, name + " が出さない知らせ " + event);
			if (how.contains("go")) go(text_at(how, "go"), at_or(how, "with", no_items()), scope);
		}
		if (std::ranges::find(trail_, name) != trail_.end()) return say(scope.where, "パーツ " + name + " が自分の中に入っている");
		if (trail_.size() >= kMaxNest) return say(scope.where, "パーツの入れ子は 4 段まで");
		trail_.push_back(name);
		for (const auto& [key, read] : at_or(part, "reads", no_items()).items()) {
			const std::string op = text_at(read, "op");
			OperationUse& use = use_of(reads_, op, inner);
			for (const auto& [input, each] : at_or(read, "input", no_items()).items()) {
				give(use, input, each.is_string() ? each.get<std::string>() : lapilli::json::stringify(each), inner);
				deep(each, inner);
			}
			if (const Json& follow = at_or(read, "follow", no_items()); follow.contains("send")) give(use, text_at(follow, "send"), "前の答えの " + text_at(follow, "next"), inner);
			inner.reads[key] = Source{ &use, operation(op), "" };
		}
		body(at_or(part, "body", no_items()), inner);
		trail_.pop_back();
	}
	void element(const Json& one, const Scope& scope) {
		const std::string type = text_at(one, "type");
		if (one.contains("when")) when(one["when"], scope);
		if (type == "part") return place(one, scope);
		if (type == "action") return act(one, scope, no_items());
		if (type == "form") {
			for (const Json& field : at_or(one, "fields", no_items())) {
				for (const char* name : { "label", "hint", "value" }) if (field.contains(name)) deep(field[name], scope);
				if (field.contains("when")) when(field["when"], scope);
				if (field.contains("optionsFrom")) options(field["optionsFrom"], scope);
			}
			if (one.contains("title")) deep(one["title"], scope);
			return act(at_or(one, "submit", no_items()), scope, at_or(one, "fields", no_items()));
		}
		if (type == "link") {
			deep(at_or(one, "label", no_items()), scope);
			if (one.contains("go")) go(text_at(one, "go"), at_or(one, "with", no_items()), scope);
			for (const char* name : { "with", "to", "screen" }) if (one.contains(name)) deep(one[name], scope);
			if (one.contains("screen")) link({ .to = text_at(one, "screen") });
			if (one.contains("emit")) deep(at_or(one["emit"], "with", no_items()), scope);
			return;
		}
		if (type == "list" || type == "table" || type == "steps") {
			for (const Scope& row : rows(at_or(one, "from", no_items()), scope)) {
				for (const char* name : { "title", "badges", "lines", "columns" }) if (one.contains(name)) deep(one[name], row);
				if (type == "steps") deep(at_or(one, "label", no_items()), row);
				if (one.contains("where")) when(one["where"], row);
				if (one.contains("key")) use(at(text_at(one, "key"), row), row);
				for (const Json& sort : at_or(one, "sort", no_items())) use(at(text_at(sort, "by"), row), row);
				if (one.contains("group")) {
					deep(at_or(one["group"], "by", no_items()), row);
					group_title(at_or(one["group"], "title", no_items()), row);
				}
				if (one.contains("body")) body(one["body"], row);
			}
			for (const char* name : { "empty", "at" }) if (one.contains(name)) deep(one[name], scope);
			return;
		}
		if (type == "filter") {
			if (one.contains("optionsFrom")) options(one["optionsFrom"], scope);
			if (one.contains("emit")) deep(at_or(one["emit"], "with", no_items()), scope);
			return deep(at_or(one, "label", no_items()), scope);
		}
		if (type == "section" || type == "grid" || type == "row" || type == "fold") {
			if (one.contains("title")) deep(one["title"], scope);
			return body(at_or(one, "body", no_items()), scope);
		}
		if (type == "text" || type == "stat" || type == "detail" || type == "custom") {
			for (const char* name : { "value", "label", "tone", "rows", "with" }) if (one.contains(name)) deep(one[name], scope);
			return;
		}
		say(scope.where, "知らない要素 " + type);
	}
	//{group} と {size} は、レンダラが足す値
	void group_title(const Json& title, const Scope& row) {
		if (!title.is_string()) return deep(title, row);
		std::string text = title.get<std::string>();
		for (const char* made : { "{group", "{size" }) {
			for (std::size_t open = text.find(made); open != std::string::npos; open = text.find(made)) {
				const std::size_t close = text.find('}', open);
				if (close == std::string::npos) break;
				text.erase(open, close - open + 1);
			}
		}
		words(text, row);
	}
	void body(const Json& list, const Scope& scope) {
		if (!list.is_array()) return;
		for (const Json& one : list) if (one.is_object()) element(one, scope);
	}

	const Declared& set_;
	SceneReport& out_;
	bool own_ = false;
	std::map<std::string, OperationUse> reads_;
	std::map<std::string, OperationUse> acts_;
	std::set<std::string> placed_;	//差し替える前の名前
	std::vector<std::string> trail_;	//いま中にいるパーツ
};

}

std::string SceneReport::works(const Declared& set) const {
	std::size_t all = 0, planned = 0;
	for (const auto* uses : { &reads, &acts }) {
		for (const OperationUse& use : *uses) {
			const auto it = set.operations.find(use.op);
			++all;
			if (it == set.operations.end() || it->second.planned) ++planned;
		}
	}
	return all == 0 ? "still" : planned == 0 ? "all" : planned == all ? "none" : "some";
}

SceneReport inspect_scene(const Declared& set, const std::string& scene) {
	SceneReport out;
	const Json& declared = set.scenes.at(scene);
	out.name = scene;
	out.title = text_at(declared, "title");
	Inspector(set, out).run(declared);
	return out;
}

std::vector<SpecLink> specs_of(const Snapshot& snapshot, const SceneReport& scene) {
	std::set<std::string> names = { "#" + scene.name };
	for (const auto* uses : { &scene.reads, &scene.acts }) for (const OperationUse& use : *uses) names.insert(use.op);
	std::vector<SpecLink> out;
	for (const SpecDocument& spec : snapshot.specs) {
		SpecLink link{ .spec = &spec };
		std::ranges::set_intersection(names, spec.terms, std::back_inserter(link.terms));
		if (spec.scenes.contains(scene.name)) link.how = "named";
		else if (!link.terms.empty()) link.how = "mentioned";
		else continue;
		out.push_back(std::move(link));
	}
	std::ranges::stable_sort(out, [](const SpecLink& a, const SpecLink& b) {
		if (a.how != b.how) return a.how == "named";
		return a.terms.size() > b.terms.size();
	});
	return out;
}

Json drawing_of(const Declared& set, const SceneReport& scene) {
	Json app = set.app;
	app["scenes"] = Json::array({ scene.name });
	Json declarations = Json::array();
	std::set<std::string> tables = { "errors" };
	for (const auto& [name, called] : scene.parts) {
		const Json& part = set.parts.at(name);
		for (const auto& [table, each] : at_or(part, "words", no_items()).items()) tables.insert(table);
		declarations.push_back(part);
	}
	const auto keep = [&](const char* key, const auto& wanted) {
		if (!app.contains(key) || !app[key].is_object()) return;
		Json kept = Json::object();
		for (const auto& [name, each] : app[key].items()) if (wanted(name, each)) kept[name] = each;
		app[key] = std::move(kept);
	};
	keep("words", [&](const std::string& name, const Json&) { return tables.contains(name); });
	keep("swap", [&](const std::string&, const Json& to) { return to.is_string() && scene.parts.contains(to.template get<std::string>()); });
	declarations.push_back(set.scenes.at(scene.name));
	for (const SceneLink& link : scene.links) {
		const auto target = link.scene && link.to != scene.name ? set.scenes.find(link.to) : set.scenes.end();
		if (target == set.scenes.end()) continue;
		Json stub = target->second;
		stub.erase("needs");
		stub.erase("about");
		stub["body"] = Json::array();
		declarations.push_back(std::move(stub));
	}
	declarations.insert(declarations.begin(), std::move(app));

	Json operations = Json::object(), shapes = Json::object(), planned = Json::array();
	for (const auto* uses : { &scene.reads, &scene.acts }) {
		for (const OperationUse& use : *uses) {
			const auto it = set.operations.find(use.op);
			if (it == set.operations.end()) continue;
			operations[use.op] = Json{ { "level", it->second.level }, { "about", it->second.about }, { "input", it->second.input } };
			if (it->second.output) shapes[use.op] = *it->second.output;
			if (it->second.planned) planned.push_back(use.op);
		}
	}
	return Json{ { "declarations", std::move(declarations) },
		{ "operations", Json{ { "format", "ludiars-ui/1" }, { "kind", "operations" }, { "name", set.service() }, { "contract", text_at(set.app, "contract") }, { "operations", std::move(operations) } } },
		{ "shapes", std::move(shapes) }, { "planned", std::move(planned) } };
}

}
