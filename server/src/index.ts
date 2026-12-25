// Praeforma server entry — Hono + Drizzle + Cernere PASETO V4。
//
// Step 1 (server scaffold) スコープ:
//   - healthz
//   - /api/auth/me (= PASETO 検証 + 自分の identity 返却)
//   - DB 初期化 (失敗しても healthz は 200、 db: "down" 表示)
//
// Step 2 で routes/* (projects/domains/objects/layouts/specs CRUD) を追加する。

import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { repoPath } from './lib/runtime-paths.ts';
import { Hono } from 'hono';
import { makeSpecFragmentRouter } from './routes/spec-fragments.ts';
import { makeSpecVersionRouter } from './routes/spec-versions.ts';
import { makeSpecSprintRouter } from './routes/spec-sprints.ts';
import { makeRevisionTaskRouter } from './routes/revision-tasks.ts';
import { makeNotionSyncRouter } from './routes/notion-sync.ts';
import { makeUnitySceneSpecRouter } from './routes/unity-scene-specs.ts';
import { NotionSync, notionIntervalMs } from './lib/notion-sync.ts';
import { makeDomainProposalRouter } from './routes/domain-proposals.ts';
import { noStoreResponses } from './middleware/no-store.ts';
import { resolveServiceVersion } from './service-version.ts';
import { cors } from 'hono/cors';
import { HTTPException } from 'hono/http-exception';
import { serve, type ServerType } from '@hono/node-server';
import { attachCollab } from './ws/collab.ts';
import { nativeForward } from './middleware/native-forward.ts';
import { nativeOwnsBackground, parseNativeUrl, sceneWritesForwarded } from './lib/native-forward.ts';

import { loadConfig } from './config.ts';
import { initDb, initLocalDb, getDbState, isDbReachable, markDbUnavailable, watchDb } from './db/connection.ts';
import { startPaseto } from './auth/paseto.ts';
import { requireAuth, getIdentity, enableLocalAuth } from './middleware/require-auth.ts';
import { databaseRefusal } from './lib/db-errors.ts';
import { AppError } from './lib/errors.ts';
import { isAllowedLocalOrigin, requiresOriginHeader } from './lib/local-access.ts';
import { makeReferenceRouter } from './routes/references.ts';
import { makeReferenceContentRouter } from './routes/reference-content.ts';
import { makeFeedbackRouter } from './routes/feedback.ts';
import { makeProjectRouter } from './routes/projects.ts';
import { makeProjectUxGoalRouter } from './routes/project-ux-goal.ts';
import { makeDataDesignRouter } from './routes/data-design.ts';
import { makeDomainDefinitionsRouter } from './routes/domain-definitions.ts';
import { makeDomainRouter } from './routes/domains.ts';
import { makeObjectRouter } from './routes/objects.ts';
import { makeLayoutRouter } from './routes/layouts.ts';
import { makeSceneEditorRouter } from './routes/scene-editor.ts';
import { makeReviewOverlayRouter } from './routes/review-overlay.ts';
import { makeSpecRouter } from './routes/specs.ts';
import { makeAcceptanceRouter, makeAcceptanceSummaryRouter } from './routes/acceptance.ts';
import { makeAssetRouter } from './routes/assets.ts';
import { makeStudioRouter } from './routes/studio.ts';
import { makeTransitionRouter } from './routes/transitions.ts';
import { makeSceneMapRouter } from './routes/scene-map.ts';
import { makeProjectEventsRouter } from './routes/project-events.ts';
import { startManagementEvents } from './lib/management-events.ts';
import { makeExportRouter } from './routes/export.ts';
import { makeBranchSnapshotRouter } from './routes/branch-snapshot.ts';
import { makeConversationRouter } from './routes/conversations.ts';
import { makeAnatomiaRouter } from './routes/anatomia.ts';
import { makeCcRouter, syncAllCcLinks } from './routes/cc.ts';
import { makeWidgetRouter } from './routes/widgets.ts';
import { makeUxDesignRouter } from './routes/ux-design.ts';
import { makeManualRouter } from './routes/manuals.ts';
import { makeConceptSheetRouter } from './routes/concept-sheets.ts';
import { makeProjectConstraintRouter } from './routes/project-constraints.ts';
import { makeProjectVisualRouter } from './routes/project-visuals.ts';
import { makeConceptSheetWriter } from './lib/concept-sheet-writer.ts';
import { ConceptSheetJobs } from './lib/concept-sheet-jobs.ts';
import { ConceptSheetAutoUpdater } from './lib/concept-sheet-auto-update.ts';
import { findOutdatedAutoSheets, findProjectsWithOutdatedAutoSheets } from './lib/concept-sheet-auto-targets.ts';
import { makeAutoRegenerate } from './lib/concept-sheet-generation.ts';
import { resolveCodexBin, runAstra } from './lib/astra-cli.ts';
import { setClaudeModel } from './lib/llm.ts';

const config = loadConfig();
const notionSync = new NotionSync(new URL(config.publicUrl), process.env.PRAEFORMA_NOTION_TOKEN,
  notionIntervalMs(process.env.PRAEFORMA_NOTION_SYNC_INTERVAL_SECONDS));
setClaudeModel(config.claudeModel);

// DB 接続 (失敗しても起動継続)。 個人用モードの既定は SQLite、 PRAEFORMA_LOCAL_STORAGE=postgres と通常モードは Postgres。
const sqliteStorage = config.localMode && config.localStorage === 'sqlite';
const dbState = sqliteStorage
  ? await initLocalDb(config.localDbPath)
  : config.localMode && !process.env.PRAEFORMA_DATABASE_URL
    // 個人用モードで Postgres を選んだのに接続先が無いときは、既定の接続先へ黙って繋がない。
    ? markDbUnavailable('PRAEFORMA_DATABASE_URL is required when PRAEFORMA_LOCAL_STORAGE=postgres')
    : await initDb(config.databaseUrl);
if (!sqliteStorage) watchDb();

if (config.localMode) {
  // 仕様書レビュー用ローカルモード: Cernere を使わず固定の匿名ローカルユーザを注入。
  enableLocalAuth({
    userId: 'local-reviewer',
    role: 'owner',
    displayName: 'Local Reviewer',
    projectKey: null,
  });
  console.log(`[praeforma] LOCAL MODE (${config.localStorage} + no auth) — 個人用`);
} else {
  // Cernere PASETO 検証準備
  startPaseto({
    cernereBaseUrl: config.cernereBaseUrl,
    audience: config.publicUrl,
  });
}

const app = new Hono();
app.use('*', noStoreResponses);
app.use('*', async (c, next) => {
  if (config.localMode) {
    const origin = c.req.header('origin');
    if (origin) {
      if (!isAllowedLocalOrigin(origin, config.publicUrl, config.port, config.additionalAllowedOrigins)) {
        return c.json({ error: 'local_origin_rejected' }, 403);
      }
    } else if (requiresOriginHeader(c.req.method)) {
      // browser の cross-site form POST 等は Origin を付けずに届く。 認証が無い
      // ローカルモードでは、 これを通すと任意の web ページから書き換えられる。
      return c.json({ error: 'local_origin_required' }, 403);
    }
  }
  await next();
});

// ローカルモードは認証を持たないため、 loopback 束縛だけでは browser 経由の
// cross-origin 到達を防げない (任意の web ページが 127.0.0.1 を叩ける)。
// 同一オリジン配信のみを許可し、 それ以外の Origin は CORS ヘッダを返さない。
app.use(
  '*',
  cors({
    origin: (origin) => (config.localMode ? (isAllowedLocalOrigin(origin, config.publicUrl, config.port, config.additionalAllowedOrigins) ? origin : null) : '*'),
    allowMethods: ['GET', 'POST', 'PUT', 'PATCH', 'DELETE', 'OPTIONS'],
    allowHeaders: ['content-type', 'authorization'],
  }),
);

// C++ 移行中: 移したルートだけを praeforma-native へ転送する (spec/plan/native-migration.md)。
// C++ 版は個人用モード + Postgres だけを持つ。同じ Postgres を読む構成でだけ転送する (SQLite の Node と混ぜない)。
const nativeOrigin = parseNativeUrl(process.env.PRAEFORMA_NATIVE_URL);
const nativeForwarding = Boolean(nativeOrigin && config.localMode && !sqliteStorage);
if (nativeForwarding && nativeOrigin) {
  // 企画概要書の自動更新の予約は下で作る (転送した書き込みが成功したときに、要求の時点で呼ぶ)
  app.use('*', nativeForward(nativeOrigin, (projectId) => onMaterialChange(projectId)));
  console.log(`[praeforma] native forward: ${nativeOrigin}`);
} else if (nativeOrigin) {
  console.warn('[praeforma] PRAEFORMA_NATIVE_URL は個人用モード + PRAEFORMA_LOCAL_STORAGE=postgres でだけ使う。転送しない');
}

// AppError → JSON
app.onError((err, c) => {
  if (err instanceof AppError) {
    return c.json(err.toJSON(), err.status as 400 | 401 | 403 | 404 | 409 | 500);
  }
  // bodyLimit の既定は HTTPException(413)
  if (err instanceof HTTPException && err.status === 413) return c.json({ error: 'payload_too_large' }, 413);
  const refused = databaseRefusal(err);
  if (refused) {
    console.warn(`[refused by the database] ${c.req.path}: ${String(err)}`);
    return c.json(refused.toJSON(), refused.status as 400 | 409);
  }
  console.error('[unhandled]', err);
  return c.json({ error: 'internal_error' }, 500);
});

app.get('/api/health', (c) => {
  const s = getDbState();
  return c.json({
    ok: true,
    service: 'praeforma',
    // AIFormat RULE_SRE.md §2。 走っているプロセスが名乗る版。 これが無いと
    // 「ビルドしたが再起動していない」 を機械的に検出できない。
    version: resolveServiceVersion(),
    port: config.port,
    db: s.ok && isDbReachable() ? (sqliteStorage ? 'sqlite' : 'connected') : 'down',
    storage: sqliteStorage ? 'sqlite' : 'postgres',
    // 繋がらない理由は起動時のログに出す。認証なしの口なので、接続先を含みうる文言は返さない (RULE_SRE.md §2.1)
    localMode: config.localMode,
  });
});

app.get('/api/auth/me', requireAuth, (c) => {
  const id = getIdentity(c);
  return c.json({
    userId: id.userId,
    displayName: id.displayName,
    role: id.role,
    projectKey: id.projectKey,
  });
});

// Step 2: core 5 CRUD + Step 1.5 で追加した references / feedback
// Step 7: acceptance / Step 10: assets / Step 13: reference content
// Studio 最小サブセット (ローカル SQLite でも動く範囲)
// 企画概要書は Astra (Codex CLI) で設計する。CLI が無ければ生成時に 503 (別モデルへ切り替えない)。
// UX・制約・仕様・ビジュアルが変わったら、最後の変更から 10 分後に自動更新する (PF-CS-11)。人の作り直しと同じ枠で走る。
const codexBin = resolveCodexBin();
const conceptSheetWriter = makeConceptSheetWriter((request) => runAstra(codexBin, request));
const conceptSheetJobs = new ConceptSheetJobs();
const conceptSheetAutoUpdater = new ConceptSheetAutoUpdater({
  jobs: conceptSheetJobs, findTargets: findOutdatedAutoSheets, findOutdatedProjects: findProjectsWithOutdatedAutoSheets,
  regenerate: makeAutoRegenerate(conceptSheetWriter),
});
// C++ が自動更新を受け持つ構成では、Node 版は予約しない (同じシートを二重に作らない)
const conceptSheetAutoUpdateHere = !nativeOwnsBackground(nativeForwarding, 'concept-sheet-auto-update');
const onMaterialChange = conceptSheetAutoUpdateHere ? conceptSheetAutoUpdater.notifyChange : () => {};

app.route('/api/projects', makeProjectRouter());
app.route('/api/projects/:pid/ux-goal', makeProjectUxGoalRouter(onMaterialChange));
app.route('/api/projects/:pid/data-design', makeDataDesignRouter());
app.route('/api/projects/:pid/domains', makeDomainRouter());
app.route('/api/projects/:pid/objects', makeObjectRouter());
app.route('/api/projects/:pid/layouts', makeLayoutRouter());
app.route('/api/projects/:pid/review-overlay', makeReviewOverlayRouter());
app.route('/api/projects/:pid/layouts/:lid/scene-editor', makeSceneEditorRouter(config.claudeBin));
app.route('/api/projects/:pid/specs', makeSpecRouter(onMaterialChange));
app.route('/api/projects/:pid/spec-fragments', makeSpecFragmentRouter());
app.route('/api/projects/:pid/spec-versions', makeSpecVersionRouter(config.claudeBin));
app.route('/api/projects/:pid/spec-sprints', makeSpecSprintRouter());
// ライブレビューの仕様修正タスク (spec/feature/live-review.md)。転送する構成では C++ 版が応え (NATIVE_ROUTES)、
// ここは転送しない構成と C++ に繋がらないときの受け口。「シーンに反映」はシーンの書き込みを C++ へ転送している構成では断る (§6)
app.route('/api/projects/:pid/revision-tasks', makeRevisionTaskRouter({
  sceneWritesForwarded: () => sceneWritesForwarded(nativeForwarding),
}));
app.route('/api/projects/:pid/notion-sync', makeNotionSyncRouter(notionSync));
app.route('/api/projects/:pid/unity-scene-specs', makeUnitySceneSpecRouter());
app.route('/api/projects/:pid/manuals', makeManualRouter(config.claudeBin));
app.route('/api/projects/:pid/concept-sheets', makeConceptSheetRouter(conceptSheetWriter, conceptSheetJobs, {
  scheduledAt: (projectId) => conceptSheetAutoUpdater.scheduledAt(projectId),
  // C++ が自動更新を受け持つ構成では、C++ に繋がらず Node で答えたときも予約しない (二重に作らない)
  notifyChange: onMaterialChange,
}));
app.route('/api/projects/:pid/constraints', makeProjectConstraintRouter(onMaterialChange));
app.route('/api/projects/:pid/visuals', makeProjectVisualRouter(onMaterialChange));
app.route('/api/projects/:pid/assets', makeAssetRouter(config.publicUrl));
// 受入状態の要約はローカルモードでも載せる (run 0 件として返す、 spec/feature/acceptance-summary.md)
app.route('/api/projects/:pid/acceptance', makeAcceptanceSummaryRouter());
// 以下は SQLite サブセット外のテーブルを使うため、 SQLite 保存では載せない
if (!sqliteStorage) {
  app.route('/api/projects/:pid/references', makeReferenceRouter());
  app.route('/api/projects/:pid/references', makeReferenceContentRouter());
  app.route('/api/projects/:pid/feedback', makeFeedbackRouter());
  app.route('/api/projects/:pid/acceptance', makeAcceptanceRouter());
}
// 要件定義モード (Studio): LLM サジェスト + Anatomia 直接グラフ取得
app.route(
  '/api/projects/:pid/studio',
  makeStudioRouter({ baseUrl: config.anatomiaUrl, token: config.anatomiaToken }, config.claudeBin),
);

// Screen Flow: 遷移 / 書き出し / LLM トークエリア / Anatomia 突合 / Cc 接続 (spec/feature/screen-flow.md)
const anatomiaOpts = { anatomiaUrl: config.anatomiaUrl };
app.route('/api/projects/:pid/domain-proposals', makeDomainProposalRouter(config.claudeBin,anatomiaOpts));
app.route('/api/projects/:pid/domain-definitions', makeDomainDefinitionsRouter(anatomiaOpts));
const ccOpts = { ccUrl: config.ccUrl, ccToken: config.ccToken, ccTemplate: config.ccTemplate };
app.route('/api/projects/:pid/transitions', makeTransitionRouter());
// 遷移図 (シーン中心・読み取り専用) — spec/feature/scene-map.md
app.route('/api/projects/:pid/scene-map', makeSceneMapRouter());
// ダッシュボードの最近の出来事 — spec/feature/project-dashboard.md
app.route('/api/projects/:pid/events', makeProjectEventsRouter());
app.route('/api/projects/:pid/export', makeExportRouter());
// 各ブランチの .praeforma/ に置く写しの生成と比較 — spec/feature/branch-snapshot.md
app.route('/api/projects/:pid/branch-snapshot', makeBranchSnapshotRouter());
app.route('/api/projects/:pid/layouts/:lid/widgets', makeWidgetRouter());
app.route('/api/projects/:pid/conversations', makeConversationRouter(config.claudeBin, anatomiaOpts));
app.route('/api/projects/:pid/anatomia', makeAnatomiaRouter(anatomiaOpts));
app.route('/api/projects/:pid/cc', makeCcRouter(ccOpts, config.publicUrl));
app.route('/api/projects/:pid/ux-design', makeUxDesignRouter({
  claudeBin: config.claudeBin,
  anatomia: { baseUrl: config.anatomiaUrl, token: config.anatomiaToken },
}));
// Cc run 状態の取り込み (30s)。 未設定なら何もしない。
if (config.ccUrl && !nativeOwnsBackground(nativeForwarding, 'cc-sync')) {
  const CC_SYNC_MS = 30_000;
  setInterval(() => {
    syncAllCcLinks(ccOpts).catch((e) => console.warn(`[cc] sync tick failed: ${String(e)}`));
  }, CC_SYNC_MS).unref();
}

// ローカルモード: ビルド済 web/dist を同一オリジンで配信 (SPA フォールバック付き)。
if (config.localMode) {
  const webDist = repoPath('web', 'dist');
  const CT: Record<string, string> = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'text/javascript; charset=utf-8',
    '.css': 'text/css; charset=utf-8',
    '.json': 'application/json; charset=utf-8',
    '.svg': 'image/svg+xml',
    '.png': 'image/png',
    '.ico': 'image/x-icon',
    '.woff2': 'font/woff2',
  };
  app.get('/*', (c) => {
    const rel = c.req.path === '/' ? '/index.html' : c.req.path;
    const file = join(webDist, rel);
    if (!file.startsWith(webDist)) return c.text('forbidden', 403);
    const ext = rel.slice(rel.lastIndexOf('.'));
    try {
      return c.body(readFileSync(file), 200, { 'content-type': CT[ext] ?? 'application/octet-stream' });
    } catch {
      // SPA ルート (/projects/.. 等) は index.html を返す
      try {
        return c.html(readFileSync(join(webDist, 'index.html'), 'utf8'));
      } catch {
        return c.text('web/dist 未ビルド — `npm run build:web` を実行してください', 503);
      }
    }
  });
}

const stopManagementEvents = startManagementEvents();
const httpServer: ServerType = serve({ fetch: app.fetch, port: config.port, ...(config.localMode ? { hostname: '127.0.0.1' } : {}) }, (info) => {
  console.log(`[praeforma] listening on http://localhost:${info.port}`);
  console.log(`[praeforma] db: ${dbState.ok ? (sqliteStorage ? 'sqlite' : 'connected') : 'down'}`);
  if (!config.localMode) console.log(`[praeforma] cernere: ${config.cernereBaseUrl}`);
  if (config.localMode) console.log(`[praeforma] open http://localhost:${info.port}/`);
});
// 自動更新の予約はメモリだけに持つ。起動時に、自動更新 ON で古くなったシートを持つプロジェクトを予約し直す。
// サーバを閉じたら予約を解除する (タイマーは unref 済みで、終了を引き留めない)。
httpServer.on('close', () => conceptSheetAutoUpdater.stop());
httpServer.on('close', stopManagementEvents);
if (dbState.ok) {
  if (!nativeOwnsBackground(nativeForwarding, 'notion-sync')) httpServer.on('close', notionSync.start());
  if (conceptSheetAutoUpdateHere) {
    conceptSheetAutoUpdater.rescheduleOutdated()
      .catch((e) => console.warn(`[concept-sheet] auto-update reschedule failed: ${String(e)}`));
  }
}
// WS collab は非サブセットのテーブルを使うのでローカルでは起動しない
if (!config.localMode) {
  attachCollab(httpServer as unknown as import('node:http').Server);
}
