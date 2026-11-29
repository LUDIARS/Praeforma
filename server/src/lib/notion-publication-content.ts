import type { PlanningRequirement } from './planning-requirements.ts';
import { SPRINT_STAGE_LABELS, type SpecSprint } from '../../../shared/spec-sprints.ts';
import type { NotionPage } from './notion-board.ts';
import { contract } from '@ludiars/log-weaver'; /* augur-inject:import:abade619 */
import augurContract_2bbefecf from '../../contracts/notion-owned-properties.contract.ts'; /* augur-inject:contract-predicate:56a04ee3 */

export interface NotionPublication {
  title: string;
  sourceUrl: string;
  body: string;
}

export function notionText(text: string): Array<{ type: 'text'; text: { content: string } }> {
  return splitText(text, 1000).map((content) => ({ type: 'text', text: { content } }));
}

export function splitText(text: string, size: number): string[] {
  const chunks: string[] = [];
  let start = 0;
  while (start < text.length) {
    let end = Math.min(start + size, text.length);
    // Keep a surrogate pair in the same chunk at the Notion rich-text boundary.
    const tail = text.charCodeAt(end - 1);
    if (end < text.length && tail >= 0xd800 && tail <= 0xdbff) end--;
    chunks.push(text.slice(start, end));
    start = end;
  }
  return chunks;
}

export function notionPageProperties(publication: NotionPublication, team: string | null, tags: NotionPage['properties']['タグ']) {
  const current = tags?.multi_select ?? [];
  const needsDesign = !current.some((tag) => tag.name === '設計');
  return {
    '概要': { title: notionText(publication.title) },
    '出典': { url: publication.sourceUrl },
    ...(needsDesign ? { 'タグ': { multi_select: [...current.map(({ id }) => ({ id })), { name: '設計' }] } } : {}),
    ...(team !== null ? { 'チーム': { select: { name: team } } } : {}),
  };
}
// @ts-expect-error augur-inject
notionPageProperties = contract(notionPageProperties, { ...augurContract_2bbefecf, contractId: 'C-19', mode: 'observe', sample: 1, where: 'server/src/lib/notion-publication-content.ts:29', rule: 'contract-wrap', id: '2bbefecf' }); /* augur-inject:contract-wrap:2bbefecf */

function sourceUrl(base: URL, projectId: string, kind: 'sprint' | 'spec', id: string, code?: string): string {
  const url = new URL('/projects/' + encodeURIComponent(projectId), base.origin);
  url.searchParams.set('tab', kind === 'sprint' ? 'specs' : 'spec-review');
  if (kind === 'sprint') {
    url.searchParams.set('spec_kind', 'sprint');
    url.searchParams.set('sprint', id);
  } else {
    url.searchParams.set('focus', code!);
  }
  url.searchParams.set('pfEntity', `${kind}:${id}`);
  return url.href;
}

function section(label: string, items: string[]): string {
  return `${label}\n${items.length ? items.map((item) => '・' + item).join('\n') : '登録なし'}`;
}

export function specPublication(base: URL, pid: string, spec: PlanningRequirement): NotionPublication {
  return {
    title: spec.title, sourceUrl: sourceUrl(base, pid, 'spec', spec.id, spec.code),
    body: [
      `${spec.code} | ${spec.status} | 仕様版 ${spec.projectVersion} | 編集版 ${spec.version}`,
      spec.description, section('受入条件', spec.acceptance), section('計測', spec.measurements),
      section('契約', spec.contracts), section('実装状態', spec.implementation),
    ].filter(Boolean).join('\n\n'),
  };
}

export function sprintPublication(base: URL, sprint: SpecSprint): NotionPublication {
  return {
    title: sprint.title, sourceUrl: sourceUrl(base, sprint.projectId, 'sprint', sprint.id),
    body: [sprint.goal, SPRINT_STAGE_LABELS[sprint.stage],
      `実装済 ${sprint.counts.implemented}/${sprint.counts.total} · 体系化済 ${sprint.counts.reconstructed}/${sprint.counts.total}`,
      `未実装 ${sprint.counts.unimplemented} · 未確認 ${sprint.counts.unverified}`].filter(Boolean).join('\n'),
  };
}
