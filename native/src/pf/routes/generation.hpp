#pragma once
#include "pf/http/app.hpp"
#include "lapilli/json.hpp"
#include <mutex>
#include <set>

namespace pf::routes::generation {
// One process-wide set per family. Only acquisition and release take the mutex.
struct Active {
	std::mutex mutex;
	std::set<std::string> projects;
};
class Guard {
	Active& active;
	std::string project;

  public:
	Guard(Active&, const std::string&, const char* error, size_t limit = SIZE_MAX);
	~Guard();
	Guard(const Guard&) = delete;
	Guard& operator=(const Guard&) = delete;
};
enum class Mode { parts, boundary, vision, manual, reconstruction };
std::string run(Mode mode, const std::string& input, const http::AppContext& app);
lapilli::Json extract(std::string_view raw);
std::string digest(std::string_view text);
struct Upload {
	std::optional<std::string> image, revision, runtime;
	std::string mime;
	bool runtime_file = false;
};
Upload multipart(const portus::RequestContext&);
lapilli::Json analyze(const http::AppContext&, const Upload&, const lapilli::Json& runtime = nullptr);
} // namespace pf::routes::generation
