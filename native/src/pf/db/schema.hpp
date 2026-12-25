// Domain: native-server
#pragma once
//Drizzle の Postgres スキーマ (server/src/db/schema/*.ts) のうち、native が読む表の列定義
//  列の並びは Drizzle の定義順 (select() の結果オブジェクトのキー順になる)。schema.cpp は生成物
//  (native/tools/gen-pg-schema.mjs)
#include <string>
#include <vector>

namespace pf::db {

//Drizzle の列の型。JSON への出し方が決まる
enum class ColumnKind {
	text,			//text()                      → 文字列 / null
	integer,		//integer()                   → parseInt した数値 / null
	bigint_number,	//bigserial / bigint mode number → Number(text) / null
	real,			//real()                      → parseFloat した数値 / null
	boolean,		//boolean()                   → true / false / null
	timestamptz,	//timestamp withTimezone      → new Date(text) を JSON にした ISO 文字列 / null
	jsonb,			//jsonb()                     → JSON.parse した値 (Drizzle は文字列ならもう一度 parse を試す) / null
};

struct Column {
	std::string key;	//JS のキー (camelCase)
	std::string name;	//SQL の列名
	ColumnKind kind;
};

struct Table {
	std::string name;
	std::vector<Column> columns;
};

const Table& scene_documents();
const Table& cc_links();
const Table& projects();
const Table& project_members();
const Table& domains();
const Table& objects();
const Table& object_attrs();
const Table& layouts();
const Table& layout_objects();
const Table& cameras();
const Table& transitions();
const Table& specs();
const Table& spec_targets();
const Table& spec_acceptance();
const Table& project_constraints();
const Table& spec_fragments();
const Table& data_designs();
const Table& project_visuals();
//画像の中身 (data_url、1 枚 4 MiB まで) を除いた列。一覧と、中身を使わない読み取り用
const Table& project_visual_meta();
const Table& ux_scenarios();
const Table& ux_use_cases();
const Table& ux_canvases();
const Table& ux_analysis_runs();
const Table& ux_boundary_proposals();
const Table& ux_boundary_decisions();
const Table& ux_evidence();
const Table& ux_image_analyses();
const Table& feature_manuals();
const Table& acceptance_runs();
const Table& acceptance_results();
const Table& spec_revision_tasks();
const Table& spec_revision_task_images();
const Table& concept_sheets();
const Table& concept_sheet_versions();
const Table& code_graph_nodes();
const Table& code_graph_edges();
const Table& code_graph_runs();
const Table& spec_conversations();
const Table& spec_messages();
const Table& edit_sessions();
const Table& edit_ops();
const Table& audit_log();
const Table& assets();
const Table& object_assets();
const Table& object_feedback();
const Table& feedback_comments();
const Table& external_references();

}
