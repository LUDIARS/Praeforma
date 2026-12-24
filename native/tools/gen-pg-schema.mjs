// native/src/pf/db/schema.cpp を Drizzle の Postgres スキーマ (server/src/db/schema/*.ts) から作る。
//   node --import tsx native/tools/gen-pg-schema.mjs > native/src/pf/db/schema.cpp
// 列の並び (= select() の結果オブジェクトのキー順) と型を Node 版と揃えるため、手で書かない。
// C++ が読む表を足すときは TABLES に足して作り直す。
delete process.env.PRAEFORMA_LOCAL_MODE; // 個人用 SQLite の方言に切り替わらないようにする
const { getTableConfig } = await import('drizzle-orm/pg-core');

const TABLES = [
  ['screen-flow', 'ccLinks', 'cc_links'],
  ['scene-editor', 'sceneDocuments', 'scene_documents'],
  ['project', 'projects', 'projects'],
  ['project', 'projectMembers', 'project_members'],
  ['domain', 'domains', 'domains'],
  ['object', 'objects', 'objects'],
  ['object', 'objectAttrs', 'object_attrs'],
  ['layout', 'layouts', 'layouts'],
  ['layout', 'layoutObjects', 'layout_objects'],
  ['layout', 'cameras', 'cameras'],
  ['screen-flow', 'transitions', 'transitions'],
  ['spec', 'specs', 'specs'],
  ['spec', 'specTargets', 'spec_targets'],
  ['spec', 'specAcceptance', 'spec_acceptance'],
  ['project-constraint', 'projectConstraints', 'project_constraints'],
  ['spec-fragment', 'specFragments', 'spec_fragments'],
  ['data-design', 'dataDesigns', 'data_designs'],
  ['project-visual', 'projectVisuals', 'project_visuals'],
  ['ux-design', 'uxScenarios', 'ux_scenarios'],
  ['ux-design', 'uxUseCases', 'ux_use_cases'],
  ['ux-design', 'uxCanvases', 'ux_canvases'],
  ['ux-design', 'uxAnalysisRuns', 'ux_analysis_runs'],
  ['ux-design', 'uxBoundaryProposals', 'ux_boundary_proposals'],
  ['ux-design', 'uxBoundaryDecisions', 'ux_boundary_decisions'],
  ['ux-design', 'uxEvidence', 'ux_evidence'],
  ['ux-design', 'uxImageAnalyses', 'ux_image_analyses'],
  ['feature-manual', 'featureManuals', 'feature_manuals'],
  ['acceptance', 'acceptanceRuns', 'acceptance_runs'],
  ['acceptance', 'acceptanceResults', 'acceptance_results'],
  ['spec-revision-task', 'specRevisionTasks', 'spec_revision_tasks'],
  ['spec-revision-task', 'specRevisionTaskImages', 'spec_revision_task_images'],
  ['concept-sheet', 'conceptSheets', 'concept_sheets'],
  ['concept-sheet', 'conceptSheetVersions', 'concept_sheet_versions'],
  ['code-graph', 'codeGraphNodes', 'code_graph_nodes'],
  ['code-graph', 'codeGraphEdges', 'code_graph_edges'],
  ['code-graph', 'codeGraphRuns', 'code_graph_runs'],
  ['screen-flow', 'specConversations', 'spec_conversations'],
  ['screen-flow', 'specMessages', 'spec_messages'],
  ['collab', 'editSessions', 'edit_sessions'],
  ['collab', 'editOps', 'edit_ops'],
  ['collab', 'auditLog', 'audit_log'],
  ['asset', 'assets', 'assets'],
  ['asset', 'objectAssets', 'object_assets'],
  ['feedback', 'objectFeedback', 'object_feedback'],
  ['feedback', 'feedbackComments', 'feedback_comments'],
  ['reference', 'references', 'external_references'],
];

const KIND = {
  PgText: 'text',
  PgInteger: 'integer',
  PgBigSerial53: 'bigint_number',
  PgBigInt53: 'bigint_number',
  PgReal: 'real',
  PgBoolean: 'boolean',
  PgJsonb: 'jsonb',
};

const out = [
  '// Domain: native-server',
  '// 生成物。native/tools/gen-pg-schema.mjs で server/src/db/schema/*.ts から作る (手で直さない)',
  '#include "pf/db/schema.hpp"',
  '',
  'namespace pf::db {',
  '',
  'namespace {',
  'using K = ColumnKind;',
  '}',
];
for (const [file, exportName, fn] of TABLES) {
  const mod = await import(`../../server/src/db/schema/${file}.ts`);
  const table = mod[exportName];
  const cfg = getTableConfig(table);
  const cols = Object.entries(table).filter(([, v]) => v && typeof v === 'object' && 'columnType' in v);
  const items = cols.map(([key, col]) => {
    let kind = KIND[col.columnType];
    if (col.columnType === 'PgTimestamp') {
      if (!col.withTimezone) throw new Error(`${cfg.name}.${col.name}: timestamp without time zone is not supported`);
      kind = 'timestamptz';
    }
    if (!kind) throw new Error(`${cfg.name}.${col.name}: unsupported column type ${col.columnType}`);
    return `\t\t{ "${key}", "${col.name}", K::${kind} },`;
  });
  out.push('', `const Table& ${fn}() {`, `\tstatic const Table t{ "${cfg.name}", {`, ...items, '\t} };', '\treturn t;', '}');
}
out.push('', '}', '');
process.stdout.write(out.join('\n'));
