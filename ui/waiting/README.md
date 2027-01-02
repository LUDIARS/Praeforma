# Praeforma の画面の宣言 (載せ替え待ち)

React (`web/`) にだけある画面を、MONAD の画面の宣言に書いた物です。画面を**シーン**、使い回す部品を**パーツ**に分けて JSON で書きます。書式は AIFormat の [`FORMAT_SCREEN.md`](https://github.com/LUDIARS/AIFormat/blob/main/FORMAT_SCREEN.md) です。

**動いている画面は、まだこの宣言を読んでいません。** 動いているのは [`ui/`](../README.md) の UX、仕様、シーンの画面 (`/ui/`) と、今までの React の画面です。今の画面がどのシーンに当たるかは [今ある画面との対応](今ある画面との対応.md)、動く画面へ移すのに要る事は [載せ替えに要る事](載せ替えに要る事.md) にあります。

## なぜ `ui/screens/` に足さず、ここに置くか

`ui/screens/` に置いた宣言は、そのまま `/ui/` で配られます。そこで使える操作は C++ の表 (`native/src/pf/areas/a13_frontend/`) にある物だけで、`ui/interface/praeforma.operations.json` はその表と同じだと試験が確かめています。ここのシーンが使う操作は、まだ表にありません。足すと、動かない画面が表に出て、試験も落ちます。

`ui/waiting/` なら、どれも変えずに置けます。

| 読む物 | どうなるか |
|---|---|
| `/ui/` の配信 (`site.cpp`) | `ui/screens/` と決めたファイルだけを配るので、ここの物は配られない |
| Praeforma の「シーン」の画面 (`repo_reader.cpp`) | `*.app.json` のあるフォルダを 1 組に数えるので、同じリポの 2 つめの組として読む。`interface/` が `screens/` の隣にあるので、操作、答えの形、口の無い操作も読む |
| 組を名前で選ぶ所 (`scenes.cpp`) | まとめの名前を `praeforma-waiting` にして、動いている `praeforma` と分けた。名前を省いた時は道の順で先の物を選ぶので、`ui/screens/` の方のまま |
| 試験 (`ui/tests/`、`native/tests/`) | `ui/screens/` と `ui/interface/` だけを見るので、変わらない |

フォルダの名前を `examples` `tests` `build` などにすると、読み取りが飛ばします。

## 中身

| 所 | 中身 | だれが書くか |
|---|---|---|
| `service.json` | サービスの名前、契約、相手のバックエンド | 手で書く |
| `interface/answers/*.json` | 画面が使う操作のうち、今ある口。段、入力、答え、断り、口の道とソース | 手で書く |
| `interface/planned/*.json` | 画面は要るが、まだ口の無い操作。口を作る人への仕様になる | 手で書く |
| `interface/praeforma.operations.json`・`praeforma.planned.json` | 上の 2 つを、レンダラと Praeforma が読む形にした物。`ui/interface/` にある同じ名前の物 (C++ の表から作る) とは別 | 作る物 |
| `screens/` | まとめ、シーン、パーツ | 手で書く |
| `io/<シーン>.md`・`.json` | シーンごとの IN/OUT。何を渡し、答えのどの欄を使い、どう断られるか | 作る物 |
| `today.json` → `今ある画面との対応.md` | 今ある画面とシーンの対応 | 左は手で書き、右は作る物 |
| `tools/` | 検査と書き出し。`tools/format/` は AIFormat の写しで、ここでは直さない | |

`at` と `today.json` の `file` は、`ui/` の中から見た道です (`../native/src/…`、`../web/src/…`)。

## 画面を足す・変える

1. 使う操作を `interface/answers/` に書く。口がまだ無ければ `interface/planned/` に書く。
2. `screens/` にパーツとシーンを書く。シーンには、必須パーツ (`needs`) を、何のために要るかと一緒に書く。
3. 書き直して、確かめる。npm の部品は要らない。

```sh
node ui/waiting/tools/build.mjs --write
node ui/waiting/tools/build.mjs
```

作る物の頭書きには `node ui/tools/build.mjs` と出ますが、ここでは上の道で動かします。この検査は CI に入れていません。口のソースを動かしたり、`web/` の画面を変えたりした時は、手で動かしてください。

検査が落とす物: 書式に合わない宣言、無い操作、無い入力、足りない入力、受ける型に合わない値、答えに無い欄、言い換え表に無い値、欠けた必須パーツ、どこにも置いていないパーツ、メニューからたどり着けないシーン、ソースに見つからない口、古くなった作る物。

答えの形は、ソースを読んで書いた物です。本物の答えと照らす試験は、まだありません。

## 操作の書き方

```json
{ "items.list": { "level": "read", "about": "品の一覧", "route": "GET /api/projects/:project/items", "at": "../native/src/pf/routes/items.cpp",
  "input": { "project": "text:40", "q?": "text:200" }, "output": { "items": [{ "id": "text", "name": "text", "due_at?": "iso?" }] }, "errors": ["forbidden"] } }
```

- 型は `text` `text:200` `integer` `number` `flag` `iso` (ISO 8601) `ms` `sec` (時刻の整数) `any`。`=a|b` は決まった語。後ろの `?` は `null` の時がある印、名前の後ろの `?` は付かない時がある印。`[…]` は並び、`{ "*": "integer" }` は名前の決まらない組。
- 段は `read` (読むだけ)、`write` (取り返しがつく)、`human` (承認、削除、公開、AI を動かす事など、人が決める)。
- `at` のソースに、道の最後の言葉が無ければ検査が落ちる。道を組み立てている所では、`find` に探す言葉を書く。
- 名前は、動いている画面の操作の名前 (`specs.list` など) と重ねない。載せ替える時に 1 つの表になるため。
