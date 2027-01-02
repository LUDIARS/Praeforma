// MONAD の画面 (/ui) は C++ 版のサーバだけが配る。無いサーバは SPA の HTML を返すので、操作の一覧が JSON で読めた時だけ有るとみなす
export async function hasDeclaredFrontend(): Promise<boolean> {
  try {
    const answer = await fetch('/ui/operations.json', { credentials: 'same-origin' });
    if (!answer.ok || !(answer.headers.get('content-type') ?? '').includes('application/json')) return false;
    return ((await answer.json()) as { kind?: string }).kind === 'operations';
  } catch {
    return false;
  }
}
