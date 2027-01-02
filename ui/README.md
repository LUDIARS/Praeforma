# Praeforma の画面 (MONAD)

UX、仕様、シーンの画面の宣言と、それを描く物。決まりは [spec/feature/declared-frontend.md](../spec/feature/declared-frontend.md)、口は [spec/interface/declared-frontend.md](../spec/interface/declared-frontend.md)。
配るのは C++ 版 (`praeforma-native`) で、`http://localhost:8889/ui/` で開く。

| 場所 | 中身 |
|---|---|
| `screens/` | まとめ 1 つ、シーン、パーツの宣言。画面を変える時はここを直す |
| `interface/` | 操作の一覧。C++ の表から作る (手で直さない) |
| `web/` | 外枠とレンダラ。`declaration.js` `screen.js` `screen.css` `check.mjs` `declarative-ui.schema.json` は AIFormat の `examples/screen/` の写しなので、ここでは直さない |
| `web/` の残り | Praeforma だけの物。`front.js` (通信)、`draws.js` (感情曲線とシーンの枠)、`samples.js` (見本の中身)、`preview.*` (シーンを描く枠) |
| `tools/export.mjs` | 動いている Praeforma から、読むだけの写しを書き出す |
| `tests/` | 宣言と見本の試験 (`node --test ui/tests/*.test.mjs`)、本物のブラウザでの確かめ (`browser.mjs`)、見本のプロジェクト (`sample.mjs`) |
