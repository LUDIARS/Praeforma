// projects / members の書き込み (routes/projects.ts)。読み取りは core.ts
import type { NativeArea } from './types.ts';

export const authProjects: NativeArea = {
  area: '01-auth-projects',
  routes: [
    { method: 'POST', path: /^\/api\/projects$/ },
    { method: 'PATCH', path: /^\/api\/projects\/[^/]+$/ },
    { method: 'DELETE', path: /^\/api\/projects\/[^/]+$/ },
    { method: 'POST', path: /^\/api\/projects\/[^/]+\/members$/ },
    { method: 'PATCH', path: /^\/api\/projects\/[^/]+\/members\/[^/]+$/ },
    { method: 'DELETE', path: /^\/api\/projects\/[^/]+\/members\/[^/]+$/ },
  ],
};
