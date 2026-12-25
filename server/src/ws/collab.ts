// /ws/edit?project=<pid> — リアルタイム edit_ops broadcast + presence cursor。
//
// プロトコル (JSON):
//   client → server:
//     { type: "auth", token: "<PASETO>" }            (= 接続直後 1 回必須)
//     { type: "cursor", payload: {...} }             (= プレゼンス cursor 更新)
//     { type: "op", op, target_kind, target_id, payload, prev_version? }
//                                                    (= edit 操作の broadcast 依頼)
//     { type: "pong", ts }
//   server → client:
//     { type: "hello", session_id }                  (= 接続確立)
//     { type: "ping", ts }                           (= 30s ごと、 client は 10s 以内 pong)
//     { type: "presence", users: [{user_id, display_name, cursor}] }
//     { type: "op", op, target_kind, target_id, payload, user_id, created_at, id }
//     { type: "error", code, message }
//
// 同一 project 内の他 peer に broadcast。 op は edit_ops テーブルに INSERT して
// グローバル順序 (= bigserial id) を付ける。 楽観ロック対象 (= spec.version 等)
// は prev_version を含む op に対して CAS を実装するのが理想だが、 v1 では
// 受け取り → broadcast のみ (= 競合は REST 側 PATCH で 409 を出す責務)。

import { WebSocketServer, type RawData, type WebSocket } from 'ws';
import type { Server as HttpServer } from 'node:http';
import type { Duplex } from 'node:stream';
import { ulid } from 'ulid';
import { and, eq } from 'drizzle-orm';
import { getDb, getDbState } from '../db/connection.ts';
import { editSessions, editOps } from '../db/schema/collab.ts';
import { projectMembers, type ProjectRole } from '../db/schema/project.ts';
import { verifyPaseto, type AuthIdentity } from '../auth/paseto.ts';

/** op を送れる役割。 参加とカーソルは、 メンバーなら誰でもよい。 */
const OP_ROLES: ReadonlySet<ProjectRole> = new Set(['owner', 'planner', 'designer']);

interface Peer {
  sessionId: string;
  projectId: string;
  identity: AuthIdentity;
  role: ProjectRole;
  ws: WebSocket;
  cursor: Record<string, unknown> | null;
  alive: boolean;
}

const projectsToPeers = new Map<string, Set<Peer>>();

function broadcastPresence(projectId: string): void {
  const peers = projectsToPeers.get(projectId);
  if (!peers) return;
  const users = Array.from(peers).map((p) => ({
    user_id: p.identity.userId,
    display_name: p.identity.displayName,
    session_id: p.sessionId,
    cursor: p.cursor,
  }));
  const msg = JSON.stringify({ type: 'presence', users });
  for (const p of peers) {
    if (p.ws.readyState === p.ws.OPEN) p.ws.send(msg);
  }
}

function broadcastOp(
  projectId: string,
  exceptSession: string | null,
  payload: Record<string, unknown>,
): void {
  const peers = projectsToPeers.get(projectId);
  if (!peers) return;
  const msg = JSON.stringify({ type: 'op', ...payload });
  for (const p of peers) {
    if (p.sessionId === exceptSession) continue;
    if (p.ws.readyState === p.ws.OPEN) p.ws.send(msg);
  }
}

function safeSend(ws: WebSocket, obj: unknown): void {
  if (ws.readyState === ws.OPEN) ws.send(JSON.stringify(obj));
}

// メッセージの入れ子の上限 (C++ 版と同じ)。根を 0 と数え、これより深いものは読めない JSON と同じに扱う
const MAX_DEPTH = 1000;

function isTooDeep(value: unknown): boolean {
  let level = [value];
  for (let depth = 0; level.length > 0; depth += 1) {
    if (depth > MAX_DEPTH) return true;
    level = level.flatMap((v) => Object.values(v as object).filter((child) => typeof child === 'object' && child !== null));
  }
  return false;
}

function parseMessage(text: string): Record<string, unknown> | null {
  const value = JSON.parse(text);
  if (typeof value === 'object' && value !== null && text.length > MAX_DEPTH && isTooDeep(value)) throw new Error('nested too deeply');
  return value;
}

/** /ws/edit 以外への切り替えの要求に 404 を返して閉じる。 */
function rejectUpgrade(socket: Duplex): void {
  socket.on('error', () => socket.destroy());
  socket.once('finish', () => socket.destroy());
  const body = '404 Not Found';
  socket.end(`HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Type: text/plain; charset=UTF-8\r\nContent-Length: ${body.length}\r\n\r\n${body}`);
}

/** project での役割。 メンバーでなければ undefined (HTTP の requireRole と同じ表を引く)。 */
async function memberRole(projectId: string, userId: string): Promise<ProjectRole | undefined> {
  if (!getDbState().ok) throw new Error('db_unavailable');
  const [row] = await getDb()
    .select({ role: projectMembers.role })
    .from(projectMembers)
    .where(and(eq(projectMembers.projectId, projectId), eq(projectMembers.userId, userId)))
    .limit(1);
  return row?.role as ProjectRole | undefined;
}

function refuse(ws: WebSocket, code: string, message: string, closeCode: number): void {
  safeSend(ws, { type: 'error', code, message });
  ws.close(closeCode, code);
}

function warnFailure(what: string): (e: unknown) => void {
  return (e) => console.warn(`[collab] ${what} failed:`, (e as Error).message);
}

export function attachCollab(httpServer: HttpServer, roleOf: typeof memberRole = memberRole): void {
  // path で /ws/edit のみ受ける
  const wss = new WebSocketServer({ noServer: true });

  httpServer.on('upgrade', (req, socket, head) => {
    try {
      const url = new URL(req.url ?? '', 'http://localhost');
      if (!url.pathname.startsWith('/ws/edit')) {
        rejectUpgrade(socket);
        return;
      }
      const projectId = url.searchParams.get('project');
      if (!projectId) {
        socket.destroy();
        return;
      }
      wss.handleUpgrade(req, socket, head, (ws) => {
        wss.emit('connection', ws, req, projectId);
      });
    } catch {
      socket.destroy();
    }
  });

  wss.on('connection', (ws: WebSocket, _req: unknown, projectId: string) => {
    let peer: Peer | null = null;
    let pingTimer: NodeJS.Timeout | null = null;

    // 規約に合わないフレームは ws が番号を付けて閉じる。後始末は close で行う
    ws.on('error', warnFailure('connection'));

    const onMessage = async (raw: RawData): Promise<void> => {
      let msg: Record<string, unknown> | null;
      try {
        msg = parseMessage(raw.toString());
      } catch {
        safeSend(ws, { type: 'error', code: 'bad_json', message: 'invalid json' });
        return;
      }
      if (msg === null) return;

      // 接続後最初の auth で identity を確定
      if (!peer) {
        if (msg.type !== 'auth' || typeof msg.token !== 'string') {
          refuse(ws, 'auth_required', 'send auth first', 4001);
          return;
        }
        const identity = await verifyPaseto(msg.token);
        if (!identity) {
          refuse(ws, 'invalid_token', 'PASETO invalid', 4002);
          return;
        }
        let role: ProjectRole | undefined;
        try {
          role = await roleOf(projectId, identity.userId);
        } catch (e) {
          // 役割を引けないときは受けない
          warnFailure('membership lookup')(e);
          refuse(ws, 'db_unavailable', 'membership check unavailable', 4013);
          return;
        }
        if (!role) {
          refuse(ws, 'forbidden', 'not a member of this project', 4003);
          return;
        }
        const sessionId = ulid();
        peer = {
          sessionId,
          projectId,
          identity,
          role,
          ws,
          cursor: null,
          alive: true,
        };
        // peer 登録 + DB に session 記録
        if (!projectsToPeers.has(projectId)) projectsToPeers.set(projectId, new Set());
        projectsToPeers.get(projectId)!.add(peer);
        if (getDbState().ok) {
          try {
            await getDb()
              .insert(editSessions)
              .values({
                id: sessionId,
                projectId,
                userId: identity.userId,
                clientKind: 'web',
              });
          } catch (e) {
            console.warn('[collab] edit_session insert failed:', (e as Error).message);
          }
        }
        safeSend(ws, { type: 'hello', session_id: sessionId });
        broadcastPresence(projectId);

        // 30s ping
        pingTimer = setInterval(() => {
          if (!peer) return;
          if (!peer.alive) {
            ws.terminate();
            return;
          }
          peer.alive = false;
          safeSend(ws, { type: 'ping', ts: Date.now() });
        }, 30_000);
        pingTimer.unref?.();
        return;
      }

      if (msg.type === 'pong') {
        peer.alive = true;
        return;
      }

      if (msg.type === 'cursor') {
        peer.cursor = (msg.payload as Record<string, unknown>) ?? null;
        broadcastPresence(projectId);
        return;
      }

      if (msg.type === 'op') {
        if (!OP_ROLES.has(peer.role)) {
          safeSend(ws, { type: 'error', code: 'forbidden', message: 'role not allowed to send ops' });
          return;
        }
        const op = typeof msg.op === 'string' ? msg.op : null;
        const targetKind = typeof msg.target_kind === 'string' ? msg.target_kind : null;
        const targetId = typeof msg.target_id === 'string' ? msg.target_id : null;
        if (!op || !targetKind || !targetId) {
          safeSend(ws, { type: 'error', code: 'bad_op', message: 'op/target_kind/target_id required' });
          return;
        }
        const payload = (msg.payload as Record<string, unknown>) ?? {};
        const prevVersion = typeof msg.prev_version === 'number' ? msg.prev_version : null;

        // edit_ops に INSERT (失敗しても broadcast は続行)
        let id: number | null = null;
        let createdAt: string | null = null;
        if (getDbState().ok) {
          try {
            const [row] = await getDb()
              .insert(editOps)
              .values({
                projectId,
                sessionId: peer.sessionId,
                userId: peer.identity.userId,
                op,
                targetKind,
                targetId,
                payload,
                prevVersion: prevVersion ?? null,
              })
              .returning({ id: editOps.id, createdAt: editOps.createdAt });
            if (row) {
              id = row.id;
              createdAt = row.createdAt.toISOString();
            }
          } catch (e) {
            console.warn('[collab] edit_op insert failed:', (e as Error).message);
          }
        }

        broadcastOp(projectId, peer.sessionId, {
          id,
          op,
          target_kind: targetKind,
          target_id: targetId,
          payload,
          prev_version: prevVersion,
          user_id: peer.identity.userId,
          session_id: peer.sessionId,
          created_at: createdAt,
        });
        return;
      }
    };
    ws.on('message', (raw) => void onMessage(raw).catch(warnFailure('message handling')));

    const onClose = async (): Promise<void> => {
      if (!peer) return;
      const peers = projectsToPeers.get(peer.projectId);
      peers?.delete(peer);
      if (peers && peers.size === 0) projectsToPeers.delete(peer.projectId);
      if (pingTimer) clearInterval(pingTimer);
      if (getDbState().ok) {
        try {
          await getDb()
            .update(editSessions)
            .set({ disconnectedAt: new Date() })
            .where(eq(editSessions.id, peer.sessionId));
        } catch (e) {
          console.warn('[collab] edit_session close update failed:', (e as Error).message);
        }
      }
      broadcastPresence(peer.projectId);
    };
    ws.on('close', () => void onClose().catch(warnFailure('close handling')));
  });

  console.log('[collab] WebSocket attached at /ws/edit');
}
