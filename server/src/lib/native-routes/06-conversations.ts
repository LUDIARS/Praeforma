import type { NativeArea } from './types.ts';

// claude CLI の上限は 120 秒。Anatomia (15 秒) も先に待つことがある
const LLM_TIMEOUT_MS = 140_000;

export const conversations: NativeArea = {
  area: '06-conversations',
  routes: [
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/conversations$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/conversations$/, timeoutMs: LLM_TIMEOUT_MS },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/conversations\/[^/]+\/messages$/, timeoutMs: LLM_TIMEOUT_MS },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/conversations\/[^/]+\/messages\/[^/]+\/apply$/ },
    { method: 'GET', path: /^\/api\/projects\/[^/]+\/domain-proposals$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/domain-proposals$/, timeoutMs: LLM_TIMEOUT_MS },
  ],
};
