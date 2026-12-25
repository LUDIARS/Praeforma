// 旧 2D・3D エディタの配置を、 差し替えの本文へ (画面が扱わない奥行き・回転・厚みは、 読んだ値のまま返す)。
/** 配置の差し替え (PUT …/layouts/:lid/objects) に送る 1 件。 id が無ければ足す。 */
export interface PlacementInput {
  id?: string;
  object_id: string;
  position: number[];
  rotation: number[];
  scale: number[];
  lock_transform: boolean;
  ordinal: number;
}

/** 保存されている配置のうち、 ここで読む項目。 */
interface SavedPlacement { id: string; position: number[]; rotation: number[]; scale: number[] }
interface EditedPlacement { id: string; objectId: string; x: number; y: number; sx: number; sy: number; lock: boolean }

export function placementInputs(items: readonly EditedPlacement[], saved: readonly SavedPlacement[]): PlacementInput[] {
  const before = new Map(saved.map((row) => [row.id, row]));
  return items.map((item, ordinal) => {
    const row = before.get(item.id);
    return {
      ...(row ? { id: row.id } : {}),
      object_id: item.objectId,
      position: [item.x, item.y, row?.position[2] ?? 0],
      rotation: row?.rotation ?? [0, 0, 0],
      scale: [item.sx, item.sy, row?.scale[2] ?? 1],
      lock_transform: item.lock,
      ordinal,
    };
  });
}
