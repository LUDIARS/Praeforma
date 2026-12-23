# C++ 移行 07: Anatomia 突合、ドメイン定義の保存、Unity のシーン要件

正本は [anatomia-scene-proposals.md](../../feature/anatomia-scene-proposals.md)・[domain-definition-links.md](../../feature/domain-definition-links.md)・[unity-editor-instructions.md](../../feature/unity-editor-instructions.md)。挙動は Node 版をそのまま写した。

## 移した経路

| 経路 | C++ (`native/src/pf/areas/a07_anatomia/`) |
|---|---|
| `GET /anatomia/domains`、`GET /anatomia/scene-proposals`、`POST /anatomia/match` | `anatomia_routes.cpp`、候補への変換は `scenes.cpp` |
| `PUT /domain-definitions/:did` | `domain_definition_save.cpp` |
| `GET /unity-scene-specs/:guid`、`PUT`・`DELETE /unity-scene-specs/:guid/:specId` | `unity_scene_specs.cpp`、仕様の要件は `planning_requirements.cpp` |

7 経路とも転送の表 (`server/src/lib/native-routes/07-anatomia.ts`) に載せた。Anatomia を待つのは 15 秒までで、転送の打ち切り (30 秒) に収まる。背景処理は無い。

`planning_requirements.cpp` は `lib/planning-requirements.ts` の全体で、Notion 同期 (04) も同じ関数を使う。04 と両方が入るときに 1 つにそろえる。

## 分かったこと

- 定義の保存は 版 → 場面 → ドメインの種類 → Anatomia の目録 の順に確かめ、保存の SQL でも版と場面をもう一度見る。目録を待つ間に版が進んだとき・場面が消えたときは 409 `domain_definition_changed_or_scene_unavailable`。
- 分類が未定義のドメインでも、今と同じ `anatomiaDomain` を送る保存は通る。
- Anatomia を待つ間は DB の接続を持たない (Node 版も問い合わせごとに借りて返す)。
- `suggestLayoutKind` は、2 つ目の正規表現に当たっても当たらなくても `ui-2d` を返す。由来 (`origin`) は結果に影響しない。
- `/unity-scene-specs` の本文の上限 (8192 バイト) は、役割の後、project の存在の前に見る。超えると 500。読み取りには効かない。
- シーンのパスの正規表現の `.` は U+2028・U+2029 に当たらない。`i` は ASCII だけに効く (`ſ`・`K` は当たらない)。
- 保存済みの計測が JSON 文字列 `"null"` のときは 500、JSON の `null` のときは空として読む。
- 削除済みの project でも `/anatomia` と定義の保存は動く。`/unity-scene-specs` は 404。

## 残した差

どれも共用の部品にあり、この範囲だけでは直していない。

| 差 | Node 版 | C++ 版 |
|---|---|---|
| Anatomia が応答の本文の途中で切ったとき | 502 `anatomia_bad_payload` | 502 `anatomia_unreachable` |
| 応答の頭が届いた後の時間切れ | 本文は待ち続ける (時計は頭で止まる) | 全体で 15 秒 |
| 応答が 16 MiB を超えるとき | 読む | 502 `anatomia_unreachable` |
| Anatomia へ送る `accept` | `*/*` (fetch の既定) | 送らない |
| 複数人モードで、`/unity-scene-specs`・`/domain-definitions` の下の無いパスに token 無しで来たとき | 401 | 404 |

## 検査

- `native/tests/parity/suites/07-anatomia.mjs`: 一致・部分一致・説明に含む・結び付け済み、代役の 404・500・HTML・`null`・形の違い・切断・転送、未設定、repo の未設定、版の衝突、別 project と削除済みの場面、待つ間の競合、ページ送り、Unity の `SceneRequirementsApi.cs` と同じ形の要求 (個人用と Authorization 付き)、7 種類の人 (token 無し・メンバーでない人・各 role)。最後に表・`audit_log`・代役が受けた要求を比べる。
- `native/tests/areas/07_anatomia_tests.cpp`: 候補への変換と入力の検査を Node で作った期待値 (`fixtures/07-anatomia.json`、作るのは `native/tools/gen-07-anatomia-fixtures.mjs`) と比べる。時間切れもここで見る。

## 確かめていないこと

- 本物の Anatomia と、Unity エディタの実機。Unity は C# の要求の組み立てを読んで同じ形を送っただけ。
- Windows でのビルドと実行。
