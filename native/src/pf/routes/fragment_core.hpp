// Domain: spec-authoring
#pragma once
//段3・4: 仕様の断片、スプリント、仕様の版と案の登録
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"
#include "portus/http.hpp"

namespace pf::routes {

//reconstructionMaterial (lib/reconstruction-material.ts)。範囲を絞らなければ sprint_id・fragment_ids は nullptr
lapilli::Json load_reconstruction_material(db::Connection& db, const std::string& pid, const lapilli::Json* sprint_id = nullptr,
	const lapilli::Json* fragment_ids = nullptr);
//readSpecHead: { major, minor, patch, revision } (記録が無ければすべて 0)
lapilli::Json load_spec_head(db::Connection& db, const std::string& pid);
std::vector<portus::RouteDef> fragment_core_routes(const http::AppContext& app);

}
