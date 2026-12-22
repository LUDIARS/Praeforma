/**
 * Live review (spec/feature/live-review.md): the `pf-live-review/1` data contract, its limits and
 * zod validation, the revision task state machine, and the server-built title / fragment text.
 * Shared by the server and web/.
 */
import { z } from 'zod';

export const LIVE_REVIEW_SCHEMA = 'pf-live-review/1';
export const LIVE_REVIEW_SOURCE = 'live-review';

export const LIVE_REVIEW_LIMITS = {
  shots: 8,
  annotations: 64,
  coordMax: 10000,
  strokesPerAnnotation: 32,
  strokeLengthMin: 4,
  strokeLengthMax: 1024,
  strokesPerSubmission: 256,
  pointsPerSubmission: 16384,
  noteChars: 2000,
  targetTextChars: 512,
  targetAttrsBytes: 2048,
  imageBytes: 1024 * 1024,
  imagesBytesPerSubmission: 4 * 1024 * 1024,
  bodyBytes: 8 * 1024 * 1024,
  projectImageBytes: 500 * 1024 * 1024,
  fragmentChars: 20000,
  fragmentNoteChars: 300,
  assigneeChars: 128,
  resolutionNoteChars: 4000,
  externalRefChars: 256,
  hostUnitChars: 32,
} as const;

export const LIVE_REVIEW_ENGINES = ['ergo', 'web', 'unity', 'other'] as const;
export const LIVE_REVIEW_TARGET_KINDS = ['ui', 'actor', 'object', 'dom'] as const;
export const LIVE_REVIEW_IMAGE_TYPES = ['image/jpeg', 'image/png', 'image/webp'] as const;
export type LiveReviewImageType = typeof LIVE_REVIEW_IMAGE_TYPES[number];

const UUID_V4 = /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/i;
const BASE64 = /^[A-Za-z0-9+/]*={0,2}$/;
/** Control characters other than LF. */
const FORBIDDEN_CONTROL = /[\u0000-\u0009\u000B-\u001F\u007F]/;

/** Decoded byte length of a base64 string (no decoding). */
export function base64DecodedLength(value: string): number {
  const padding = value.endsWith('==') ? 2 : value.endsWith('=') ? 1 : 0;
  return Math.floor((value.length * 3) / 4) - padding;
}

const coord = z.number().int().min(0).max(LIVE_REVIEW_LIMITS.coordMax);
const localId = z.string().min(1).max(64);
const targetText = z.string().max(LIVE_REVIEW_LIMITS.targetTextChars);
const note = z.string().max(LIVE_REVIEW_LIMITS.noteChars)
  .refine((value) => !FORBIDDEN_CONTROL.test(value), { message: 'note_control_character' });

const rect = z.tuple([coord, coord, coord, coord]).refine(
  ([x, y, w, h]) => w > 0 && h > 0 && x + w <= LIVE_REVIEW_LIMITS.coordMax && y + h <= LIVE_REVIEW_LIMITS.coordMax,
  { message: 'rect_out_of_bounds' },
);

const stroke = z.array(coord).min(LIVE_REVIEW_LIMITS.strokeLengthMin).max(LIVE_REVIEW_LIMITS.strokeLengthMax)
  .refine((points) => points.length % 2 === 0, { message: 'stroke_odd_length' });

const target = z.object({
  kind: z.enum(LIVE_REVIEW_TARGET_KINDS),
  id: targetText.optional(),
  path: targetText.optional(),
  label: targetText.optional(),
  attrs: z.record(z.unknown()).optional().refine(
    (attrs) => attrs === undefined || new TextEncoder().encode(JSON.stringify(attrs)).length <= LIVE_REVIEW_LIMITS.targetAttrsBytes,
    { message: 'attrs_too_large' },
  ),
}).strict();

const image = z.object({
  contentType: z.enum(LIVE_REVIEW_IMAGE_TYPES),
  dataBase64: z.string().min(4).regex(BASE64).refine((value) => value.length % 4 === 0, { message: 'image_base64_length' })
    .refine((value) => base64DecodedLength(value) <= LIVE_REVIEW_LIMITS.imageBytes, { message: 'image_too_large' }),
}).strict();

const shot = z.object({
  id: localId,
  scene: z.object({
    layoutId: z.string().min(1).max(64).optional(),
    frameId: z.string().min(1).max(128).optional(),
    name: z.string().max(200).optional(),
  }).strict().optional(),
  viewport: z.object({
    width: z.number().int().min(1).max(32768),
    height: z.number().int().min(1).max(32768),
    scale: z.number().positive().max(16),
  }).strict(),
  frame: z.number().int().min(0).optional(),
  worldTime: z.number().finite().min(0).optional(),
  paused: z.boolean().optional(),
  image: image.optional(),
}).strict();

const selectAnnotation = z.object({
  id: localId, shotId: localId, kind: z.literal('select'), note, rect, target: target.optional(),
}).strict();
const penAnnotation = z.object({
  id: localId, shotId: localId, kind: z.literal('pen'), note,
  strokes: z.array(stroke).min(1).max(LIVE_REVIEW_LIMITS.strokesPerAnnotation),
}).strict();
const hostRect = z.tuple([z.number().finite(), z.number().finite(), z.number().finite(), z.number().finite()]);
/**
 * Layout (§17.3): `rect` is the bounds just before the part was first moved, `toRect` where it was moved to.
 * `host` carries the same before/after in the app's own coordinates. rect ≠ toRect and one per target.id are
 * checked on the whole submission (discriminated unions need plain objects).
 */
const layoutAnnotation = z.object({
  id: localId, shotId: localId, kind: z.literal('layout'), note, target, rect, toRect: rect,
  host: z.object({
    unit: z.string().min(1).max(LIVE_REVIEW_LIMITS.hostUnitChars), from: hostRect, to: hostRect,
  }).strict().optional(),
}).strict();
const annotation = z.discriminatedUnion('kind', [selectAnnotation, penAnnotation, layoutAnnotation]);

export const LIVE_REVIEW_ANNOTATION_KINDS = ['select', 'pen', 'layout'] as const;
export const LIVE_REVIEW_KIND_LABELS: Record<typeof LIVE_REVIEW_ANNOTATION_KINDS[number], string> = {
  select: '選択', pen: '赤ペン', layout: '配置',
};
/** Label of an annotation kind; kinds this build does not know are shown as 「その他」 (notes only). */
export const annotationKindLabel = (kind: string): string =>
  (LIVE_REVIEW_KIND_LABELS as Record<string, string>)[kind] ?? 'その他';

const sameRect = (a: readonly number[], b: readonly number[]): boolean => a.every((value, index) => value === b[index]);

export const liveReviewSubmissionSchema = z.object({
  schema: z.literal(LIVE_REVIEW_SCHEMA),
  clientSubmissionId: z.string().regex(UUID_V4),
  createdAt: z.string().datetime({ offset: true }),
  app: z.object({
    name: z.string().trim().min(1).max(128),
    build: z.string().max(128).optional(),
    platform: z.string().regex(/^[a-z0-9._-]{1,32}$/),
    engine: z.enum(LIVE_REVIEW_ENGINES),
  }).strict(),
  shots: z.array(shot).min(1).max(LIVE_REVIEW_LIMITS.shots),
  annotations: z.array(annotation).min(1).max(LIVE_REVIEW_LIMITS.annotations),
}).strict().superRefine((value, context) => {
  const shotIds = new Set<string>();
  value.shots.forEach((item, index) => {
    if (shotIds.has(item.id)) context.addIssue({ code: 'custom', message: 'duplicate_shot_id', path: ['shots', index, 'id'] });
    shotIds.add(item.id);
  });
  const annotationIds = new Set<string>();
  let strokes = 0;
  let points = 0;
  const layoutTargets = new Set<string>();
  value.annotations.forEach((item, index) => {
    if (annotationIds.has(item.id)) context.addIssue({ code: 'custom', message: 'duplicate_annotation_id', path: ['annotations', index, 'id'] });
    annotationIds.add(item.id);
    if (!shotIds.has(item.shotId)) context.addIssue({ code: 'custom', message: 'unknown_shot_id', path: ['annotations', index, 'shotId'] });
    if (item.kind === 'pen') {
      strokes += item.strokes.length;
      points += item.strokes.reduce((sum, line) => sum + line.length / 2, 0);
    }
    if (item.kind === 'layout') {
      if (sameRect(item.rect, item.toRect)) context.addIssue({ code: 'custom', message: 'layout_not_moved', path: ['annotations', index, 'toRect'] });
      const targetId = item.target.id;
      if (targetId !== undefined) {
        if (layoutTargets.has(targetId)) context.addIssue({ code: 'custom', message: 'duplicate_layout_target', path: ['annotations', index, 'target', 'id'] });
        layoutTargets.add(targetId);
      }
    }
  });
  if (strokes > LIVE_REVIEW_LIMITS.strokesPerSubmission) context.addIssue({ code: 'custom', message: 'too_many_strokes', path: ['annotations'] });
  if (points > LIVE_REVIEW_LIMITS.pointsPerSubmission) context.addIssue({ code: 'custom', message: 'too_many_points', path: ['annotations'] });
  const imageBytes = value.shots.reduce((sum, item) => sum + (item.image ? base64DecodedLength(item.image.dataBase64) : 0), 0);
  if (imageBytes > LIVE_REVIEW_LIMITS.imagesBytesPerSubmission) context.addIssue({ code: 'custom', message: 'images_too_large', path: ['shots'] });
});

export type LiveReviewSubmission = z.infer<typeof liveReviewSubmissionSchema>;
export type LiveReviewShot = LiveReviewSubmission['shots'][number];
export type LiveReviewAnnotation = LiveReviewSubmission['annotations'][number];
export type LiveReviewLayoutAnnotation = Extract<LiveReviewAnnotation, { kind: 'layout' }>;
export type LiveReviewApp = LiveReviewSubmission['app'];
/** Stored payload: shots without image bytes, plus annotations. */
export type LiveReviewPayloadShot = Omit<LiveReviewShot, 'image'> & { image?: { contentType: LiveReviewImageType } };
export interface LiveReviewPayload { shots: LiveReviewPayloadShot[]; annotations: LiveReviewAnnotation[] }

// ── revision task state (PF-LR-3) ──────────────────────────────────────────

export const REVISION_TASK_STATUSES = ['open', 'in_progress', 'resolved', 'rejected'] as const;
export type RevisionTaskStatus = typeof REVISION_TASK_STATUSES[number];

export const REVISION_TASK_STATUS_LABELS: Record<RevisionTaskStatus, string> = {
  open: '未対応', in_progress: '対応中', resolved: '対応済み', rejected: '却下',
};

/** Allowed forward transitions; any status may go back to `open`. */
const FORWARD: Record<RevisionTaskStatus, readonly RevisionTaskStatus[]> = {
  open: ['in_progress', 'rejected'],
  in_progress: ['resolved', 'rejected'],
  resolved: [],
  rejected: [],
};

export function canTransitionRevisionTask(from: RevisionTaskStatus, to: RevisionTaskStatus): boolean {
  if (from === to) return false;
  return to === 'open' || FORWARD[from].includes(to);
}

export const isTerminalRevisionStatus = (status: RevisionTaskStatus): boolean => status === 'resolved' || status === 'rejected';

export const revisionTaskPatchSchema = z.object({
  expectedRevision: z.number().int().positive(),
  status: z.enum(REVISION_TASK_STATUSES).optional(),
  assignee: z.string().trim().max(LIVE_REVIEW_LIMITS.assigneeChars).nullable().optional(),
  resolutionNote: z.string().max(LIVE_REVIEW_LIMITS.resolutionNoteChars).optional(),
  externalRef: z.string().trim().max(LIVE_REVIEW_LIMITS.externalRefChars).nullable().optional(),
}).strict();
export type RevisionTaskPatch = z.infer<typeof revisionTaskPatchSchema>;

export const REVISION_TASK_WARNINGS = ['unknown_layout', 'images_dropped_storage_full'] as const;
export type RevisionTaskWarning = typeof REVISION_TASK_WARNINGS[number];

/** List row (no payload, no images). */
export interface RevisionTask {
  id: string;
  projectId: string;
  source: string;
  sourceEventId: string;
  title: string;
  status: RevisionTaskStatus;
  layoutId: string | null;
  sceneName: string | null;
  app: LiveReviewApp;
  annotationCount: number;
  assignee: string | null;
  resolutionNote: string;
  externalRef: string | null;
  fragmentId: string | null;
  revision: number;
  createdBy: string;
  createdAt: string;
  updatedBy: string | null;
  updatedAt: string;
  resolvedAt: string | null;
  /** Layout annotations already applied to their Pf scene (§17.5, PF-LR-8). */
  layoutApplied: LayoutAppliedEntry[];
}

/** One `layout_applied` record: which annotation, the scene revision it produced, when and by whom (PF-LR-8). */
export interface LayoutAppliedEntry { annotationId: string; sceneRevision: number; appliedAt: string; appliedBy: string }

/** Request body of POST …/annotations/:aid/apply-to-scene. */
export const layoutApplyRequestSchema = z.object({
  expectedRevision: z.number().int().positive(),
  expectedSceneRevision: z.number().int().min(0),
}).strict();
export type LayoutApplyRequest = z.infer<typeof layoutApplyRequestSchema>;

/** Why a layout annotation cannot be applied to a Pf scene (each is a 409 of the apply route). */
export const LAYOUT_APPLY_BLOCKERS = [
  'revision_layout_not_linked', 'revision_layout_aspect_mismatch', 'revision_layout_already_applied', 'revision_layout_apply_unavailable',
] as const;
export type LayoutApplyBlocker = typeof LAYOUT_APPLY_BLOCKERS[number];

/** Link of a layout annotation to a scene element, as the detail screen shows it before the apply button. */
export type LayoutLink =
  | { linked: true; layoutId: string; frameId: string; elementId: string; sceneRevision: number }
  | { linked: false; reason: LayoutApplyBlocker };

export interface RevisionTaskImageRef {
  shotId: string;
  contentType: LiveReviewImageType;
  byteLength: number;
  deletedAt: string | null;
  /** null when the image was deleted. */
  url: string | null;
}

export interface RevisionTaskDetail {
  task: RevisionTask;
  payload: LiveReviewPayload;
  images: RevisionTaskImageRef[];
  /** Per layout annotation id: whether it links to a Pf scene element (§17.5). */
  layoutLinks?: Record<string, LayoutLink>;
  /** Owner / planner (the scene save roles) and scene writes are handled by Node. */
  canApplyLayout?: boolean;
}
export type RevisionTaskCounts = Record<RevisionTaskStatus, number>;

// ── server-built text ────────────────────────────────────────────────────────

/** Scene name of the first shot, falling back to the app name. */
export function revisionTaskSubject(submission: Pick<LiveReviewSubmission, 'app' | 'shots'>): string {
  const name = submission.shots[0]?.scene?.name?.trim();
  return name ? name : submission.app.name;
}

export function revisionTaskTitle(submission: Pick<LiveReviewSubmission, 'app' | 'shots' | 'annotations'>): string {
  return `「${revisionTaskSubject(submission)}」への指摘 ${submission.annotations.length} 件`;
}

function clip(value: string, max: number): string {
  const chars = [...value];
  return chars.length > max ? `${chars.slice(0, max).join('')}…` : value;
}

type Quad = readonly [number, number, number, number];

/** Before / after of a layout annotation: the host values when sent, otherwise the normalized ones. */
export function layoutRects(item: LiveReviewLayoutAnnotation): { from: Quad; to: Quad; unit: string | null } {
  return item.host ? { from: item.host.from, to: item.host.to, unit: item.host.unit } : { from: item.rect, to: item.toRect, unit: null };
}

/** Δx, Δy, Δw, Δh of a layout annotation, in the same values as {@link layoutRects}. */
export function layoutDelta(item: LiveReviewLayoutAnnotation): { dx: number; dy: number; dw: number; dh: number } {
  const { from, to } = layoutRects(item);
  const d = (index: number) => roundNumber(to[index]! - from[index]!);
  return { dx: d(0), dy: d(1), dw: d(2), dh: d(3) };
}

/** Host values may be fractional; two decimals are enough for a reader. */
const roundNumber = (value: number): number => Math.round(value * 100) / 100;
export const formatLayoutRect = (rect: Quad): string => `(${rect.map((value) => String(roundNumber(value))).join(', ')})`;

function targetName(item: { target?: { label?: string; path?: string; id?: string } }): string | undefined {
  const label = item.target?.label?.trim();
  const where = item.target?.path?.trim() || item.target?.id?.trim();
  return label && where ? `${label} (${where})` : label || where;
}

function annotationHead(item: LiveReviewAnnotation): string {
  switch (item.kind) {
    case 'select': {
      const name = targetName(item);
      return name ? `[選択: ${name}]` : '[選択]';
    }
    case 'pen': return '[赤ペン]';
    case 'layout': {
      const label = item.target.label?.trim() || item.target.path?.trim() || item.target.id?.trim();
      const { from, to } = layoutRects(item);
      return `${label ? `[配置: ${label}]` : '[配置]'} ${formatLayoutRect(from)} → ${formatLayoutRect(to)}`;
    }
    default: return `[${annotationKindLabel((item as { kind: string }).kind)}]`;
  }
}

/** One line per annotation: the kind, the target and the note, without line breaks. */
export function annotationLine(item: LiveReviewAnnotation, index: number): string {
  const text = `${annotationHead(item)} ${item.note.replace(/\n+/g, ' ').trim()}`.trimEnd();
  return `${index + 1}. ${clip(text, LIVE_REVIEW_LIMITS.fragmentNoteChars)}`;
}

/**
 * Fragment body (§8.3). Each line is clipped to 300 chars; if the whole text still exceeds the
 * fragment limit, trailing annotations are dropped and replaced with 「ほか N 件」. The last line is the task id.
 */
export function revisionTaskFragmentContent(submission: Pick<LiveReviewSubmission, 'app' | 'shots' | 'annotations'>, taskId: string,
  limit: number = LIVE_REVIEW_LIMITS.fragmentChars): string {
  const build = submission.app.build ? ` ${submission.app.build}` : '';
  const header = `[ライブレビュー] ${revisionTaskSubject(submission)} (${submission.app.name}${build})`;
  const footer = `仕様修正タスク: ${taskId}`;
  const lines = submission.annotations.map(annotationLine);
  const join = (body: string[]) => [header, ...body, footer].join('\n');
  if (join(lines).length <= limit) return join(lines);
  for (let kept = lines.length - 1; kept >= 0; kept -= 1) {
    const text = join([...lines.slice(0, kept), `ほか ${lines.length - kept} 件`]);
    if (text.length <= limit) return text;
  }
  return join([`ほか ${lines.length} 件`]).slice(0, limit);
}
