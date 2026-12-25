import type { Contract, Measurement, SpecTermIssue } from '../../../shared/spec-terms.ts';
// Praeforma backend REST client。 全リクエストに Bearer <PASETO> を付ける。
// vite が /api を backend に proxy するので origin は省略。

const TOKEN_KEY = 'praeforma.token';

export function getToken(): string | null {
  if (typeof location !== 'undefined' && location.hash.includes('token=')) {
    const m = location.hash.match(/token=([^&]+)/);
    if (m && m[1]) {
      const t = decodeURIComponent(m[1]);
      localStorage.setItem(TOKEN_KEY, t);
      history.replaceState(null, '', location.pathname + location.search);
      return t;
    }
  }
  return localStorage.getItem(TOKEN_KEY);
}

export function setToken(t: string): void {
  localStorage.setItem(TOKEN_KEY, t);
}

export function clearToken(): void {
  localStorage.removeItem(TOKEN_KEY);
}

export interface ApiError extends Error {
  status?: number;
  body?: unknown;
}

export async function req<T>(path: string, init: RequestInit = {}): Promise<T> {
  const token = getToken();
  const headers = new Headers(init.headers);
  headers.set('accept', 'application/json');
  if (init.body && !(init.body instanceof FormData) && !headers.has('content-type')) {
    headers.set('content-type', 'application/json');
  }
  if (token) headers.set('authorization', `Bearer ${token}`);
  const res = await fetch(path, { ...init, headers, cache: 'no-store' });
  if (!res.ok) {
    let body: unknown = null;
    try { body = await res.json(); } catch { /* ignore */ }
    const err = new Error(`HTTP ${res.status}`) as ApiError;
    err.status = res.status;
    err.body = body;
    throw err;
  }
  if (res.status === 204) return undefined as T;
  return (await res.json()) as T;
}

// ── types (server の DTO に対応) ──────────────────────────────────────────
// DB の行をそのまま返す口は camelCase。 送る本文と、 組み立てて返す口 (studio のグラフ、 anatomia の候補) は snake_case。

export interface MeResponse {
  userId: string;
  displayName: string | null;
  role: string;
  projectKey: string | null;
}

export interface Project {
  anatomiaRepo?: string | null;
  id: string;
  name: string;
  description: string | null;
  orgId: string;
  ownerUserId: string;
  platforms: string[];
  defaultLayoutId: string | null;
  createdAt: string;
  updatedAt: string;
  deletedAt: string | null;
  /** 最新の git コミット時刻 (リポジトリを見られないプロジェクトは null)。 */
  gitUpdatedAt?: string | null;
}

export interface ProjectMember {
  id: string;
  projectId: string;
  userId: string;
  role: 'owner' | 'planner' | 'designer' | 'programmer' | 'reviewer' | 'viewer';
  displayName: string | null;
  joinedAt: string;
}

export interface Domain {
  id: string;
  projectId: string;
  name: string;
  description: string | null;
  color: string;
  icon: string | null;
  parentId: string | null;
  maxCount: number | null;
  requiredAttrs: Array<{ name: string; type: string }>;
}

export interface PfObject {
  id: string;
  projectId: string;
  domainId: string;
  label: string;
  description: string | null;
  placeholderShape: string;
  placeholderColor: string;
  parentObjectId: string | null;
}

export interface Layout {
  id: string;
  projectId: string;
  name: string;
  description: string | null;
  kind: 'world-3d' | 'world-2d' | 'ui-2d';
  isDefault: boolean;
  /** Anatomia の解析シーン候補から登録したときの解析元シーン ID。手入力は null。 */
  anatomiaSceneId?: string | null;
}

/** Anatomia の解析シーンから作ったシーン登録候補 (GET /anatomia/scene-proposals)。 */
export interface SceneProposal {
  scene_id: string;
  label: string;
  kind: string;
  origin: string;
  suggested_kind: Layout['kind'];
  evidence: { path: string; start_line: number; end_line: number; detector: string; reason: string } | null;
  description: string | null;
  registered_layout_id: string | null;
}

export interface SceneProposalList {
  repo: string;
  stale: boolean;
  stale_reasons: string[];
  proposals: SceneProposal[];
}

export interface LayoutObject {
  id: string;
  layoutId: string;
  objectId: string;
  position: number[];
  rotation: number[];
  scale: number[];
  parentLayoutObjectId: string | null;
  lockTransform: boolean;
  ordinal: number;
}

export interface Spec {
  id: string;
  projectId: string;
  code: string;
  title: string;
  description: string | null;
  priority: 'must' | 'should' | 'could' | 'wont';
  category: string;
  preconditions: string[];
  postconditions: string[];
  /** 数値計測。古いサーバでは欠けることがある。 */
  measurements?: Measurement[];
  /** 契約 (条件と報酬)。 */
  contracts?: Contract[];
  status: 'draft' | 'review' | 'approved' | 'obsolete';
  version: number;
}

export interface Reference {
  id: string;
  projectId: string;
  targetKind: string;
  targetId: string;
  kind: string;
  url: string;
  title: string;
  description: string | null;
  displayMode: 'link' | 'webview' | 'markdown';
  ordinal: number;
}

export interface Feedback {
  id: string;
  projectId: string;
  layoutId: string | null;
  objectId: string | null;
  layoutObjectId: string | null;
  scenePath: string | null;
  worldPosition: number[] | null;
  screenPosition: number[] | null;
  title: string;
  body: string | null;
  priority: 'low' | 'medium' | 'high' | 'critical';
  category: string;
  state: 'open' | 'in-progress' | 'resolved' | 'wont-fix';
  labels: string[];
  createdBy: string;
  createdAt: string;
}

// ── studio (要件定義モード) types ──────────────────────────────────────────

export type UxTargetKind = 'domain' | 'scene';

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

export interface IngestProposal {
  domains: Array<{ name: string; description: string }>;
  scenes: Array<{ name: string; description: string }>;
  requirements: Array<SuggestedRequirement & { targetKind: UxTargetKind; targetName: string }>;
}

export interface GraphNode {
  id: string;
  project_id: string;
  target_kind: 'domain' | 'layout';
  target_id: string;
  node_key: string;
  label: string;
  node_type: 'symbol' | 'file' | 'domain' | 'spec' | 'external';
  anatomia_ref: Record<string, unknown>;
  source: 'anatomia' | 'manual';
  status: 'linked' | 'candidate' | 'dismissed';
  meta: Record<string, unknown>;
}

export interface GraphEdge {
  id: string;
  from_node: string;
  to_node: string;
  relation: 'calls' | 'depends' | 'implements' | 'related';
  source: 'anatomia' | 'manual';
}

export interface GraphRun {
  id: string;
  status: 'ok' | 'error' | 'musa_unconfigured';
  query: string;
  node_count: number;
  edge_count: number;
  summary: string | null;
  created_at: string;
}

// ── endpoints ─────────────────────────────────────────────────────────────

/** 一覧 API のページを最後までたどる。 */
async function listAll<T>(path: string): Promise<{ items: T[] }> {
  const items: T[] = [];
  for (;;) {
    const page = await req<{ items: T[]; total: number }>(`${path}?limit=200&offset=${items.length}`);
    items.push(...page.items);
    if (!page.items.length || items.length >= page.total) return { items };
  }
}

export const api = {
  me: () => req<MeResponse>('/api/auth/me'),

  // projects
  /** 見られる全プロジェクト。 */
  listProjects: () => listAll<Project>('/api/projects'),
  listProjectIndex: (filters: { query: string; team: string }, offset: number, signal?: AbortSignal) =>
    req<{ items: Project[]; total: number; teams: string[] }>(`/api/projects?${new URLSearchParams({ q: filters.query, team: filters.team, offset: String(offset), limit: '50' })}`, { signal }),
  getProject: (pid: string) => req<{ project: Project }>(`/api/projects/${pid}`),
  createProject: (body: { name: string; description?: string; org_id: string; platforms?: string[] }) =>
    req<{ project: Project }>('/api/projects', { method: 'POST', body: JSON.stringify(body) }),
  listMembers: (pid: string) => req<{ items: ProjectMember[] }>(`/api/projects/${pid}/members`),

  // domains
  listDomains: (pid: string) => req<{ items: Domain[] }>(`/api/projects/${pid}/domains`),
  createDomain: (pid: string, body: { name: string; description?: string; color?: string;
    parent_id?: string | null; definition?: { kind: 'core' | 'business'; value: string } }) =>
    req<{ domain: Domain }>(`/api/projects/${pid}/domains`, {
      method: 'POST',
      body: JSON.stringify(body),
    }),

  // objects
  listObjects: (pid: string) => listAll<PfObject>(`/api/projects/${pid}/objects`),
  createObject: (
    pid: string,
    body: {
      domain_id: string;
      label: string;
      description?: string;
      placeholder_shape?: string;
      placeholder_color?: string;
      parent_object_id?: string | null;
    },
  ) =>
    req<{ object: PfObject }>(`/api/projects/${pid}/objects`, { method: 'POST', body: JSON.stringify(body) }),

  // layouts
  listLayouts: (pid: string) => req<{ items: Layout[] }>(`/api/projects/${pid}/layouts`),
  getLayout: (pid: string, lid: string) =>
    req<{ layout: Layout; layout_objects: LayoutObject[]; cameras: unknown[] }>(
      `/api/projects/${pid}/layouts/${lid}`,
    ),
  createLayout: (pid: string, body: { name: string; description?: string; kind?: Layout['kind']; anatomia_scene_id?: string }) =>
    req<{ layout: Layout }>(`/api/projects/${pid}/layouts`, { method: 'POST', body: JSON.stringify(body) }),
  listSceneProposals: (pid: string) =>
    req<SceneProposalList>(`/api/projects/${pid}/anatomia/scene-proposals`),
  putLayoutObjects: (pid: string, lid: string, items: import('./placement-inputs.ts').PlacementInput[]) =>
    req<{ layout_objects: LayoutObject[] }>(`/api/projects/${pid}/layouts/${lid}/objects`, {
      method: 'PUT',
      body: JSON.stringify({ items }),
    }),

  // specs
  listSpecs: (pid: string) => listAll<Spec>(`/api/projects/${pid}/specs`),
  getSpec: (pid: string, sid: string) =>
    req<{ spec: Spec; targets: unknown[]; acceptance: unknown[]; term_issues: SpecTermIssue[] }>(`/api/projects/${pid}/specs/${sid}`),
  /** 楽観ロック付きの部分更新。prev_version が古ければ 409。 */
  updateSpec: (pid: string, sid: string, body: { prev_version: number; measurements?: Measurement[]; contracts?: Contract[] }) =>
    req<{ spec: Spec }>(`/api/projects/${pid}/specs/${sid}`, { method: 'PATCH', body: JSON.stringify(body) }),
  createSpec: (
    pid: string,
    body: {
      code: string;
      title: string;
      description?: string;
      priority?: Spec['priority'];
      category?: string;
      preconditions?: string[];
      postconditions?: string[];
      status?: Spec['status'];
      targets?: Array<{ kind: 'object' | 'domain' | 'project' | 'layout'; ref_id: string }>;
      acceptance?: Array<{ text: string; level?: string; kind?: string; expression?: string | null }>;
    },
  ) => req<{ spec: Spec }>(`/api/projects/${pid}/specs`, { method: 'POST', body: JSON.stringify(body) }),

  // studio (要件定義モード)
  studioIngest: (pid: string, body: { material: string; kind?: string }) =>
    req<{ proposal: IngestProposal }>(`/api/projects/${pid}/studio/ingest`, {
      method: 'POST',
      body: JSON.stringify(body),
    }),
  studioSuggest: (pid: string, body: { target_kind: UxTargetKind; target_id: string; note?: string }) =>
    req<{ requirements: SuggestedRequirement[] }>(`/api/projects/${pid}/studio/suggest`, {
      method: 'POST',
      body: JSON.stringify(body),
    }),
  studioAnatomiaLink: (
    pid: string,
    body: { target_kind: UxTargetKind; target_id: string; query?: string; repo?: string },
  ) =>
    req<{ run_id: string; summary: string | null; nodes: GraphNode[]; edges: GraphEdge[] }>(
      `/api/projects/${pid}/studio/anatomia-link`,
      { method: 'POST', body: JSON.stringify(body) },
    ),
  getGraph: (pid: string, targetKind: UxTargetKind, targetId: string) =>
    req<{ nodes: GraphNode[]; edges: GraphEdge[]; latest_run: GraphRun | null }>(
      `/api/projects/${pid}/studio/graph?target_kind=${encodeURIComponent(targetKind)}&target_id=${encodeURIComponent(targetId)}`,
    ),
  patchGraphNode: (
    pid: string,
    nid: string,
    body: { status?: GraphNode['status']; label?: string },
  ) =>
    req<{ node: GraphNode }>(`/api/projects/${pid}/studio/graph/nodes/${nid}`, {
      method: 'PATCH',
      body: JSON.stringify(body),
    }),
  createGraphNode: (
    pid: string,
    body: { target_kind: UxTargetKind; target_id: string; label: string; node_type?: string },
  ) =>
    req<{ node: GraphNode }>(`/api/projects/${pid}/studio/graph/nodes`, {
      method: 'POST',
      body: JSON.stringify(body),
    }),
  deleteGraphNode: (pid: string, nid: string) =>
    req<{ ok: boolean }>(`/api/projects/${pid}/studio/graph/nodes/${nid}`, { method: 'DELETE' }),

  // references
  listReferences: (pid: string, targetKind: string, targetId: string) =>
    req<{ items: Reference[] }>(
      `/api/projects/${pid}/references?target_kind=${encodeURIComponent(targetKind)}&target_id=${encodeURIComponent(targetId)}`,
    ),

  // feedback
  listFeedback: (pid: string, opts: { layout?: string; object?: string; layout_object?: string } = {}) => {
    const q = new URLSearchParams();
    if (opts.layout) q.set('layout', opts.layout);
    if (opts.object) q.set('object', opts.object);
    if (opts.layout_object) q.set('layout_object', opts.layout_object);
    return req<{ items: Feedback[] }>(`/api/projects/${pid}/feedback?${q.toString()}`);
  },
  createFeedback: (pid: string, body: { title: string; body?: string; priority?: Feedback['priority']; layout_id?: string; object_id?: string; layout_object_id?: string }) =>
    req<{ feedback: Feedback }>(`/api/projects/${pid}/feedback`, {
      method: 'POST',
      body: JSON.stringify(body),
    }),
};
