import type { NativeArea } from './types.ts';

const base = String.raw`^\/api\/projects\/[^/]+\/concept-sheets`;

export const conceptSheets: NativeArea = {
  area: '03-concept-sheets',
  routes: [
    { method: 'GET', path: new RegExp(`${base}$`) },
    // 1 枚の企画概要書と、生成の状態 (/generation)
    { method: 'GET', path: new RegExp(String.raw`${base}\/[^/]+$`) },
    { method: 'GET', path: new RegExp(String.raw`${base}\/[^/]+\/versions\/[^/]+$`) },
    // 受け付けてすぐ返る (Codex を待たない)
    { method: 'POST', path: new RegExp(String.raw`${base}\/generate$`) },
    { method: 'PUT', path: new RegExp(String.raw`${base}\/[^/]+\/auto-update$`) },
    { method: 'DELETE', path: new RegExp(String.raw`${base}\/[^/]+$`) },
  ],
  // 生成の状態と予約は C++ のメモリにあるので、ルートと一緒に受け持つ
  background: ['concept-sheet-auto-update'],
};
