// Domain: native-server
#include "pf/cli/snapshot.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <map>
#include <set>
#include <stdexcept>

#include "lapilli/fs.hpp"
#include "lapilli/json.hpp"
#include "lapilli/text.hpp"
#include "pf/areas/a09_references/whatwg_url.hpp"
#include "pf/cli/cli.hpp"
#include "pf/json/js_parse.hpp"
#include "pf/net/outbound.hpp"

namespace pf::cli {

namespace stdfs = std::filesystem;
using branch_snapshot::SnapshotFile;
using lapilli::Json;

namespace {

constexpr std::size_t kMaxManifestBytes = 16 * 1024 * 1024;
constexpr std::size_t kMaxResponseBytes = 256 * 1024 * 1024;

//^[A-Za-z0-9_-]{1,64}$
bool is_project_id(const std::string& text) {
	return !text.empty() && text.size() <= 64 && std::all_of(text.begin(), text.end(), [](char c) {
		return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
	});
}

std::vector<SnapshotFile> parse_files(const std::string& body) {
	const auto value = json::js_parse_body(body);
	std::vector<SnapshotFile> out;
	bool ok = value && value->is_object() && value->contains("files") && value->at("files").is_array();
	if (ok) {
		for (const Json& file : value->at("files")) {
			ok = file.is_object() && file.contains("path") && file.at("path").is_string() && file.contains("content") && file.at("content").is_string();
			if (!ok) break;
			out.push_back({ file.at("path").get<std::string>(), file.at("content").get<std::string>() });
		}
	}
	if (!ok) throw std::runtime_error("unexpected response from Praeforma");
	return out;
}

//作業ツリーの外を指していないか、つないだ後のパスでも確かめる
stdfs::path inside(const stdfs::path& root, const std::string& relative) {
	const stdfs::path base = (root / branch_snapshot::snapshot_dir).lexically_normal();
	stdfs::path target = (root / lapilli::fs::from_utf8(relative)).lexically_normal();
	const auto [base_end, rest] = std::mismatch(base.begin(), base.end(), target.begin(), target.end());
	if (base_end != base.end() || rest == target.end()) throw std::runtime_error("refusing to touch " + relative);
	return target.make_preferred();
}

Json paths_json(const std::vector<std::string>& paths) {
	Json out = Json::array();
	for (const std::string& path : paths) out.push_back(path);
	return out;
}

}

SnapshotOptions parse_snapshot_args(const std::vector<std::string>& args) {
	std::map<std::string, std::string> values;
	for (std::size_t i = 0; i < args.size(); i += 2) {
		if (!args[i].starts_with("--") || i + 1 >= args.size() || args[i + 1].starts_with("--")) throw std::runtime_error("invalid argument: " + args[i]);
		values[args[i].substr(2)] = args[i + 1];
	}
	if (!is_project_id(values["project"])) throw std::runtime_error("--project <pid> is required");
	const auto url = references::parse_whatwg_url(values["url"]);
	if (!url || (url->protocol != "http:" && url->protocol != "https:") || !url->search.empty() || !url->hash.empty()) {
		throw std::runtime_error("--url <http(s) origin> is required");
	}
	const stdfs::path dir = values.contains("dir") ? stdfs::absolute(lapilli::fs::from_utf8(values["dir"])) : stdfs::current_path();
	return { values["project"], url->origin, dir.lexically_normal() };
}

bool is_snapshot_path(std::string_view path) {
	if (!path.starts_with(std::string(branch_snapshot::snapshot_dir) + "/")) return false;
	if (path.find_first_of(std::string_view("\\\0:", 3)) != std::string_view::npos) return false;
	const auto parts = lapilli::text::split(path, '/');
	return std::none_of(parts.begin(), parts.end(), [](const std::string& part) { return part.empty() || part == "." || part == ".."; });
}

SnapshotPlan plan_snapshot_write(std::vector<SnapshotFile> current, const std::string* previous_manifest) {
	std::set<std::string> next;
	for (const SnapshotFile& file : current) {
		if (!is_snapshot_path(file.path)) throw std::runtime_error("snapshot path outside " + std::string(branch_snapshot::snapshot_dir) + ": " + file.path);
		next.insert(file.path);
	}
	SnapshotPlan plan{ std::move(current), {} };
	if (const auto previous = branch_snapshot::parse_manifest(previous_manifest)) {
		for (const std::string& path : previous->files) {
			if (!next.contains(path) && path != branch_snapshot::snapshot_manifest && is_snapshot_path(path)) plan.remove.push_back(path);
		}
	}
	return plan;
}

int snapshot(const std::vector<std::string>& args, const EnvLookup& env) {
	try {
		const SnapshotOptions options = parse_snapshot_args(args);
		net::Request request;
		request.headers = { { "accept", "application/json" } };
		if (const auto token = env("PRAEFORMA_TOKEN"); token && !token->empty()) request.headers.push_back({ "authorization", "Bearer " + *token });
		request.timeout_ms = 30'000;
		request.deadline = net::Deadline::abort_signal;
		request.max_response_bytes = kMaxResponseBytes;
		const auto response = net::request(options.url + "/api/projects/" + net::encode_uri_component(options.project) + "/branch-snapshot", request);
		if (!response.ok()) throw std::runtime_error("Praeforma responded " + std::to_string(response.status));

		std::vector<SnapshotFile> files = parse_files(response.body);
		const auto previous = lapilli::fs::read_file(options.dir / lapilli::fs::from_utf8(branch_snapshot::snapshot_manifest), kMaxManifestBytes);
		const SnapshotPlan plan = plan_snapshot_write(std::move(files), previous.status == lapilli::fs::ReadStatus::ok ? &previous.bytes : nullptr);
		for (const std::string& path : plan.remove) {
			std::error_code ec;
			stdfs::remove(inside(options.dir, path), ec);
			if (ec) throw std::runtime_error("cannot remove " + path + ": " + ec.message());
		}
		std::vector<std::string> written;
		for (const SnapshotFile& file : plan.write) {
			lapilli::fs::write_file(inside(options.dir, file.path), file.content);
			written.push_back(file.path);
		}
		const Json report{ { "written", paths_json(written) }, { "removed", paths_json(plan.remove) } };
		std::printf("%s\n", lapilli::json::stringify(report).c_str());
		return 0;
	} catch (const std::exception& e) {
		std::fflush(stdout);
		std::fprintf(stderr, "pf-snapshot: %s\n", e.what());
		return 1;
	}
}

}
