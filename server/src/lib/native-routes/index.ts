// 転送の表の一覧。担当ごとのファイルを並べるだけにする (ルートは各ファイルに書く)。
import { core } from './core.ts';
import { authProjects } from './01-auth-projects.ts';
import { collab } from './02-collab.ts';
import { conceptSheets } from './03-concept-sheets.ts';
import { notionSync } from './04-notion-sync.ts';
import { studio } from './05-studio.ts';
import { conversations } from './06-conversations.ts';
import { anatomia } from './07-anatomia.ts';
import { management } from './08-management.ts';
import { references } from './09-references.ts';
import { acceptanceEvents } from './10-acceptance-events.ts';
import type { NativeArea } from './types.ts';

export const NATIVE_AREAS: readonly NativeArea[] = [
  core,
  authProjects,
  collab,
  conceptSheets,
  notionSync,
  studio,
  conversations,
  anatomia,
  management,
  references,
  acceptanceEvents,
];
