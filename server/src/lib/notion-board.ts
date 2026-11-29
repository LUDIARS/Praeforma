import { z } from 'zod';
import { NotionHttp, NotionRequestError } from './notion-http.ts';

const uuidPattern = /^[a-f\d]{8}-[a-f\d]{4}-[a-f\d]{4}-[a-f\d]{4}-[a-f\d]{12}$/i;
export function notionId(value: string): string {
  const compact = value.toLowerCase();
  if (uuidPattern.test(compact)) return compact;
  if (/^[a-f\d]{32}$/.test(compact)) return compact.replace(/^(........)(....)(....)(....)/, '$1-$2-$3-$4-');
  throw new NotionRequestError({ kind: 'uncertain' });
}

export const notionSettingsInput = z.object({
  dataSourceId: z.string().trim().transform((value, context) => {
    try { return notionId(value.replace(/^collection:\/\//, '')); }
    catch {
      context.addIssue({ code: z.ZodIssueCode.custom, message: 'Invalid Notion data source ID' });
      return z.NEVER;
    }
  }),
  team: z.string().trim().min(1).max(100),
  autoSync: z.boolean(),
}).strict();
export type NotionSettingsInput = z.output<typeof notionSettingsInput>;

export type NotionRichText = { plain_text?: string; text?: { content: string } };
export interface NotionPage {
  id: string;
  last_edited_time: string;
  parent?: { type: string; data_source_id?: string };
  in_trash?: boolean;
  archived?: boolean;
  properties: {
    '概要'?: { title: NotionRichText[] };
    '出典'?: { url: string | null };
    'タグ'?: { multi_select: Array<{ id: string; name: string }> };
    'チーム'?: { select: { name: string } | null };
  };
}
export interface NotionBlock {
  id: string;
  type: string;
  has_children?: boolean;
  [key: string]: unknown;
}
type NotionList<T> = { results: T[]; has_more: boolean; next_cursor: string | null };
type Comment = { rich_text: NotionRichText[] };

export const plainText = (texts: NotionRichText[]): string =>
  texts.map((item) => item.plain_text ?? item.text?.content ?? '').join('');

export class NotionBoard {
  constructor(private readonly http: NotionHttp, private readonly id: string) {}

  private async list<T>(load: (cursor: string | null) => Promise<NotionList<T>>): Promise<T[]> {
    const items: T[] = [];
    const seen = new Set<string>();
    let cursor: string | null = null;
    do {
      const page = await load(cursor);
      if (!Array.isArray(page.results) || typeof page.has_more !== 'boolean')
        throw new NotionRequestError({ kind: 'uncertain' });
      items.push(...page.results);
      if (!page.has_more) return items;
      cursor = page.next_cursor;
      if (typeof cursor !== 'string' || !cursor || seen.has(cursor))
        throw new NotionRequestError({ kind: 'uncertain' });
      seen.add(cursor);
    } while (cursor);
    return items;
  }

  private listPath<T>(path: string, params: Record<string, string> = {}): Promise<T[]> {
    return this.list((cursor) => this.http.request('GET', path + '?' + new URLSearchParams({
      ...params, page_size: '100', ...(cursor ? { start_cursor: cursor } : {}),
    })));
  }

  private query(filter: object): Promise<NotionPage[]> {
    return this.list((cursor) => this.http.request('POST', '/data_sources/' + notionId(this.id) + '/query', {
      filter, page_size: 100, ...(cursor ? { start_cursor: cursor } : {}),
    }));
  }

  async teamPages(team: string): Promise<NotionPage[]> {
    return (await this.query({ property: 'チーム', select: { equals: team } }))
      .filter((page) => !page.in_trash && !page.archived && page.properties['チーム']?.select?.name === team);
  }

  async findBySource(url: string): Promise<string[]> {
    const rows = await this.query({ property: '出典', url: { equals: url } });
    return rows.filter((page) => page.properties['出典']?.url === url).map((page) => notionId(page.id));
  }

  page(pageId: string): Promise<NotionPage> {
    return this.http.request('GET', '/pages/' + notionId(pageId));
  }

  async create(properties: object): Promise<string> {
    const page = await this.http.request<NotionPage>('POST', '/pages', {
      parent: { type: 'data_source_id', data_source_id: notionId(this.id) }, properties,
    });
    return notionId(page.id ?? '');
  }

  async update(pageId: string, properties: object): Promise<void> {
    await this.http.request('PATCH', '/pages/' + notionId(pageId), { properties });
  }

  blocks(parentId: string): Promise<NotionBlock[]> {
    return this.listPath('/blocks/' + notionId(parentId) + '/children');
  }

  async append(parentId: string, children: object[]): Promise<void> {
    await this.http.request('PATCH', '/blocks/' + notionId(parentId) + '/children', { children });
  }

  async updateBlock(blockId: string, body: object): Promise<void> {
    await this.http.request('PATCH', '/blocks/' + notionId(blockId), body);
  }

  async archiveBlock(blockId: string): Promise<void> {
    await this.http.request('DELETE', '/blocks/' + notionId(blockId));
  }

  async comments(pageId: string): Promise<string[]> {
    return (await this.listPath<Comment>('/comments', { block_id: notionId(pageId) }))
      .map((comment) => plainText(comment.rich_text));
  }

  async comment(pageId: string, richText: object[]): Promise<void> {
    await this.http.request('POST', '/comments', { parent: { page_id: notionId(pageId) }, rich_text: richText });
  }
}
