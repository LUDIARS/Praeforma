// Domain: spec-authoring
#pragma once
//段3・4: 仕様の断片、スプリント、仕様の版と案の登録
#include <string>
#include <vector>

#include "lapilli/json.hpp"
#include "pf/db/pg.hpp"
#include "pf/http/app.hpp"
#include "pf/zod/zod.hpp"
#include "portus/http.hpp"

namespace pf::routes {

//reconstructionMaterial (lib/reconstruction-material.ts)。範囲を絞らなければ sprint_id・fragment_ids は nullptr
lapilli::Json load_reconstruction_material(db::Connection& db, const std::string& pid, const lapilli::Json* sprint_id = nullptr,
	const lapilli::Json* fragment_ids = nullptr);
//readSpecHead: { major, minor, patch, revision } (記録が無ければすべて 0)
lapilli::Json load_spec_head(db::Connection& db, const std::string& pid);
//案の形 (changes、deferred、rejected) と、資料との突き合わせ。合わなければ 400 invalid_reconstruction_*、unaccounted_reconstruction_fragment
const zod::Schema& reconstruction_plan_schema();
void check_reconstruction_plan(const lapilli::Json& material, const lapilli::Json& plan);
//未確定の案として保存し、保存した中身を返す。scope は外で作った案が指した断片 (無ければ nullptr)
lapilli::Json save_reconstruction(db::Connection& db, const std::string& pid, const lapilli::Json& material, const lapilli::Json& plan,
	const lapilli::Json* scope = nullptr);
std::vector<portus::RouteDef> fragment_core_routes(const http::AppContext& app);

}
