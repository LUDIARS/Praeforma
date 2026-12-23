# C++ 移行 段5-01: 複数人モードの認証、projects / members の書き込み

共通の決まりは [00-foundation.md](00-foundation.md)。Node 版の正本は `server/src/routes/projects.ts` と `server/src/auth/paseto.ts`。

## 移したもの

| 経路 | 役割 | C++ |
|---|---|---|
| `POST /api/projects` | 認証だけ | `a01_auth_projects/projects.cpp` |
| `PATCH・DELETE /api/projects/{pid}` | owner | 同上 |
| `POST /api/projects/{pid}/members` | owner | 同上 |
| `PATCH・DELETE /api/projects/{pid}/members/{mid}` | owner | 同上 |

PASETO の検証 (`paseto.*`) は土台で入れたものをそのまま使い、この範囲では変えていない。

## 確かめたこと

| 検査 | 中身 |
|---|---|
| `suites/01-auth-projects.mjs` | 個人用 (Node・C++ 直・転送) と複数人 (Node・C++ 直)。検査エラー、409、別の project のメンバー、役割を落とした後、削除後、最後の owner が抜けた後。通らない token 23 種と通る token 8 種。最後に 3 つの表を比べる |
| `suites/01-roles.mjs` の matrix | 移し済みの全経路を、token 無し・メンバー外・6 つの役割で 1 回ずつ。転送の表 (`core.ts`・`01-auth-projects.ts`) にあって手順に無い経路があれば失敗する |
| `suites/01-roles.mjs` の actors | 役割の違う人が実際に書き、`*_by`・`user_id` の列、版の記録の `actor`、`audit_log` の利用者を比べる |
| ctest `a01_projects` | DB が無いときの順番 (認証 → 500 `db_unavailable` → 本文)、`anatomia_repo` の形 (期待値は `native/tools/gen-01-projects-fixtures.mjs`)、Cernere に繋がらない起動 |

## 分かったこと

- 作成はトランザクションではない (project → members → audit → 読み直し)。C++ も同じ。
- `PATCH`・`DELETE` は削除済みの project にも効く。`DELETE` を繰り返すと `deleted_at` が新しくなる。最後の owner も自分を外せ、その project は誰も変えられなくなる。`default_layout_id` は存在を確かめない。どれも Node 版のまま写した。
- token の `role` は Cernere での役割で、project の役割には使わない。`display_name` の無い token で作ると、メンバーと audit の表示名は null になる。
- 仕様の版の記録の id (`md5(random())`) と、オーバーレイの版 (id と時刻を含む sha256) は構成ごとに変わる。後者は同じ DB を読む Node 版の応答と 1 バイトも違わないことを確かめてから伏せる。

## 残した差

- 名前などに NUL (`\u0000`) があると、Node 版は Postgres が拒んで 500。C++ の `db::Statement` は値を C 文字列で渡すので、NUL の後ろが黙って落ちて成功していた。この範囲の 6 経路は、渡す前に確かめて 500 にした (`projects.cpp` の `db_text`。仮)。**ほかの移し済みの経路には残っている。** `db/pg.cpp` の `Statement::set` で拒めば全部そろい、仮の関数は消せる。
- 対にならないサロゲートのエスケープ (`"\ud800"`) は C++ が読むときに U+FFFD にするので、列の値は同じだが、jsonb に入る所で違う。Node 版は audit の meta に入ると audit だけ失敗して残らず、`platforms` に入ると 500。C++ はどちらも U+FFFD で保存する (`js_parse.hpp` にある既知の差)。
- 個人用モードの転送で、パスの末尾が `%20` や `%00` のとき、Node の転送 middleware が解いたパスから URL を作り直すので末尾が落ちる。直につないだときは起きない。段6 で転送ごと無くなる。

## 確かめていないこと

- 本物の Cernere が出す token。代役と、npm `paseto` で作った token だけを使った。
- 公開鍵の 6 時間ごとの取り直しを実時間では待っていない (取り直しの部品のテストは Portus にある)。
- 同じ利用者を同時に 2 回追加したときの一意制約の 500。順番が決まらないので突き合わせに入れていない。
- Windows。
