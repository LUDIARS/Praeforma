// Domain: management-events
#pragma once
//仕様書の「対象の節だけ」を切り出す (server/src/lib/export/spec-slice.ts、screen-flow.md §6.2)
#include <optional>
#include <string>

#include "lapilli/json.hpp"

namespace pf::management {

struct SpecSlice {
	std::string title;
	std::optional<std::string> anatomia_domain;
	std::string markdown;
};

//model は routes::load_export_model の結果。kind は spec / layout / transition。無い対象は空
std::optional<SpecSlice> slice_spec_for_target(const lapilli::Json& model, const std::string& kind, const std::string& id);

}
