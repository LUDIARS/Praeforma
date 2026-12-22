/**
 * Live review revision tasks (spec/schema/spec-revision-tasks.md). Times are ISO strings and JSON is
 * stored as text so SQLite and Postgres share the same statements (runDualTransaction / versionRows).
 * The routes use raw SQL; this Drizzle definition is the source for the C++ table definitions.
 */
import { pgTable, text, integer, uniqueIndex, index, primaryKey } from 'drizzle-orm/pg-core';
import type { RevisionTaskStatus } from '../../../../shared/live-review.ts';
import { projects } from './project.ts';
import { layouts } from './layout.ts';
import { specFragments } from './spec-fragment.ts';

export const specRevisionTasks = pgTable('spec_revision_tasks', {
  id: text('id').primaryKey(),
  projectId: text('project_id').notNull().references(() => projects.id),
  source: text('source').notNull(),
  sourceEventId: text('source_event_id').notNull(),
  title: text('title').notNull(),
  status: text('status').$type<RevisionTaskStatus>().notNull().default('open'),
  layoutId: text('layout_id').references(() => layouts.id),
  app: text('app').notNull(),
  payload: text('payload').notNull(),
  payloadSha256: text('payload_sha256').notNull(),
  annotationCount: integer('annotation_count').notNull(),
  assignee: text('assignee'),
  resolutionNote: text('resolution_note').notNull().default(''),
  externalRef: text('external_ref'),
  fragmentId: text('fragment_id').references(() => specFragments.id),
  revision: integer('revision').notNull().default(1),
  createdBy: text('created_by').notNull(),
  createdAt: text('created_at').notNull(),
  updatedBy: text('updated_by'),
  updatedAt: text('updated_at').notNull(),
  resolvedAt: text('resolved_at'),
  /** JSON text of LayoutAppliedEntry[] (migration 032, PF-LR-8). */
  layoutApplied: text('layout_applied').notNull().default('[]'),
}, (table) => ({
  sourceEvent: uniqueIndex('uq_spec_revision_tasks_event').on(table.projectId, table.source, table.sourceEventId),
  project: index('idx_spec_revision_tasks_project').on(table.projectId, table.status, table.createdAt),
}));

export const specRevisionTaskImages = pgTable('spec_revision_task_images', {
  taskId: text('task_id').notNull().references(() => specRevisionTasks.id),
  shotId: text('shot_id').notNull(),
  contentType: text('content_type').notNull(),
  dataBase64: text('data_base64').notNull(),
  byteLength: integer('byte_length').notNull(),
  deletedAt: text('deleted_at'),
}, (table) => ({ pk: primaryKey({ columns: [table.taskId, table.shotId] }) }));
