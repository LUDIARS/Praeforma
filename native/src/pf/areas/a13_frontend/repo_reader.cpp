// Domain: declared-frontend
#include "pf/areas/a13_frontend/repo_reader.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <list>
#include <mutex>
#include <stdexcept>

#include "lapilli/fs.hpp"
#include "lapilli/process.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a13_frontend/shapes.hpp"
#include "pf/runtime/runtime.hpp"

namespace pf::frontend {

namespace {

constexpr std::size_t kMaxOutput = 64 * 1024 * 1024;
constexpr std::size_t kMaxFileBytes = 2 * 1024 * 1024;
constexpr std::size_t kMaxFiles = 6000;
constexpr std::size_t kMaxSnapshots = 24;
constexpr std::size_t kMaxListings = 400;
constexpr std::size_t kSummaryLength = 160;
constexpr const char* kFormat = "ludiars-ui/1";

//見本と試験の宣言は、サービスの画面ではない
constexpr std::array<std::string_view, 10> kNotScreens = { "examples", "example", "tests", "test", "fixtures", "node_modules", "dist", "build", "vendor", "third_party" };

std::string folder_of(std::string_view path) {
	const std::size_t cut = path.rfind('/');
	return cut == std::string_view::npos ? "" : std::string(path.substr(0, cut));
}
std::string file_of(std::string_view path) {
	const std::size_t cut = path.rfind('/');
	return std::string(cut == std::string_view::npos ? path : path.substr(cut + 1));
}
std::string inside(const std::string& folder, const std::string& name) { return folder.empty() ? name : folder + "/" + name; }

bool skipped(std::string_view path) {
	const auto parts = lapilli::text::split(path, '/');
	return std::ranges::any_of(parts, [](const std::string& part) { return std::ranges::find(kNotScreens, part) != kNotScreens.end(); });
}

std::string text_at(const Json& one, const char* name) {
	const auto it = one.find(name);
	return it == one.end() || !it->is_string() ? std::string() : it->get<std::string>();
}

std::optional<Json> read_json(const Files& files, const std::string& path, std::vector<std::string>& problems) {
	std::string why;
	auto parsed = lapilli::json::try_parse(files.at(path), {}, &why);
	if (!parsed) problems.push_back(path + ": JSON として読めない (" + why + ")");
	else if (!parsed->is_object()) problems.push_back(path + ": 宣言は { } で書く");
	return parsed && parsed->is_object() ? parsed : std::nullopt;
}

//folder の直下の物だけ
std::vector<std::string> directly_in(const Files& files, const std::string& folder) {
	std::vector<std::string> out;
	const std::string head = folder.empty() ? "" : folder + "/";
	for (auto it = files.lower_bound(head); it != files.end() && it->first.starts_with(head); ++it) {
		if (it->first.find('/', head.size()) == std::string::npos) out.push_back(it->first);
	}
	return out;
}

void add_operations(Declared& set, const Json& listed, bool planned) {
	const auto operations = listed.find("operations");
	if (operations == listed.end() || !operations->is_object()) return;
	set.has_operations = true;
	for (const auto& [name, one] : operations->items()) {
		if (!one.is_object()) continue;
		auto [place, fresh] = set.operations.try_emplace(name);
		if (!fresh && planned) continue;	//口ができた物が勝つ
		Operation& made = place->second;
		made.level = text_at(one, "level");
		made.about = text_at(one, "about");
		if (one.contains("input")) made.input = one["input"];
		if (one.contains("output")) made.output = one["output"];
		made.planned = planned;
	}
}

//ui/interface/answers と planned の、短い書き方の形
void add_shapes(Declared& set, const Files& files, const std::string& folder, bool planned) {
	for (const std::string& path : directly_in(files, folder)) {
		if (!path.ends_with(".json")) continue;
		const auto group = read_json(files, path, set.problems);
		if (!group) continue;
		for (const auto& [name, one] : group->items()) {
			if (!one.is_object()) continue;
			auto found = set.operations.find(name);
			if (found == set.operations.end()) {
				if (!planned) {
					set.problems.push_back(path + ": 操作の一覧に無い " + name);
					continue;
				}
				found = set.operations.try_emplace(name).first;
				found->second.planned = true;
			}
			Operation& made = found->second;
			try {
				if (planned && made.planned) {
					made.level = text_at(one, "level");
					made.about = text_at(one, "about");
					made.why = text_at(one, "why");
					made.route = text_at(one, "route");
					made.input = expand_input(one.value("input", Json::object()), name);
				}
				if (one.contains("output")) made.output = expand_shape(one["output"], name);
			} catch (const std::invalid_argument& e) {
				set.problems.push_back(path + " " + e.what());
			}
		}
	}
}

Declared assemble_one(const Files& files, const std::string& app_path) {
	Declared set;
	set.app_path = app_path;
	const std::string folder = folder_of(app_path), parent = folder_of(folder);
	if (auto app = read_json(files, app_path, set.problems)) set.app = std::move(*app);
	else set.app = Json::object();
	for (const std::string& path : directly_in(files, folder)) {
		const bool scene = path.ends_with(".scene.json"), part = path.ends_with(".part.json");
		if (!scene && !part) continue;
		auto one = read_json(files, path, set.problems);
		if (!one) continue;
		const std::string kind = scene ? "scene" : "part", name = text_at(*one, "name");
		if (file_of(path) != name + "." + kind + ".json" || text_at(*one, "kind") != kind) set.problems.push_back(path + ": ファイル名と、kind・name が合わない");
		if (text_at(*one, "format") != kFormat) set.problems.push_back(path + ": format が " + kFormat + " ではない");
		if (!one->contains("body") || !(*one)["body"].is_array()) {
			set.problems.push_back(path + ": body が無い");
			(*one)["body"] = Json::array();
		}
		set.files[kind + " " + name] = path;
		(scene ? set.scenes : set.parts)[name] = std::move(*one);
	}
	//操作の一覧は、宣言と同じ所か、隣の interface にある。口の無い物 (planned) は後から足す
	const std::vector<std::string> places = { folder, inside(folder, "interface"), inside(parent, "interface") };
	for (const bool planned : { false, true }) {
		for (const std::string& place : places) {
			for (const std::string& path : directly_in(files, place)) {
				if (!path.ends_with(planned ? ".planned.json" : ".operations.json")) continue;
				const auto listed = read_json(files, path, set.problems);
				if (!listed || text_at(*listed, "kind") != "operations" || text_at(*listed, "name") != set.service()) continue;
				if (text_at(*listed, "contract") != text_at(set.app, "contract")) set.problems.push_back(path + ": contract が、まとめと合わない");
				add_operations(set, *listed, planned);
			}
		}
	}
	if (!set.has_operations) set.problems.push_back("操作の一覧 " + set.service() + ".operations.json が見つからない");
	for (const std::string& place : { inside(folder, "interface"), inside(parent, "interface") }) {
		add_shapes(set, files, place + "/answers", false);
		add_shapes(set, files, place + "/planned", true);
	}
	return set;
}

bool is_term(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }

//`cards.list` と、`/ui#cards`・`#cards` の "#cards"
std::optional<std::string> term_of(std::string_view word) {
	if (word.size() > 120) return std::nullopt;
	if (const std::size_t mark = word.find('#'); mark != std::string_view::npos) {
		const std::string_view before = word.substr(0, mark);
		std::string_view name = word.substr(mark + 1);
		name = name.substr(0, name.find('?'));
		if (!(before.empty() || before.starts_with('/')) || name.empty() || !std::ranges::all_of(name, is_term)) return std::nullopt;
		return "#" + std::string(name);
	}
	const std::size_t dot = word.find('.');
	if (dot == 0 || dot == std::string_view::npos || word.ends_with('.') || !(word.front() >= 'a' && word.front() <= 'z')) return std::nullopt;
	if (!std::ranges::all_of(word, [](char c) { return is_term(c) || c == '.'; })) return std::nullopt;
	return std::string(word);
}

std::string unquoted(std::string value) {
	value = lapilli::text::js_trim(value);
	if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front()) value = value.substr(1, value.size() - 2);
	return value;
}

std::vector<std::string> inline_list(const std::string& value) {
	std::vector<std::string> out;
	std::string body = lapilli::text::js_trim(value);
	if (body.starts_with('[')) body.erase(0, 1);
	if (body.ends_with(']')) body.pop_back();
	for (const std::string& one : lapilli::text::split(body, ',')) if (std::string name = unquoted(one); !name.empty()) out.push_back(std::move(name));
	return out;
}

//標準出力。失敗したら std::runtime_error
std::string git(const std::filesystem::path& repo, std::vector<std::string> args, std::optional<std::string> input = std::nullopt) {
	lapilli::process::Spec spec;
	spec.argv = { "git", "-C", lapilli::fs::to_utf8(repo) };
	for (std::string& arg : args) spec.argv.push_back(std::move(arg));
	spec.env = { { "GIT_OPTIONAL_LOCKS", "0" }, { "GIT_NO_LAZY_FETCH", "1" } };
	spec.stdin_data = std::move(input);
	spec.timeout = std::chrono::seconds(30);
	spec.max_stdout = kMaxOutput;
	spec.stderr_tail_only = true;
	spec.max_stderr = 4096;
	auto result = lapilli::process::run(spec, stop_flag().get());
	if (!result.ok()) throw std::runtime_error("git_failed");
	return std::move(result.out);
}

bool is_commit(std::string_view s) {
	return s.size() >= 40 && s.size() <= 64 && std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

struct Blob {
	std::string path;
	std::string id;
	std::size_t size = 0;
};

//"100644 blob <id> <大きさ>\t<道>\0"。シンボリックリンク (120000) とサブモジュールは読まない
std::vector<Blob> read_tree(const std::filesystem::path& repo, const std::string& commit) {
	if (!is_commit(commit)) throw std::invalid_argument("invalid commit");
	std::vector<Blob> out;
	for (const std::string& line : lapilli::text::split(git(repo, { "ls-tree", "-r", "-l", "-z", "--full-tree", commit }), '\0')) {
		const std::size_t tab = line.find('\t');
		if (tab == std::string::npos || !line.starts_with("100")) continue;
		std::vector<std::string> head;
		for (std::string& word : lapilli::text::split(line.substr(0, tab), ' ')) if (!word.empty()) head.push_back(std::move(word));
		if (head.size() != 4 || head[1] != "blob") continue;
		Blob blob{ .path = line.substr(tab + 1), .id = head[2] };
		std::from_chars(head[3].data(), head[3].data() + head[3].size(), blob.size);
		out.push_back(std::move(blob));
	}
	return out;
}

Files read_blobs(const std::filesystem::path& repo, const std::vector<Blob>& blobs) {
	std::string ask;
	std::size_t total = 0;
	std::vector<const Blob*> asked;
	for (const Blob& blob : blobs) {
		if (blob.size > kMaxFileBytes || total + blob.size > kMaxOutput / 2 || asked.size() >= kMaxFiles) continue;
		total += blob.size;
		asked.push_back(&blob);
		ask += blob.id + "\n";
	}
	Files out;
	if (asked.empty()) return out;
	const std::string told = git(repo, { "cat-file", "--batch" }, ask);
	std::size_t at = 0;
	for (const Blob* blob : asked) {
		const std::size_t end = told.find('\n', at);
		if (end == std::string::npos || end + 1 + blob->size > told.size()) throw std::runtime_error("git_failed");
		out[blob->path] = lapilli::text::sanitize_utf8(told.substr(end + 1, blob->size));
		at = end + 1 + blob->size + 1;
	}
	return out;
}

//commit は中身で決まる名前なので、覚えた物が古くなることは無い。多くなったら、使っていない物から捨てる
//Thread-safety: thread-safe
template <class Value>
class Remembered {
public:
	explicit Remembered(std::size_t most) : most_(most) {}
	std::optional<Value> find(const std::string& key) {
		const std::lock_guard lock(mutex_);
		const auto it = std::ranges::find(items_, key, &std::pair<std::string, Value>::first);
		if (it == items_.end()) return std::nullopt;
		items_.splice(items_.begin(), items_, it);
		return items_.front().second;
	}
	void put(const std::string& key, Value value) {
		const std::lock_guard lock(mutex_);
		items_.emplace_front(key, std::move(value));
		if (items_.size() > most_) items_.pop_back();
	}

private:
	std::mutex mutex_;
	std::size_t most_;
	std::list<std::pair<std::string, Value>> items_;
};

}

std::string Declared::name() const { return text_at(app, "name"); }
std::string Declared::service() const { return text_at(app, "service"); }

bool is_app_file(std::string_view path) { return path.ends_with(".app.json") && !path.ends_with("/.app.json") && !skipped(path); }

bool is_declaration_file(std::string_view path) {
	if (skipped(path) || !path.ends_with(".json")) return false;
	for (const std::string_view tail : { ".app.json", ".scene.json", ".part.json", ".operations.json", ".planned.json" }) if (path.ends_with(tail)) return true;
	return path.find("interface/answers/") != std::string_view::npos || path.find("interface/planned/") != std::string_view::npos;
}

bool is_spec_file(std::string_view path) { return path.starts_with("spec/") && path.ends_with(".md"); }

std::vector<Declared> assemble(const Files& files) {
	std::vector<Declared> out;
	for (const auto& [path, text] : files) {
		if (!is_app_file(path)) continue;
		//同じ名前の終わりを持つ、宣言ではない JSON (tsconfig.app.json など)
		const auto parsed = lapilli::json::try_parse(text);
		if (!parsed && !text.contains(kFormat)) continue;
		if (parsed && (!parsed->is_object() || text_at(*parsed, "kind") != "app" || !text_at(*parsed, "format").starts_with("ludiars-ui/"))) continue;
		out.push_back(assemble_one(files, path));
	}
	return out;
}

SpecDocument read_spec(const std::string& path, std::string_view text) {
	SpecDocument out{ .path = path };
	const auto lines = lapilli::text::split(text, '\n');
	std::size_t from = 0;
	if (!lines.empty() && lapilli::text::js_trim(lines[0]) == "---") {
		std::string list;	//"- 名前" が続く項目
		for (from = 1; from < lines.size() && lapilli::text::js_trim(lines[from]) != "---"; ++from) {
			const std::string line = lapilli::text::js_trim(lines[from]);
			if (line.starts_with("- ")) {
				if (list == "scenes") out.scenes.insert(unquoted(line.substr(2)));
				continue;
			}
			const std::size_t colon = line.find(':');
			if (colon == std::string::npos) continue;
			const std::string key = line.substr(0, colon), value = lapilli::text::js_trim(line.substr(colon + 1));
			list = value.empty() ? key : "";
			if (key == "id") out.id = unquoted(value);
			else if (key == "title") out.title = unquoted(value);
			else if (key == "status") out.status = unquoted(value);
			else if (key == "scenes" && !value.empty()) for (std::string& name : inline_list(value)) out.scenes.insert(std::move(name));
		}
		if (from < lines.size()) ++from;
	}
	bool code = false;
	for (; from < lines.size(); ++from) {
		const std::string line = lapilli::text::js_trim(lines[from]);
		if (line.starts_with("```")) code = !code;
		if (code) continue;
		if (out.title.empty() && line.starts_with("# ")) out.title = line.substr(2);
		const bool prose = !line.empty() && std::string_view("#>|-*`<").find(line.front()) == std::string_view::npos;
		if (out.summary.empty() && prose) out.summary = lapilli::text::js_slice(line, 0, kSummaryLength);
		for (std::size_t open = line.find('`'); open != std::string::npos;) {
			const std::size_t close = line.find('`', open + 1);
			if (close == std::string::npos) break;
			if (auto term = term_of(std::string_view(line).substr(open + 1, close - open - 1))) out.terms.insert(std::move(*term));
			open = line.find('`', close + 1);
		}
	}
	if (out.title.empty()) out.title = file_of(path);
	return out;
}

std::vector<Ref> list_refs(const std::filesystem::path& repo) {
	std::vector<Ref> out;
	const std::string told = git(repo, { "for-each-ref", "--sort=-committerdate", "--count=200",
		"--format=%(refname)%09%(objectname)%09%(committerdate:unix)%09%(committerdate:iso-strict)%09%(contents:subject)", "refs/heads", "refs/remotes/origin" });
	for (const std::string& line : lapilli::text::split(lapilli::text::sanitize_utf8(told), '\n')) {
		const auto fields = lapilli::text::split(line, '\t');
		if (fields.size() < 5 || !is_commit(fields[1]) || fields[0] == "refs/remotes/origin/HEAD") continue;
		Ref ref{ .name = fields[0].substr(fields[0].starts_with("refs/heads/") ? 11 : 13), .commit = fields[1], .committed_at = fields[3], .subject = fields[4] };
		std::from_chars(fields[2].data(), fields[2].data() + fields[2].size(), ref.committed_sec);
		out.push_back(std::move(ref));
	}
	return out;
}

bool has_declarations(const std::filesystem::path& repo, const std::string& commit) {
	static Remembered<bool> known(kMaxListings);
	if (const auto found = known.find(commit)) return *found;
	const auto tree = read_tree(repo, commit);
	std::vector<Blob> apps;
	std::ranges::copy_if(tree, std::back_inserter(apps), [](const Blob& blob) { return is_app_file(blob.path); });
	const bool found = !apps.empty() && !assemble(read_blobs(repo, apps)).empty();
	known.put(commit, found);
	return found;
}

std::shared_ptr<const Snapshot> read_snapshot(const std::filesystem::path& repo, const std::string& commit) {
	static Remembered<std::shared_ptr<const Snapshot>> known(kMaxSnapshots);
	if (auto found = known.find(commit)) return *found;
	std::vector<Blob> wanted;
	for (Blob& blob : read_tree(repo, commit)) if (is_declaration_file(blob.path) || is_spec_file(blob.path)) wanted.push_back(std::move(blob));
	//仕様が多いリポで上限に当たっても、宣言は落とさない
	std::ranges::stable_partition(wanted, [](const Blob& blob) { return is_declaration_file(blob.path); });
	const Files files = read_blobs(repo, wanted);
	auto made = std::make_shared<Snapshot>();
	made->commit = commit;
	made->declared = assemble(files);
	for (const auto& [path, text] : files) if (is_spec_file(path)) made->specs.push_back(read_spec(path, text));
	known.put(commit, made);
	return made;
}

}
