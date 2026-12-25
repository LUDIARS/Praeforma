// LLM サジェスト — LUDIARS 規約により API は使わず claude CLI (`claude -p`) を spawn する。
//
// 注意 (memory): 長いプロンプトは stdin で渡す。 Windows では claude CLI が git-bash を
// 必要とする場合がある (PRAEFORMA_CLAUDE_BIN で wrapper を差せる)。 失敗時は無言 fallback
// せず明示エラー (= mock に落とさない)。

import { spawnOneShot as spawn, resolveModel } from '@ludiars/one-shot';
import { AppError } from './errors.ts';
import { REPO_ROOT } from './runtime-paths.ts';

const DEFAULT_TIMEOUT_MS = 120_000;
const MAX_STDOUT_BYTES = 1024 * 1024;

/**
 * `--model` を固定するためのプロセス全体設定 (memory: claude CLI を spawn する機能は
 * --model を固定する。 既定任せは上限切れの巻き添えで即 exit する)。 null も共有ライブラリの既定へ解決する。
 */
let pinnedModel: string | null = null;
export function setClaudeModel(model: string | null): void {
  pinnedModel = model;
}

export function getClaudeModel(env: NodeJS.ProcessEnv = process.env): string {
  return resolveModel(pinnedModel || 'sonnet', 'claude', env);
}

/**
 * どの用途でも同じ起動の形: 道具・コマンド・利用者の設定・MCP を使わせず、 会話を残さない。 作業フォルダはリポの根。
 * 用途ごとの引数は extra で足す。 C++ 版の routes/generation.cpp と同じ並びにする。
 */
export function claudeArgs(extra: readonly string[] = []): string[] {
  return ['-p', '--tools', '', '--disable-slash-commands', '--no-session-persistence', '--setting-sources', '',
    '--strict-mcp-config', '--mcp-config', '{"mcpServers":{}}', ...extra, '--model', getClaudeModel()];
}
export const CLAUDE_SPAWN = { shell: false, windowsHide: true, cwd: REPO_ROOT, stdio: ['pipe', 'pipe', 'pipe'] } satisfies Parameters<typeof spawn>[2];

/** 起動できなかった理由。 実行ファイルの場所を含む文は返さず、 種類 (ENOENT など) だけにする。 */
export function spawnFailure(error: unknown): { reason: string } {
  return { reason: (error as NodeJS.ErrnoException | null)?.code ?? 'unknown' };
}

/** claude CLI を non-interactive (`-p`) で叩き、 stdout を返す。 プロンプトは stdin 経由。 標準エラーは読み捨てる。 */
export function runClaude(
  claudeBin: string,
  prompt: string,
  timeoutMs = DEFAULT_TIMEOUT_MS,
): Promise<string> {
  return new Promise((resolve, reject) => {
    let child;
    try {
      child = spawn(claudeBin, claudeArgs(), CLAUDE_SPAWN);
    } catch (e) {
      reject(new AppError('llm_spawn_failed', 503, spawnFailure(e)));
      return;
    }
    let out = '';
    let bytes = 0;
    const timer = setTimeout(() => {
      child.kill('SIGKILL');
      reject(new AppError('llm_timeout', 504, { timeoutMs }));
    }, timeoutMs);

    child.stdout.setEncoding('utf8');
    child.stdout.on('data', (d: string) => {
      bytes += Buffer.byteLength(d, 'utf8');
      if (bytes <= MAX_STDOUT_BYTES) {
        out += d;
        return;
      }
      clearTimeout(timer);
      child.kill('SIGKILL');
      reject(new AppError('llm_output_too_large', 502));
    });
    child.stderr.on('data', () => {});
    child.on('error', (e) => {
      clearTimeout(timer);
      // ENOENT 等。 ここで mock に落とさない (無言 fallback 禁止)。
      reject(new AppError('llm_unavailable', 503, spawnFailure(e)));
    });
    child.on('close', (code) => {
      clearTimeout(timer);
      if (code !== 0) {
        reject(new AppError('llm_failed', 502, { code }));
        return;
      }
      resolve(out);
    });

    // 子が先に終了すると stdin に EPIPE が来る。 拾わないと unhandled 'error' で
    // サーバプロセスごと落ちる (終了コードは close ハンドラが拾う)。
    child.stdin.on('error', () => {});
    child.stdin.write(prompt);
    child.stdin.end();
  });
}

/** モデル出力から最初の JSON ブロック ({...} or [...]) を取り出して parse する。 */
export function extractJson<T>(text: string): T {
  const trimmed = text.trim();
  // ```json ... ``` フェンスを優先
  const fence = trimmed.match(/```(?:json)?\s*([\s\S]*?)```/);
  const body = fence?.[1] ?? trimmed;
  const start = body.search(/[[{]/);
  if (start < 0) throw new AppError('llm_no_json', 502, { excerpt: trimmed.slice(0, 500) });
  // 末尾の対応する括弧まで貪欲に取る
  const open = body[start];
  const close = open === '{' ? '}' : ']';
  const end = body.lastIndexOf(close);
  if (end <= start) throw new AppError('llm_no_json', 502, { excerpt: trimmed.slice(0, 500) });
  const slice = body.slice(start, end + 1);
  try {
    return JSON.parse(slice) as T;
  } catch (e) {
    throw new AppError('llm_bad_json', 502, { reason: String(e), excerpt: slice.slice(0, 500) });
  }
}

// ── サジェスト用 DTO ───────────────────────────────────────────────────────

export interface SuggestedAcceptance {
  text: string;
  level: 'manual' | 'assertion' | 'event';
  kind: 'positive' | 'negative';
  expression?: string | null;
}

export interface SuggestedRequirement {
  code?: string;
  title: string;
  description: string;
  priority: 'must' | 'should' | 'could' | 'wont';
  category: 'behavior' | 'appearance' | 'data' | 'interaction';
  preconditions: string[];
  postconditions: string[];
  acceptance: SuggestedAcceptance[];
}

export interface SuggestInput {
  projectName: string;
  targetKind: 'domain' | 'scene' | 'transition';
  targetName: string;
  targetDescription?: string;
  existingTitles?: string[];
  note?: string;
}

const PRIORITY = "must / should / could / wont (MoSCoW)";
const CATEGORY = "behavior / appearance / data / interaction";
const LEVEL = "manual (人が確認) / assertion (述語) / event (時間軸パターン)";

function suggestPrompt(input: SuggestInput): string {
  return [
    'あなたはゲーム/アプリ開発の要件定義アシスタントです。',
    `プロジェクト「${input.projectName}」の ${input.targetKind === 'domain' ? 'ドメイン' : input.targetKind === 'transition' ? '画面遷移' : 'シーン'}「${input.targetName}」に対する要件定義 (requirements) を提案してください。`,
    input.targetDescription ? `対象の概要: ${input.targetDescription}` : '',
    input.existingTitles?.length ? `既存の要件 (重複を避ける): ${input.existingTitles.join(' / ')}` : '',
    input.note ? `プランナーからの補足/今やりたいこと: ${input.note}` : '',
    '',
    '各要件には回帰テスト用の acceptance 条件も設計してください。',
    `priority は ${PRIORITY}、 category は ${CATEGORY}、 acceptance.level は ${LEVEL}、 acceptance.kind は positive/negative。`,
    '',
    '出力は次の JSON のみ (説明文・前置きなし):',
    '{"requirements":[{"title":"...","description":"...","priority":"should","category":"behavior","preconditions":["..."],"postconditions":["..."],"acceptance":[{"text":"...","level":"manual","kind":"positive"}]}]}',
    '日本語で、 3〜6 件程度。',
  ]
    .filter(Boolean)
    .join('\n');
}

export async function suggestRequirements(
  claudeBin: string,
  input: SuggestInput,
): Promise<{ requirements: SuggestedRequirement[] }> {
  const out = await runClaude(claudeBin, suggestPrompt(input));
  const parsed = extractJson<{ requirements?: SuggestedRequirement[] }>(out);
  return { requirements: normalizeRequirements(parsed.requirements ?? []) };
}

// ── 資料取り込み (ingest) ──────────────────────────────────────────────────

export interface IngestInput {
  projectName: string;
  /** 仕様書 / 画面遷移リスト / Anatomia 解析結果などの素テキスト。 */
  material: string;
  kind: 'spec-doc' | 'screen-list' | 'anatomia-result' | 'other';
}

export interface IngestProposalRequirement extends SuggestedRequirement {
  targetKind: 'domain' | 'scene' | 'transition';
  targetName: string;
}

export interface IngestProposal {
  domains: Array<{ name: string; description: string }>;
  scenes: Array<{ name: string; description: string }>;
  requirements: IngestProposalRequirement[];
}

function ingestPrompt(input: IngestInput): string {
  return [
    'あなたはゲーム/アプリ開発の要件定義アシスタントです。',
    `プロジェクト「${input.projectName}」のベーススペックを作るため、 以下の資料 (種別: ${input.kind}) を読み、`,
    'ドメイン (役割/領域) と シーン (画面/場面) を抽出し、 それぞれの初期要件を提案してください。',
    '',
    '--- 資料ここから ---',
    input.material.slice(0, 24_000),
    '--- 資料ここまで ---',
    '',
    `requirements[].priority は ${PRIORITY}、 category は ${CATEGORY}、 acceptance.level は ${LEVEL}。`,
    '出力は次の JSON のみ (説明文なし):',
    '{"domains":[{"name":"...","description":"..."}],"scenes":[{"name":"...","description":"..."}],"requirements":[{"targetKind":"domain","targetName":"...","title":"...","description":"...","priority":"should","category":"behavior","preconditions":[],"postconditions":[],"acceptance":[{"text":"...","level":"manual","kind":"positive"}]}]}',
    '日本語で。',
  ].join('\n');
}

export async function ingestDocuments(
  claudeBin: string,
  input: IngestInput,
): Promise<IngestProposal> {
  const out = await runClaude(claudeBin, ingestPrompt(input));
  const parsed = extractJson<Partial<IngestProposal>>(out);
  const reqs = (parsed.requirements ?? []).map((r) => ({
    ...normalizeRequirement(r),
    targetKind: r.targetKind === 'scene' ? ('scene' as const) : ('domain' as const),
    targetName: String(r.targetName ?? ''),
  }));
  return {
    domains: (parsed.domains ?? []).map((d) => ({
      name: String(d.name ?? ''),
      description: String(d.description ?? ''),
    })),
    scenes: (parsed.scenes ?? []).map((s) => ({
      name: String(s.name ?? ''),
      description: String(s.description ?? ''),
    })),
    requirements: reqs,
  };
}

// ── 正規化 (モデル出力の型ゆれを吸収) ──────────────────────────────────────

const PRIORITIES = new Set(['must', 'should', 'could', 'wont']);
const CATEGORIES = new Set(['behavior', 'appearance', 'data', 'interaction']);
const LEVELS = new Set(['manual', 'assertion', 'event']);

function normalizeRequirement(r: Partial<SuggestedRequirement>): SuggestedRequirement {
  return {
    title: String(r.title ?? '(untitled)').slice(0, 200),
    description: String(r.description ?? ''),
    priority: PRIORITIES.has(r.priority as string) ? (r.priority as SuggestedRequirement['priority']) : 'should',
    category: CATEGORIES.has(r.category as string) ? (r.category as SuggestedRequirement['category']) : 'behavior',
    preconditions: Array.isArray(r.preconditions) ? r.preconditions.map(String) : [],
    postconditions: Array.isArray(r.postconditions) ? r.postconditions.map(String) : [],
    acceptance: Array.isArray(r.acceptance)
      ? r.acceptance.map((a) => ({
          text: String(a.text ?? ''),
          level: LEVELS.has(a.level as string) ? (a.level as SuggestedAcceptance['level']) : 'manual',
          kind: a.kind === 'negative' ? 'negative' : 'positive',
          expression: a.expression ?? null,
        }))
      : [],
  };
}

function normalizeRequirements(rs: Partial<SuggestedRequirement>[]): SuggestedRequirement[] {
  return rs.map(normalizeRequirement);
}

// ── トークエリア (会話) ────────────────────────────────────────────────────

/** 合成済みプロンプトで 1 往復。 JSON を取り出して返す (形の正規化は呼び側)。 */
export async function chatOnce(claudeBin: string, prompt: string): Promise<{ raw: unknown; text: string }> {
  const out = await runClaude(claudeBin, prompt);
  let raw: unknown = null;
  try {
    raw = extractJson<unknown>(out);
  } catch {
    raw = null; // JSON が無い応答は本文だけ使う (proposals 空)
  }
  return { raw, text: out.trim() };
}
