---
title: 画面の口 (praeforma-front/1)
type: interface
service: praeforma
domain: declared-frontend
status: current
---

# 画面の口 (praeforma-front/1)

MONAD の画面 ([../feature/declared-frontend.md](../feature/declared-frontend.md)) が、操作を名前で呼ぶ口。形は AIFormat の `FORMAT_SCREEN.md` §7 に従う。
実装は `native/src/pf/areas/a13_frontend/` で、C++ 版だけにある。今の HTTP の API はそのまま残る。

| 道 | 中身 |
|---|---|
| `GET /ui/` と `/ui/<ファイル>` | 外枠、レンダラ、宣言 (`declarations.json`)、操作の一覧 (`operations.json`)。個人用モードだけが配る。値は埋め込まない |
| `POST /ui/v1/connect` | `{ contract }` を送り、`session` と、使える操作 (`reads` `writes` `humans`) を受ける |
| `POST /ui/v1/sync` | `{ session, reads: [{ key, op, input? }], known? }`。12 件まで。前の印 (`known`) と同じなら `same` だけが返る |
| `POST /ui/v1/act` | `{ session, requestId, op, input }`。同じ `requestId` は 1 回しか行わない |
| `POST /ui/v1/close` | `{ session }` |

- 認証は今の API と同じ包みで行う。個人用モードは、Praeforma の画面の `Origin` だけを受ける。複数人モードは `Authorization: Bearer` の token が要る。
- 接続は 60 分使わなければ終わる。呼べるのは続けて 60 回、その後は 1 秒に 2 回まで。本文は 64 KiB まで。
- プロジェクトの役割は操作ごとに確かめる。読むのは全役割、書くのは owner、planner、designer。断りは `role_required`。
- CSP は `script-src 'self'`。シーンを描く枠 (`preview.html`) は、`connect-src` を持たず、どこへも通信できない。

## 操作

名前、段、入力と答えの形は [`ui/interface/praeforma.operations.json`](../../ui/interface/praeforma.operations.json) にある。**手で書かず、C++ の操作の表から作る。** 食い違えばテストが落ちる。

```bash
PF_WRITE_OPERATIONS=1 build-native/praeforma_native_test_declared_scenes   # 表を変えた後に書き直す
```

| 段 | 操作 |
|---|---|
| `read` | `projects.list` `ux.show` `principles.list` `specs.list` `specs.show` `fragments.list` `scenes.services` `scenes.list` `scenes.show` `talk.show` `talk.proposals` `revisions.moves` |
| `write` | `ux.stage.save` `ux.stage.move` `principles.save` `specs.follow` `specs.unfollow` |
| `human` | `ux.stage.remove` `principles.adopt` `principles.reopen` `principles.retire` `principles.remove` |

- 修正指摘の移動は、既存のプロジェクト閲覧権限と配置指摘の反映判定を使う。反映する操作ではない。画像・属性・反映者を返さず、現在の版、前後の値、差、反映済みかと理由だけを返す。
- 会話の 2 操作は明示された `project` と対象を必須とし、既存の会話台帳を読む。会話の表示項目と提案の番号・採否だけを返す。採用・新規会話を実行しない。
- その他の操作で `project` を省くと、見てよい中で最後に動いたプロジェクトになる。
- 直す操作に `revision` を付けると、ほかの人が先に変えていた時に `changed_by_other` で断る。
- 個人の画面 (Praeforma の外で動く画面) から、この口は使えない。使わせる時は、登録、許可、短い資格を先に作る。
