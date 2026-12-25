---
title: シーン・配置・遷移・Unity シーンの API
type: interface
service: praeforma
domain: scene-editing
status: current
---

# シーン・配置・遷移・Unity シーンの API

シーン (画面) を登録し、画面の設計を編集し、遷移図に並べ、Unity のシーンと仕様を結ぶ API を定める。機能の要件は
[integrated-scene-editor.md](../feature/integrated-scene-editor.md)、[scene-suggestions-adjustment.md](../feature/scene-suggestions-adjustment.md)、
[web-scene-dom-css.md](../feature/web-scene-dom-css.md)、[scene-map.md](../feature/scene-map.md)、[screen-flow.md](../feature/screen-flow.md)、
[unity-editor-instructions.md](../feature/unity-editor-instructions.md) にある。保存の形は [layout.md](../data/schema/layout.md) と
[scene-editor.md](../data/schema/scene-editor.md) に置く。

各節に書いていない項目とエラーは [共通の決まり](api/README.md) に従う。口の `…` は `/api/projects/{pid}` を指す。
実装は `native/src/pf/routes/` の `read_core.cpp`、`write_core.cpp`、`scene_editor.cpp`、`scene_map.cpp`、`layout_analysis.cpp` と、
`native/src/pf/areas/a07_anatomia/unity_scene_specs.cpp`。

一つのシーンは、別々に保存する三つの物を持つ。

| 物 | 読む・書く | 番号 |
|---|---|---|
| シーンの行と、旧 2D・3D の配置、カメラ | `layout.*` | 無い。後から書いた方が残る |
| 画面の設計 (文書) | [`scene.document.read`](#scenedocumentread)、[`scene.document.save`](#scenedocumentsave) | `canvas.revision` |
| 遷移図の上の位置 | [`scene.map.read`](#scenemapread)、[`scene.map.position.update`](#scenemappositionupdate) | 無い |

**旧配置と画面の設計は同期しない。** 旧配置は、設計を一度も保存していない間だけ、初めの表示に使う。

要求の項目は `snake_case`、応答の行は `camelCase` になる (`unity.scene.*`、`scene.map.*` は要求も `camelCase`)。この領域で繰り返し使う形:

- シーンの行: `id, projectId, name, description, kind, isDefault, anatomiaSceneId, createdAt, updatedAt, deletedAt`
- 配置の行: `id, layoutId, objectId, position, rotation, scale, parentLayoutObjectId, lockTransform, ordinal, createdAt, updatedAt`
- カメラの行: `id, layoutId, name, kind, position, target, up, fov, orthoSize, near, far, isDefault`
- 遷移の行: `id, projectId, fromLayoutId, sourceObjectId, toLayoutId, trigger, condition, label, ordinal, version, createdAt, updatedAt`

`layout.*` と `transition.*` は、project が消されているかを見ない。消した project でも、メンバーなら読めて書ける
(共通の 404 `project_not_found` を返さない)。`scene.*` と `unity.scene.*` は返す。

## layout.list

| 項目 | 内容 |
|---|---|
| 目的 | 消していないシーンを、名前順に読む |
| 口 | `GET …/layouts` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser`、Unity の拡張 (指示を付けるシーンの一覧。15 秒待つ) |

要求の項目は無い。件数の上限もページの指定も無く、全件を返す。応答は `{ items }` で、各行はシーンの行。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| シーンが二つあり、一つを消した | 残りの 1 件 |
| シーンが無い | `items` は空 |

## layout.read

| 項目 | 内容 |
|---|---|
| 目的 | シーン一つと、旧 2D・3D の配置、カメラを読む |
| 口 | `GET …/layouts/{lid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` (旧 2D・3D エディタ) |

応答は `{ layout, layout_objects, cameras }`。`layout_objects` は配置の行を `ordinal` の順に、`cameras` はカメラの行を名前順に並べる。
**消したシーンも 200 で返す。** 呼び出し元は `layout.deletedAt` が `null` かどうかを見る。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | シーンが無い、別の project のシーン | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 消したシーンの Id | 200。`deletedAt` に時刻が入る |
| 別の project のシーンの Id | 404 |

## layout.create

| 項目 | 内容 |
|---|---|
| 目的 | シーンを登録する。Anatomia の解析シーンの候補からの登録にも使う |
| 口 | `POST …/layouts` |
| 認可 | `owner`、`planner` |
| 副作用 | シーンを一つ足す。変更の知らせを送る |
| 使う相手 | `browser` |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 必須 | 1〜200 字。重なってよい |
| `description` | 文字列か null | 任意 | 2000 字まで |
| `kind` | 文字列 | 任意 | `world-3d` (既定)、`world-2d`、`ui-2d` |
| `is_default` | 真偽 | 任意 | 既定は偽。一つに限る検査は無く、二つ以上のシーンを真にできる |
| `anatomia_scene_id` | 文字列 | 任意 | 1〜200 字。`null` は不可 |

応答は 201 `{ layout }`。`anatomia_scene_id` を付けない要求は、出し直すと二つ目ができる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 409 | `anatomia_scene_already_registered` | 同じ解析シーンの、消していないシーンがある。`detail` は `{ layout_id }`。同時に登録したときは `detail` が無い | 不可 | そのシーンを使う |

| 入力・状況 | 期待結果 |
|---|---|
| 名前だけを送る | 201。`kind` は `world-3d` |
| 同じ `anatomia_scene_id` を二度送る | 二度目は 409 と、先のシーンの Id |

## layout.update

| 項目 | 内容 |
|---|---|
| 目的 | シーンの名前、説明、種類、既定の印を変える |
| 口 | `PATCH …/layouts/{lid}` |
| 認可 | `owner`、`planner` |
| 副作用 | シーンの行を書く。変更の知らせを送る |
| 使う相手 | 見つからなかった |

要求は `layout.create` の項目から `anatomia_scene_id` を除いた物で、すべて任意。送った項目だけを変える。`{}` でも 200 で、`updatedAt` だけが進む。
番号の照合は無い。消したシーンにも書ける。応答は `{ layout }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | シーンが無い、別の project のシーン | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| `{ "name": "タイトル" }` | 名前だけが変わる |
| `{ "kind": "4d" }` | 400。何も変わらない |

## layout.delete

| 項目 | 内容 |
|---|---|
| 目的 | シーンを消した印を付ける |
| 口 | `DELETE …/layouts/{lid}` |
| 認可 | `owner`、`planner` |
| 副作用 | `deletedAt` を書く。配置、カメラ、画面の設計、遷移、位置の行は残る。変更の知らせを送る |
| 使う相手 | 見つからなかった |

応答は `{ "ok": true }`。二度目も 200 で、`deletedAt` が新しくなる。戻す API は無い。
端がこのシーンの遷移は、[`transition.list`](#transitionlist) には残り、[`scene.map.read`](#scenemapread) には出ない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | シーンが無い、別の project のシーン | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 消した後に一覧を読む | そのシーンは出ない |
| 消した後に `scene.document.read` | 404 `scene_not_found` |

## layout.placement.replace

| 項目 | 内容 |
|---|---|
| 目的 | 旧 2D・3D の配置を差し替える |
| 口 | `PUT …/layouts/{lid}/objects` |
| 認可 | `owner`、`planner`、`designer`。`designer` は今ある配置の変更だけ |
| 副作用 | 配置を足す、変える、消す。**消した配置を起点にする遷移も、一緒に消える。** 変更の知らせを送る |
| 使う相手 | `browser` (旧 2D・3D エディタ) |

要求は `{ "items": [...] }`。件数の上限は無く、大きさの上限は全体の 16 MiB だけになる。

| `items[]` の項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `object_id` | 文字列 | 必須 | 1 字以上。今ある配置では読み捨てる (差し替えられない) |
| `id` | 文字列 | 任意 | このシーンの配置の Id なら変更、それ以外は新しい Id で追加 |
| `position`、`rotation`、`scale` | 数の配列 | 任意 | 要素は 3 か 4。追加の既定は `[0,0,0]`、`[0,0,0]`、`[1,1,1]` |
| `parent_layout_object_id` | 文字列か null | 任意 | 同じシーンに今ある配置の Id |
| `lock_transform` | 真偽 | 任意 | 既定は偽。`designer` が送っても無視する |
| `ordinal` | 整数 | 任意 | 0 以上。追加の既定は 0 |

- `owner` と `planner` では、送らなかった配置を消す。`designer` では消さない。
- 一つのシーンに、同じ `object_id` は一つしか置けない。
- 全部を一つのトランザクションで書く。途中で失敗すると、何も変わらない。
- 送らなかった配置を消してから足すので、消す配置と同じ `object_id` を、同じ要求で新しく置ける。
- 応答は `{ layout_objects }` で、書いた後の配置の行の全部。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 403 | `placement_locked_for_designer` | `designer` が、鍵の付いた配置を送った | 不可 | `owner` か `planner` に頼む |
| 403 | `insert_requires_planner` | `designer` が、新しい配置を送った | 不可 | 同上 |
| 404 | `not_found` | シーンが無い、別の project のシーン | 不可 | 一覧を読み直す |
| 400 | `object_not_in_project`、`parent_not_in_layout` | 新しく置く `object_id` が無いか消されている、親の配置がこのシーンに無い。何も変わらない | 不可 | 一覧を読み直す |
| 400 | `object_placed_twice` | 書いた後に、同じ `object_id` が二つになる。何も変わらない | 不可 | 重なりを除く |
| 409 | `reference_conflict` | フィードバックが指す配置を消す。何も変わらない | 不可 | [`layout.read`](#layoutread) で読み直し、要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| 二つある配置のうち一つだけを送る (`planner`) | もう一つと、それを起点にする遷移が消える |
| 一つ目を動かし、二つ目に無い `object_id` を入れる | 400。一つ目も動かない |

## layout.camera.create

| 項目 | 内容 |
|---|---|
| 目的 | シーンにカメラを足す |
| 口 | `POST …/layouts/{lid}/cameras` |
| 認可 | `owner`、`planner` |
| 副作用 | カメラを一つ足す |
| 使う相手 | 見つからなかった |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `name` | 文字列 | 必須 | 1〜80 字。シーンの中で重ならない |
| `kind` | 文字列 | 任意 | `perspective` (既定)、`orthographic` |
| `position`、`target`、`up` | 数 3 つの配列 | 任意 | 既定は `[0,5,-10]`、`[0,0,0]`、`[0,1,0]` |
| `fov`、`ortho_size`、`near`、`far` | 数 | 任意 | 0 より大きい。既定は 60、10、0.1、1000。`near` と `far` の前後は検査しない |
| `is_default` | 真偽 | 任意 | 既定は偽。一つに限る検査は無い |

応答は 201 `{ camera }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | シーンが無い、別の project のシーン | 不可 | 一覧を読み直す |
| 409 | `already_exists` | 同じ名前のカメラがある | 不可 | 名前を変える |

| 入力・状況 | 期待結果 |
|---|---|
| 名前だけを送る | 201。残りは既定の値 |
| 同じ名前を二度送る | 二度目は 409 `already_exists`。カメラは一つ |

## layout.camera.update

| 項目 | 内容 |
|---|---|
| 目的 | カメラの設定を変える |
| 口 | `PATCH …/layouts/{lid}/cameras/{cid}` |
| 認可 | `owner`、`planner` |
| 副作用 | カメラの行を書く |
| 使う相手 | 見つからなかった |

要求は `layout.camera.create` の項目で、すべて任意だが、一つは要る。番号の照合は無い。応答は `{ camera }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 404 | `not_found` | シーンが無い、カメラがそのシーンに無い | 不可 | シーンを読み直す |
| 409 | `already_exists` | 同じシーンの別のカメラと同じ名前にする | 不可 | 名前を変える |
| 500 | `internal_error` | 変える項目が一つも無い (`{}`) | 不可 | 要求を直す |

| 入力・状況 | 期待結果 |
|---|---|
| `{ "fov": 45 }` | `fov` だけが変わる |
| 別のシーンのカメラの Id | 404 |

## layout.camera.delete

| 項目 | 内容 |
|---|---|
| 目的 | カメラを消す |
| 口 | `DELETE …/layouts/{lid}/cameras/{cid}` |
| 認可 | `owner`、`planner` |
| 副作用 | カメラの行を消す。戻せない |
| 使う相手 | 見つからなかった |

応答は `{ "ok": true }`。カメラが無くても 200 を返すので、出し直してよい。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | シーンが無い、別の project のシーン | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じカメラを二度消す | どちらも 200 |

## layout.widget.create

| 項目 | 内容 |
|---|---|
| 目的 | 画面に UI の部品を仮置きする |
| 口 | `POST …/layouts/{lid}/widgets` |
| 認可 | `owner`、`planner` |
| 副作用 | アクター、その属性 3 つ (`widget`、`label`、`action`)、配置を足す。名前が `UI` のドメインが無ければ、それも足す |
| 使う相手 | `browser` (ScreenFlow) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `widget` | 文字列 | 必須 | `button`、`label`、`list`、`input`、`image`、`tab`、`modal`、`custom` |
| `label` | 文字列 | 必須 | 1〜200 字。前後の空白は除く。空白だけなら `widget` の値になる |
| `action` | 文字列 | 任意 | `navigate`、`submit`、`toggle`、`none` (既定) |

応答は 201 `{ placement_id }`。位置は原点、`ordinal` は今の最大の次になる (同時に足すと同じ番号になることがある)。
要素、属性、配置は一つのトランザクションで書く。出し直すと二つ目ができる。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `proposal_layout_not_found` | シーンが無い、消されている、別の project のシーン | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| ボタンを一つ足す | 201。[`layout.read`](#layoutread) の配置が 1 件増える |
| 無いシーン | 400 `proposal_layout_not_found`。何も足さない |

## scene.document.read

| 項目 | 内容 |
|---|---|
| 目的 | 画面の設計の文書と、次の保存に使う番号を読む |
| 口 | `GET …/layouts/{lid}/scene-editor` |
| 認可 | 全役割 |
| 副作用 | なし。未保存のシーンを読んでも、文書は作らない |
| 使う相手 | `browser` |

要求の項目は無い。応答は `{ document, name, canEdit }`。`name` はシーンの名前、`canEdit` は `owner` と `planner` で真になる。

| `document` の項目 | 型 | 内容 |
|---|---|---|
| `canvas.revision` | 整数 | **保存の番号。** 0 は、まだ一度も保存していないことを示す。保存のたびに 1 増える |
| `canvas.frames`、`canvas.elements`、`canvas.transitions` | 配列 | 画面、要素、画面の中の遷移。形は [`scene.document.save`](#scenedocumentsave) の表 |
| `sources` | 配列 | 取り込んだ画像 (data URL) と構造情報 |
| `web`、`layers` | 任意 | DOM・CSS と、重ねるシーン。最後の保存で送らなかったなら、項目が無い |

- `canvas.revision` が 0 のときの `document` は、旧配置から毎回作る仮の文書で、画面は `legacy-frame` (1280 × 720) の一つ、
  `sources` と `transitions` は空になる。要素の Id は配置の Id、`dynamic.source` はアクターの Id。旧配置が 5000 件を超えると、
  `ordinal` の順で 5000 件までしか入らず、それを示す項目は無い。
- 番号が 1 以上なら、旧配置を変えても文書は変わらない。
- 画像を含むので、応答は 8 MiB ほどになることがある。一部だけを読む指定は無い。サービス間 transport に載せるときは、
  画像を分ける。
- 番号と大きさだけが要る相手には、[体系の組み立て](spec-structure.md#specstructurecompose)の `scene-detail` の `editor` が返す。
  その `revision` は `canvas.revision` と同じ番号である。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `scene_not_found` | シーンが無い、消されている、別の project のシーン | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 配置が 2 件あり、一度も保存していない | `revision` は 0、要素は 2 件 |
| 一度保存した後に読む | `revision` は 1。保存した内容と同じ |

## scene.document.save

| 項目 | 内容 |
|---|---|
| 目的 | 画面の設計の文書を、読んだ時の番号と照らし合わせて差し替える |
| 口 | `PUT …/layouts/{lid}/scene-editor` |
| 認可 | `owner`、`planner` |
| 副作用 | 文書を差し替え、番号を 1 上げる。変更の知らせを送る |
| 使う相手 | `browser` |
| 要求の大きさ | 8 MiB (超えると 413。500 ではない) |

**番号の扱い**

- `canvas` には、読んだ `canvas.revision` を `expected_revision` という名前に変えて入れる。`revision` を残すと、
  知らない項目として 400 になる。初めての保存では `0` を送る。
- 照合と書き込みは一つの SQL で行う。同じ番号の保存が二つ来ても、通るのは一つだけになる。
- 成功の応答は `{ document }` で、`document.canvas.revision` が `expected_revision + 1` になる。次の保存には、この番号を使う。
- **応答を受け取れなかった保存を、同じ番号で出し直すと 409 になる。** 前の保存が通っていたかどうかは、読み直して内容を比べる。
- ライブレビューの「シーンに反映」も同じ番号を 1 上げる。読んだ後に反映されれば、保存は 409 になる。
- シナリオの画面の `scene_ref.revision` は、この番号を指す。保存すると、前の番号を指すシナリオは古い扱いになる。

要求は `{ canvas, sources, web?, layers? }` で、どの段でも知らない項目を拒否する。**差し替えなので、`web` や `layers` を省くと、保存してあった分も消える。**

| 項目 | 必須 | 値域 |
|---|---|---|
| `canvas.expected_revision` | 必須 | 0 以上の整数 |
| `canvas.frames` | 必須 | 200 件まで。`id`、`name` (1〜200 字)、`description` (4000 字まで)、`states`、`x`、`y`、`width`、`height`、`viewport { width, height }`、`device?`、`scene_ref?` |
| `canvas.frames[].states` | 必須 | 50 件まで。`id`、`name` (1〜200 字)、`condition` (1000 字まで)、`content` (4000 字まで) |
| `canvas.frames[].device` | 任意 | `unspecified`、`desktop`、`mobile` |
| `canvas.frames[].scene_ref` | 任意 | `layout_id`、`frame_id`、`revision?` (0 以上の整数) |
| `canvas.elements` | 必須 | 5000 件まで。`id`、`frame_id`、`kind`、`label` (1〜300 字)、`x`、`y`、`width`、`height`、`sample_text` (null か 2000 字まで)、`dynamic`、`follow` |
| `canvas.elements[].kind` | 必須 | `box`、`text`、`button`、`input`、`image`、`list` |
| `canvas.elements[].dynamic` | 必須 (null 可) | `enabled` (真偽)、`source` (null か 500 字まで)、`update_condition` (null か 1000 字まで) |
| `canvas.elements[].follow` | 必須 (null 可) | `target_element_id`、`condition` (1〜1000 字) |
| `canvas.transitions` | 必須 | 2000 件まで。`id`、`from { frame_id, element_id (null 可) }`、`to_frame_id`、`trigger` (1〜1000 字)、`label` (1000 字まで) |
| `sources` | 必須 | 20 件まで。`id`、`frameId`、`fingerprint` (null か 100 字まで)、`image` (null か、PNG・JPEG・WebP の base64 の data URL で 3,000,000 字まで)、`runtime` (null か[構造情報](#構造情報))、`notes` (50 件まで、各 1000 字まで) |
| `web` | 任意 | `version` は 1、`variants` 200 件まで (各 `frameId` と、`nodes` 500 件まで)、`styles` 200 件まで。タグ、属性、CSS の一覧は `shared/web-scene.ts`、決まりは [web-scene-dom-css.md](../feature/web-scene-dom-css.md) |
| `layers` | 任意 | 200 件まで、一つの画面に 20 件まで。`id`、`frameId`、`layoutId`、`layoutFrameId` |

- 上に長さを書いていない Id は 1〜120 字。前後の空白は除く (`web` の中の Id は除かない)。
- `x` と `y` は -100000〜100000、`width` と `height` は 0 より大きく 100000 まで。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_scene` | 要求の形か、文書の中の参照が違う。下の表 | 不可 | 要求を直す |
| 400 | `scene_layer_self_reference` | 自分のシーンを重ねた | 不可 | 要求を直す |
| 400 | `unknown_scene_layer_layout` | 重ねるシーンが project に無い。`detail` は `{ layoutIds }`。消したシーンは通す | 不可 | 要求を直す |
| 404 | `scene_not_found` | シーンが無い、消されている、別の project のシーン | 不可 | 一覧を読み直す |
| 409 | `scene_revision_conflict` | 番号が違う。保存の途中でシーンか project が消された時も同じ | 不可 | 読み直し、編集を重ねてから出し直す |
| 413 | `scene_request_too_large` | 本文が 8 MiB を超える | 不可 | 画像を減らす |

`invalid_scene` の `detail` に入る、参照の誤りの語:

| 場所 | 語 (`:` の後は Id) |
|---|---|
| `canvas` | `duplicate_frame_id`、`duplicate_element_id`、`duplicate_transition_id`、`unknown_frame:`、`unknown_follow_target:`、`cross_frame_follow_target:`、`follow_cycle:`、`unknown_transition_frame:`、`unknown_transition_element:`、`transition_element_frame_mismatch:` |
| `sources` | `invalid_source_reference` (同じ `id` が二つ、無い `frameId`)、構造情報の `duplicate_node_id`、`unknown_parent`、`node_cycle` |
| `web` | `unknown_web_frame`、`duplicate_web_frame`、`duplicate_css_class`、`duplicate_dom_id`、`invalid_dom_tree`、`void_element_text`、`text_node_attributes`、`unsafe_css_value` |
| `layers` | `duplicate_scene_layer:`、`unknown_scene_layer_frame:`、`duplicate_scene_layer_target:`、`too_many_scene_layers:` |

### 文書の状態

| 現在状態 | 操作・事前条件 | 処理と副作用 | 遷移先 | 応答・エラー | 再実行・復旧 |
|---|---|---|---|---|---|
| 未保存 (番号 0) | 保存。`expected_revision` が 0 | 文書を作る | 保存済み (番号 1) | 200 `{ document }` | 同じ番号の二度目は 409 |
| 未保存 (番号 0) | 保存。`expected_revision` が 1 以上 | 無し | 変更なし | 409 `scene_revision_conflict` | 読み直す |
| 保存済み (番号 n) | 保存か、ライブレビューの反映。番号が n | 文書を差し替える | 保存済み (番号 n + 1) | 200 | 同じ番号の二度目は 409 |
| 保存済み (番号 n) | 保存か、ライブレビューの反映。番号が n でない | 無し | 変更なし | 409 `scene_revision_conflict` | 読み直し、編集を重ねて出し直す |
| どちらも | シーンを消す | 文書は残す | 読み書きできない | 読みと書きは 404 `scene_not_found` | 戻す API は無い |

未保存に戻す操作と、前の番号の文書を読む操作は無い。

### 構造情報

`sources[].runtime` と、[画像の解析](#sceneimageanalyze)の `runtime` に使う、実行中の画面のノードの記録。知らない項目を拒否する。

| 項目 | 型 | 値域 |
|---|---|---|
| `version` | 整数 | 1 |
| `source` | 文字列 | 1〜500 字 |
| `capturedAt` | 文字列 | 時差の付いた日時 (`Z` か `+09:00` など) |
| `viewport` | `{ width, height }` | 0 より大きく 100000 まで |
| `nodes` | 配列 | 1〜200 件。`id`、`parentId` (null 可)、`label` (1〜300 字)、`kind` (要素と同じ 6 つ)、`bounds { x, y, width, height }` (`x` と `y` は 0〜100000)、`ontologyRef` (null か 500 字まで)、`sampleText` (null か 2000 字まで) |

| 入力・状況 | 期待結果 |
|---|---|
| 未保存のシーンを、`expected_revision: 0` で保存する | 200。`canvas.revision` は 1 |
| 二人が番号 3 で読み、続けて保存する | 先の保存は番号 4 になる。後の保存は 409 で、先の内容は残る |
| 同じ要求をもう一度送る | 409。文書は一度目のまま |
| `layers` のある文書を、`layers` を省いて保存する | 200。`layers` は消える |

## scene.part.list

| 項目 | 内容 |
|---|---|
| 目的 | シーンに付いた仕様が求める部品を読む。LLM は使わない |
| 口 | `GET …/layouts/{lid}/scene-editor/required-parts` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

シーンに直に付いた仕様と、置いたアクターに付いた仕様から、その仕様が指すアクターを返す。廃止 (`obsolete`) と、
優先度が `wont` の仕様は除く。応答は配列そのもので、`{ id, label, shape, spec }[]`。`id` はアクターの Id、`spec` は「番号 表題」。
同じアクターでも、仕様ごとに 1 行になる。件数の上限は無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `scene_not_found` | シーンが無い、消されている、別の project のシーン | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 仕様一つが、シーンとアクター一つを指す | 1 行 |
| 仕様が付いていないシーン | `[]` |

## scene.part.suggest

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面を作る人が、シーンの仕様の本文から、置くべき部品の案を LLM に出させる |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | なし。案を保存しない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 135000。`after` でつながる単位の上限 (5 + 125 秒) に、終わりの 5 秒を足した |
| `retainMs` | 3600000 |
| `durable` | `false`。副作用が無いので、失われたら新しい `chain` でやり直す |
| `cancel` | `cooperative`。LLM の子プロセスを止める |
| 同時に進める数 | project ごとに 1、サービス全体で 4。どちらも [`scene.image.analyze`](#sceneimageanalyze) と同じ枠。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `scene` | Id | 必須 | その project の、消していないシーン |

### チェーンの形

```text
scene-parts
├─ specs                       読む仕様を返す
└─ suggestions   after specs   部品の案を返す (LLM)
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `specs` | - | 必須 | `total:整数, items:{ id:Id, code:文字列, title:文字列 }[] (200 件まで)` | `material-too-large` (再試行不可。資料が 120,000 字を超える) | 自分 | DB の読み取り。上限 5 秒 |
| `suggestions` | `specs` | 必須 | `items:{ id:Id, label:文字列, shape, specId:Id, code:文字列, evidence:文字列 }[] (100 件まで), dropped:整数` | [LLM の共通の理由](api/README.md#チェーンの-api)。案が 100 件を超えるか、形が違うときは `llm-bad-output`。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 |

- 深さは 2、単位の数は 3。
- 仕様が無ければ、LLM を呼ばずに、`suggestions` を空の一覧で成功にする。
- `evidence` が仕様の表題か本文にそのまま出てこない案は捨て、数を `dropped` に入れる (今は、捨てたことが分からない)。
- `id` は `suggested-` と、`label` の SHA-256。同じ名前の案は、違う仕様からでも同じ `id` になる。
- `shape` は `text`、`image`、`button`、`input`、`listbox`、`box`。
- 結果は案である。画面に置くのは人の操作で、記録は [`scene.document.save`](#scenedocumentsave) で行う。
- **LLM を待つ間は、DB の接続を持たない。** 仕様を読み終えたら返す。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。形は `{ suggestions:整数, dropped:整数 }` で、案そのものは `suggestions` の単位の `result` で受け取る。
要求の拒否は [チェーンの共通の code](api/README.md#チェーンの-api) を使い、シーンが無ければ `PF_NOT_FOUND`。根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| 仕様の無いシーン | 1 秒以内に `succeeded`。LLM を呼ばない |
| LLM に 20 秒かかる | 1 秒で `pending`。`specs` の結果が入っている。案は push で届き、根が `succeeded` になる |
| LLM の出力が JSON でない | `suggestions` は `llm-bad-output`、根は `failed`。`specs` の結果は残る |
| LLM の途中で取り消す | 子プロセスが止まり、根は `cancelled` |
| LLM を待つ間に DB の接続を数える | この仕事が持つ接続は 0 |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/layouts/{lid}/scene-editor/suggest-parts`。本文は読まない。LLM が終わるまで答えず、`{ id, label, shape, spec }[]` を 200 で返す。`spec` は「番号「根拠」」の文字列。待つ間、DB の接続と HTTP の作業スレッドを一つずつ持つ |
| 今のエラー | 400 `scene_specs_too_large`、404 `scene_not_found`、413 `scene_request_too_large`、429 `scene_analysis_busy`、`llm_busy`、502 `llm_failed`、`llm_output_too_large`、`llm_no_json`、`llm_bad_json`、`invalid_part_suggestions`、503 `llm_unavailable`、`llm_spawn_failed`、504 `llm_timeout` |
| 今の相手 | 画面 (`web/src/components/scene-editor/SceneSuggestions.tsx`)。応答の待ちに期限は無い |
| 変わること | 読む仕様が先に見える。502 と 504 が無くなり、単位の失敗として届く。`spec` の文字列は `specId`、`code`、`evidence` に分かれる |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## scene.image.analyze

### 基本

| 項目 | 内容 |
|---|---|
| 目的 | 画面を作る人が、ゲームのキャプチャから、画面と要素の配置の案を LLM に出させる |
| 口 | サービス間 transport (番号は未割り当て)。画面への運び方は未確定 |
| 認証と認可 | service の資格と、対象の project で `owner` か `planner` の利用者の証明 |
| 副作用 | なし。画像も案も保存しない |
| 使う相手 | `browser` |
| `waitMs` | 1000 |
| `timeoutMs` | 130000。`candidates` の上限 (125 秒) に、案を分けて返す分と終わりの 5 秒を足した |
| `retainMs` | 3600000。画像は保持しない |
| `durable` | `false`。副作用が無いので、失われたら新しい `chain` でやり直す |
| `cancel` | `cooperative`。LLM の子プロセスを止める |
| 同時に進める数 | project ごとに 1、サービス全体で 4。どちらも [`scene.part.suggest`](#scenepartsuggest) と同じ枠。超えたら `CHAIN_BUSY` |

### 要求

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `project` | Id | 必須 | 登録済みの project |
| `scene` | Id | 必須 | その project の、消していないシーン |
| `image` | bytes | 必須 | 1〜2,097,152 bytes。先頭の署名が `mime` と合う |
| `mime` | 文字列 | 必須 | `image/png`、`image/jpeg`、`image/webp` |
| `runtime` | map | 任意 | 同じ画面の[構造情報](#構造情報)。JSON にして 600,000 字まで |

画像がフレームに収まるかどうかは、transport の `length` の上限 (未確定) で決まる。収まらない値になったら、画像を先に預けて
番号で指す形に変える。

### チェーンの形

```text
scene-image
└─ candidates                  画像を解析する (LLM)
   └─ candidate × 案の数 (上限 8、並列)   案を一つずつ返す
```

| 単位 | `after` | 必須 | 結果 | 失敗の理由 | 実行する所 | 目安の時間 |
|---|---|---|---|---|---|---|
| `candidates` | - | 必須 | `items:{ label:文字列, confidence:0〜1 の数, elements:整数 }[] (1〜8 件)` | [LLM の共通の理由](api/README.md#チェーンの-api)。出力が 5 MiB を超えると `llm-failed`。形が違う、要素が別の画面や無い要素を指すと `llm-bad-output`。残る副作用は `none` | 自分 (`claude` の子プロセス) | 計っていない。上限 120 秒 + 後始末 5 秒 |
| `candidate`。`key` は `1` からの番号 | - | 任意 | `label, confidence, frame, elements (500 件まで), notes (50 件まで)` | `result-too-large` (再試行不可。一つのフレームに収まらない) | 自分 | 案を分けるだけ。上限 2 秒 |

- 深さは 3、単位の数は最大 10。
- `frame` と `elements` の形は `scene.document.save` の表と同じ。`frame` の `device` と `scene_ref` は無い。
- 案の Id は LLM が付けた文字列なので、`key` には使わず、並びの番号を使う。
- 構造情報を渡したときは、そこに無いノードを指す `dynamic.source` を `null` にし、そのことを `notes` に足す (50 件まで)。
- 結果は案である。取り込みは人の操作で、記録は [`scene.document.save`](#scenedocumentsave) で行う。
- **LLM を待つ間は、DB の接続を持たない。** 権限とシーンを確かめたら返す。

### 応答とエラー

`data` は `succeeded` のときだけ入れる。

| 項目 | 型 | 内容 |
|---|---|---|
| `fingerprint` | 文字列 | `sha256:` と、画像の SHA-256 |
| `candidates` / `failedCandidates` | 整数 | 返せた案と、返せなかった案の数 |

画像、`mime`、`runtime` の誤りは、受け付ける前に `PF_INVALID_ARGUMENT` で拒否する。ほかの拒否は
[チェーンの共通の code](api/README.md#チェーンの-api) を使い、シーンが無ければ `PF_NOT_FOUND`。根の失敗は `child-failed`。

### 状態と受け入れケース

固有の状態は無い。受付、読み直し、取消、期限は
[チェーンの仕様](https://github.com/LUDIARS/AIFormat/blob/main/protocol/stateful-process-chain.md#状態と操作)に従う。

| 入力・状況 | 期待結果 |
|---|---|
| `candidates` の代役が 0.1 秒で、案を一つ返す | `succeeded` の応答一つ。push は無い |
| LLM に 40 秒かかり、案が二つある | 1 秒で `pending`。案の一覧と、二つの案が push で届き、根が `succeeded` になる |
| 案の要素が、無い画面を指す | `candidates` は `llm-bad-output`、根は `failed`。`effect` は `none` |
| 案の一つが大きすぎる | その `candidate` だけが `failed`、根は `succeeded`。`failedCandidates` は 1 |
| PNG と書いて、別の形式の bytes を送る | `PF_INVALID_ARGUMENT`。LLM を呼ばない |
| 同じ project で二つ目を出す | `CHAIN_BUSY`。一つ目は続く |

### 切り替え

| 項目 | 内容 |
|---|---|
| 今の口 | `POST …/layouts/{lid}/scene-editor/analyze`。`multipart/form-data` の `image` (ファイル) と `runtime` (JSON の文字列。ファイルは不可)。LLM が終わるまで答えず、`{ fingerprint, candidates }` を 200 で返す。待つ間、DB の接続と HTTP の作業スレッドを一つずつ持つ |
| 今のエラー | 400 `image_required_max_2mb` (無い、2 MiB を超える)、`image_size_out_of_range` (空)、`unsupported_image_type`、`image_signature_mismatch`、`invalid_runtime`、404 `scene_not_found`、413 `scene_request_too_large` (8 MiB を超える)、429 `scene_analysis_busy`、`llm_busy`、502 `llm_failed`、`llm_output_too_large`、`llm_bad_json`、`llm_bad_image_layout`、503 `llm_unavailable`、`llm_spawn_failed`、504 `llm_timeout` |
| 今の相手 | 画面 (`web/src/components/scene-editor/SceneImport.tsx`)。応答の待ちに期限は無い |
| 変わること | 1 秒で受付が分かり、取り消せる。502 と 504 が無くなり、単位の失敗として届く。案は一つずつ届く |
| 並べて動かす間 | 画面を新しい口に替えるまで今の口を残す。消すのは、呼び出しが無くなったことを確かめ、人が許した後 |

## scene.map.read

| 項目 | 内容 |
|---|---|
| 目的 | 遷移図に出す、全シーンと、その仕様、遷移、位置を読む |
| 口 | `GET …/scene-map` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

応答は `{ scenes, unplacedSpecs, canEdit }`。中身と並びの決まりは [scene-map.md](../feature/scene-map.md) の PF-MAP-1〜4 と「API」にある。

- `scenes[]` は `id, name, description, kind, isDefault, imported, specs, outgoing, incomingCount, position, hasCapture`。
  `position` は、保存していなければ `null`。
- `specs[]` と `unplacedSpecs[]` は、`shared/project-home.ts` の型 (`id, code, title, status, priority`) より多く、
  本文や契約を含む仕様の行の全部を返す。二つのシーンに置いた仕様は、二度入る。
- 件数の上限もページの指定も無い。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| シーンに直に付け、置いたアクターにも付けた仕様 | そのシーンに 1 回だけ出て、`via` は `scene` |
| 行き先のシーンを消した遷移 | `outgoing` に出ない |

## scene.map.position.update

| 項目 | 内容 |
|---|---|
| 目的 | 遷移図の上の、シーンの位置をまとめて保存する |
| 口 | `PUT …/scene-map/positions` |
| 認可 | `owner`、`planner` |
| 副作用 | 送ったシーンの位置を、一つのトランザクションで書く。送らなかったシーンの位置は残る (差し替えではない) |
| 使う相手 | `browser` |
| 要求の大きさ | 64 KiB |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `positions` | 配列 | 必須 | 1〜500 件。`layoutId` は重ならない |
| `positions[].layoutId` | 文字列 | 必須 | 1〜120 字。project の、消していないシーン |
| `positions[].x`、`positions[].y` | 数 | 必須 | -100000〜100000 |

知らない項目は拒否する。応答は `{ saved }` (件数)。番号の照合は無く、後から書いた方が残る。同じ要求を出し直してよい。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_scene_positions` | 要求の形が違う、同じシーンが二度 | 不可 | 要求を直す |
| 400 | `unknown_scene` | シーンが無い、消されている | 不可 | 遷移図を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 3 件のうち 1 件が無いシーン | 400 `unknown_scene`。何も保存しない |
| 501 件を送る | 400 `invalid_scene_positions` |

## scene.capture.read

| 項目 | 内容 |
|---|---|
| 目的 | 遷移図に出す、シーンのキャプチャの画像を読む |
| 口 | `GET …/scene-map/scenes/{lid}/capture` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` |

保存した文書の `canvas.frames` の順で、画像のある最初の画面の画像を返す。応答は画像そのもので、`content-type` は
`image/png`、`image/jpeg`、`image/webp` のどれか。大きさは 2.25 MB ほどまで。消したシーンの画像も返す。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `capture_not_found` | 文書を保存していない、画像が無い、シーンが無い | 不可 | `scene.map.read` の `hasCapture` が真のシーンだけを読む |

| 入力・状況 | 期待結果 |
|---|---|
| 二つ目の画面にだけ画像がある | 二つ目の画面の画像 |
| 一度も保存していないシーン | 404 `capture_not_found` |

## transition.list

| 項目 | 内容 |
|---|---|
| 目的 | シーンの間の遷移を読む |
| 口 | `GET …/transitions` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | `browser` (ScreenFlow) |

`from_layout_id` を付けると、そのシーンから出る遷移だけになる。応答は `{ items }` で、遷移の行を `ordinal` の順に並べる。
件数の上限は無い。端のシーンを消した遷移も返す。固有のエラーは無い。

| 入力・状況 | 期待結果 |
|---|---|
| 無いシーンを `from_layout_id` に入れる | `items` は空 |
| 行き先のシーンを消した後 | その遷移も出る |

## transition.read

| 項目 | 内容 |
|---|---|
| 目的 | 遷移を一つ読む |
| 口 | `GET …/transitions/{tid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | 見つからなかった |

応答は `{ transition }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | 遷移が無い、別の project の遷移 | 不可 | 一覧を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 今ある遷移の Id | 200。`version` に、変更に使う番号が入る |
| 消した遷移の Id | 404 |

## transition.create

| 項目 | 内容 |
|---|---|
| 目的 | シーンの間に遷移を付ける |
| 口 | `POST …/transitions` |
| 認可 | `owner`、`planner` |
| 副作用 | 遷移を一つ足す |
| 使う相手 | `browser` (ScreenFlow) |

| 項目 | 型 | 必須 | 値域 |
|---|---|---|---|
| `from_layout_id`、`to_layout_id` | 文字列 | 必須 | project の、消していないシーン。同じシーンでもよい |
| `source_object_id` | 文字列か null | 任意 | 起点の**配置**の Id (アクターの Id ではない)。`from_layout_id` のシーンにある物。無ければ画面が起点 |
| `trigger` | 文字列 | 任意 | `tap` (既定)、`submit`、`timeout`、`event:` と `[A-Za-z0-9_.-]` 1〜80 字 |
| `condition` | 文字列 | 任意 | 500 字まで。既定は空 |
| `label` | 文字列か null | 任意 | 200 字まで |
| `ordinal` | 整数 | 任意 | 0 以上。既定は 0 |

応答は 201 `{ transition }`。同じ遷移は一つしか作れない。起点の配置があるときは `source_object_id` と `condition` の組、
無いときは `from_layout_id`、`trigger`、`condition` の組で見分ける。**配置が起点の場合、`trigger` だけが違う二つ目は作れない。**

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `bad_body` | 要求の形が違う | 不可 | 要求を直す |
| 400 | `from_layout_not_in_project`、`to_layout_not_in_project` | シーンが無い、消されている、別の project | 不可 | 一覧を読み直す |
| 400 | `source_object_not_found` | 配置が無い | 不可 | シーンを読み直す |
| 400 | `source_object_not_on_from_layout` | 配置が別のシーンにある | 不可 | 要求を直す |
| 409 | `transition_exists` | 同じ遷移がある | 不可 | 今ある遷移を使う |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ要求を二度送る | 二度目は 409。遷移は一つ |
| 同じ配置から、`tap` と `submit` の二つを付ける (条件は空) | 二つ目は 409 `transition_exists` |

## transition.update

| 項目 | 内容 |
|---|---|
| 目的 | 遷移の端、きっかけ、条件、名前、順番を変える |
| 口 | `PATCH …/transitions/{tid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 遷移の行を書き、`version` を 1 上げる |
| 使う相手 | 見つからなかった |

要求は `version` (1 以上の整数、必須) と、`transition.create` の項目 (すべて任意)。`source_object_id` に `null` を送ると、
画面が起点になる。応答は `{ transition }`。

- 同じ番号の変更が同時に届いても、200 になるのは一つだけ。ほかは 409 になる。
- 端を変えない要求でも、端のシーンを調べ直す。端のシーンを消した遷移は変えられない。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | 遷移が無い、別の project の遷移 | 不可 | 一覧を読み直す |
| 409 | `version_mismatch` | 番号が違う。`detail` は `{ current }` | 不可 | 読み直して出し直す |

ほかに `transition.create` のすべてのエラーを返す。

| 入力・状況 | 期待結果 |
|---|---|
| 今の番号と `label` を送る | `label` が変わり、`version` が 1 上がる |
| 古い番号を送る | 409 と今の番号。何も変わらない |

## transition.delete

| 項目 | 内容 |
|---|---|
| 目的 | 遷移を消す |
| 口 | `DELETE …/transitions/{tid}` |
| 認可 | `owner`、`planner` |
| 副作用 | 遷移の行を消す。戻せない |
| 使う相手 | `browser` (ScreenFlow) |

番号は取らない。応答は `{ "ok": true }`。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 404 | `not_found` | 遷移が無い、別の project の遷移 | 不可 | 消えていれば不要 |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ遷移を二度消す | 二度目は 404 |

## unity.scene.spec.list

| 項目 | 内容 |
|---|---|
| 目的 | Unity の拡張が、開いているシーンに結んだ仕様と、project の未処理の断片を読む |
| 口 | `GET …/unity-scene-specs/{guid}` |
| 認可 | 全役割 |
| 副作用 | なし |
| 使う相手 | Unity の拡張 (15 秒待つ) |

`{guid}` は Unity のアセットの GUID (16 進 32 桁、すべて 0 は不可)。大文字は小文字にそろえる。登録していない GUID でも 200 を返す。
`limit` と `offset` は断片だけに効き、整数に限る。応答:

| 項目 | 内容 |
|---|---|
| `projectId`、`sceneGuid` | 要求の値。`sceneGuid` は小文字 |
| `bindings` | `{ specId, scenePath }[]`。消した仕様の結び付けも残る |
| `specs` | 結んだ仕様のうち、消していない物。`{ id, code, title, description, version, projectVersion, status, acceptance, measurements, contracts, implementation }[]`。後ろの 4 つは、表示用の文字列の配列 |
| `fragments` | project の未処理の断片。`{ id, content, implementationState }[]`。新しい順。**シーンでは絞らない** |
| `hasMore` / `canEdit` | 断片の続きがあるか / `owner` と `planner` で真 |

`bindings` と `specs` に件数の上限は無い。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_page` | `limit` か `offset` が整数でない | 不可 | 要求を直す |
| 400 | `invalid_scene_guid` | GUID の形が違う | 不可 | シーンを保存し、GUID を取り直す |

| 入力・状況 | 期待結果 |
|---|---|
| 結んだ仕様を消した後 | `bindings` に残り、`specs` には出ない |
| 結んでいないシーン | `bindings` と `specs` は空。`fragments` は出る |

## unity.scene.spec.bind

| 項目 | 内容 |
|---|---|
| 目的 | Unity のシーンに仕様を結ぶ |
| 口 | `PUT …/unity-scene-specs/{guid}/{specId}` |
| 認可 | `owner`、`planner` |
| 副作用 | 結び付けを足す。もう有れば `scenePath` を書き直す。`audit_log` には残らず、変更の知らせも送らない |
| 使う相手 | Unity の拡張 (`Origin` を自分で付ける) |
| 要求の大きさ | 8 KiB |

要求は `scenePath` (必須、1〜1024 字)。`Assets/` か `Packages/` の下の `.unity` で、大文字と小文字は区別しない。空の段、`.`、`..`、`\`、
制御文字を含む物は拒否する。知らない項目も拒否する。応答は `{ "ok": true }`。同じ要求を出し直してよい。
パスは結び付けごとに持つので、シーンを動かしたら、仕様ごとに結び直すまで古いパスが残る。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_scene_path` | 要求の形が違う (`detail` は無い) | 不可 | 要求を直す |
| 400 | `invalid_scene_guid` | GUID の形が違う | 不可 | GUID を取り直す |
| 404 | `spec_not_found` | 仕様が無い、消されている、別の project の仕様 | 不可 | 仕様を読み直す |
| 409 | `spec_version_conflict` | 確かめた直後に仕様が消された | 不可 | 仕様を読み直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ仕様を、違うパスで二度結ぶ | 結び付けは一つ。パスは後の物 |
| `Assets/../a.unity` | 400 `invalid_scene_path` |

## unity.scene.spec.unbind

| 項目 | 内容 |
|---|---|
| 目的 | Unity のシーンから仕様を外す |
| 口 | `DELETE …/unity-scene-specs/{guid}/{specId}` |
| 認可 | `owner`、`planner` |
| 副作用 | 結び付けを消す。仕様は変えない。`audit_log` には残らず、変更の知らせも送らない |
| 使う相手 | Unity の拡張 (`Origin` を自分で付ける) |

応答は `{ "ok": true }`。結び付けが無くても 200 を返すので、出し直してよい。

| 状態 | `error` | 条件 | 再試行 | 復旧 |
|---|---|---|---|---|
| 400 | `invalid_scene_guid` | GUID の形が違う | 不可 | GUID を取り直す |

| 入力・状況 | 期待結果 |
|---|---|
| 同じ仕様を二度外す | どちらも 200 |
