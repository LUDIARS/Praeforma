// Domain: native-server
#pragma once
//このプロセスが名乗る版 (server/src/service-version.ts と同じ優先順)
//  EXCUBITOR_SERVICE_VERSION → PRAEFORMA_SERVICE_VERSION → npm_package_version → server/package.json → 0.0.0+unversioned
#include <filesystem>
#include <optional>
#include <string>

#include "pf/config.hpp"

namespace pf {

inline constexpr const char* unknown_version = "0.0.0+unversioned";

std::string resolve_service_version(const EnvLookup& env, const std::optional<std::filesystem::path>& repo_root);

}
