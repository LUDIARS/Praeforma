import assert from 'node:assert/strict';

export const boardId = '12345678-1234-4000-8000-123456789abc';
export const humanId = '00000000-0000-4000-8000-000000000001';
export const textEntry = (content: string) => ({ type: 'text', text: { content } });

export function fakeNotion() {
  const pages = new Map<string, {
    id: string; last_edited_time: string; parent: { type: string; data_source_id: string };
    properties: Record<string, unknown>;
  }>();
  const blocks = new Map<string, Record<string, unknown>[]>();
  const comments = new Map<string, unknown[]>();
  const patches: Record<string, unknown>[] = [];
  let calls = 0;
  let ids = 10;
  let created = 0;
  let failedCreate = 0;
  let committedCreate = false;
  let queryError = 0;
  const guid = () => '00000000-0000-4000-8000-' + String(++ids).padStart(12, '0');
  const pageList = (results: unknown[]) => Response.json({ results, has_more: false, next_cursor: null });
  const parent = { type: 'data_source_id', data_source_id: boardId };

  const add = (id: string, properties: Record<string, unknown>) => {
    const page = { id, last_edited_time: '2026-11-29T00:00:00.000Z', parent, properties };
    pages.set(id, page);
    blocks.set(id, []);
    return page;
  };

  const send: typeof fetch = async (input, init) => {
    const url = new URL(String(input));
    const path = url.pathname;
    const method = init?.method;
    const headers = new Headers(init?.headers);
    assert.equal(url.origin, 'https://api.notion.com');
    assert.equal(init?.redirect, 'error');
    assert.equal(headers.get('authorization'), 'Bearer mock-notion-token');
    const body = typeof init?.body === 'string' ? JSON.parse(init.body) : null;
    calls++;
    if (path === '/v1/data_sources/' + boardId + '/query') {
      if (queryError) return Response.json({ message: 'SENSITIVE_UPSTREAM' }, { status: queryError, headers: { 'Retry-After': '10' } });
      const filter = body.filter as { property: string; select?: { equals: string }; url?: { equals: string } };
      return pageList([...pages.values()].filter((page) => filter.property === 'チーム' ?
        (page.properties['チーム'] as { select?: { name: string } } | undefined)?.select?.name === filter.select?.equals :
        (page.properties['出典'] as { url?: string } | undefined)?.url === filter.url?.equals));
    }
    if (path === '/v1/pages' && method === 'POST') {
      assert.deepEqual(body.parent, parent);
      created++;
      if (failedCreate && !committedCreate) return Response.json({}, { status: failedCreate });
      const page = add(guid(), body.properties);
      if (failedCreate) return Response.json({}, { status: failedCreate });
      return Response.json(page);
    }
    const parts = path.split('/');
    const id = parts[3]!;
    if (parts[2] === 'pages') {
      const page = pages.get(id);
      if (!page) return Response.json({}, { status: 404 });
      if (method === 'PATCH') {
        patches.push(body.properties);
        Object.assign(page.properties, body.properties);
      }
      return Response.json(page);
    }
    if (parts[2] === 'blocks' && parts[4] === 'children') {
      const children = blocks.get(id) ?? [];
      if (method === 'PATCH') {
        children.push(...body.children.map((child: object) => ({ ...child, id: guid() })));
        blocks.set(id, children);
      }
      return pageList(children);
    }
    if (parts[2] === 'blocks') {
      for (const children of blocks.values()) {
        const index = children.findIndex((child) => child.id === id);
        if (index < 0) continue;
        if (method === 'PATCH') Object.assign(children[index]!, body);
        else if (method === 'DELETE') children.splice(index, 1);
        return Response.json({ id });
      }
    }
    if (parts[2] === 'comments') {
      if (method === 'POST') {
        const items = comments.get(body.parent.page_id) ?? [];
        items.push({ rich_text: body.rich_text });
        comments.set(body.parent.page_id, items);
        return Response.json({});
      }
      return pageList(comments.get(url.searchParams.get('block_id') ?? '') ?? []);
    }
    throw new Error('Mock did not recognize the request: ' + method + ' ' + path);
  };
  return {
    pages, blocks, comments, patches, add, send,
    get creates() { return created; }, get calls() { return calls; },
    failCreate(status: number, sideEffect: boolean) { failedCreate = status; committedCreate = sideEffect; },
    failQuery(status: number) { queryError = status; },
  };
}
