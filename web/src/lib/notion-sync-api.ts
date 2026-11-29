import { req } from './api.ts';

export interface NotionSyncConfig {
  dataSourceId: string;
  team: string;
  autoSync: boolean;
}

interface NotionSyncStatus {
  config: NotionSyncConfig | null;
  tokenConfigured: boolean;
  periodicEnabled: boolean;
  lastStatus: string;
  lastRunAt: string | null;
  retryAt: string | null;
  uncertain: Array<{ kind: string; entityId: string; sourceUrl: string | null; pageId: string | null }>;
}

interface NotionSyncResult {
  imported: number;
  published: number;
  reported: number;
  held: number;
  rejectedStatus: number | null;
}

const endpoint = (pid: string) => `/api/projects/${encodeURIComponent(pid)}/notion-sync`;

export const notionSyncApi = {
  status: (pid: string) => req<NotionSyncStatus>(endpoint(pid)),
  save: (pid: string, config: NotionSyncConfig) =>
    req<NotionSyncStatus>(endpoint(pid), { method: 'PUT', body: JSON.stringify(config) }),
  run: (pid: string) => req<NotionSyncResult>(`${endpoint(pid)}/run`, { method: 'POST' }),
};
