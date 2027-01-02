// Domain: declared-frontend
// 見本のサービス「店」のリポ。画面の確かめで、シーンの欠けを見つけられるかを見るための作り物 (1 つのシーンに、わざと欠けを入れてある)
const head = { format: "ludiars-ui/1" };
export const shopFiles = () => Object.fromEntries(Object.entries({
  "ui/screens/shop.app.json": { ...head, kind: "app", name: "shop", service: "shop", contract: "shop-front/1", title: "見本の店", scenes: ["orders", "sales"] },
  "ui/screens/orders.scene.json": { ...head, kind: "scene", name: "orders", title: "注文", needs: [{ part: "order-list", why: "届ける順に注文を見る" }], body: [{ type: "part", part: "order-list", on: { open: { go: "order", with: { id: "{$event.id}" } } } }] },
  "ui/screens/order.scene.json": { ...head, kind: "scene", name: "order", title: "注文の中身", state: { id: "" }, body: [{ type: "part", part: "order-detail", with: { id: "{$state.id}" } }, { type: "link", label: "注文へ戻る", go: "orders" }] },
  "ui/screens/sales.scene.json": { ...head, kind: "scene", name: "sales", title: "売り上げ", needs: [{ part: "sales-chart", why: "月の動きを見る" }], body: [{ type: "part", part: "sales-note" }] },
  "ui/screens/order-list.part.json": { ...head, kind: "part", name: "order-list", title: "注文の一覧", emits: { open: ["id"] }, reads: { page: { op: "orders.list" } }, words: { state: { waiting: "用意中", sent: "送った" }, tone: { waiting: "warn", sent: "good" } },
    body: [{ type: "list", from: "$reads.page.orders", key: "id", title: "{name}", badges: [{ value: "{state|words:state}", tone: "{state|words:tone}" }], lines: ["{ordered_at|datetime}"], body: [{ type: "link", label: "開く", emit: { event: "open", with: { id: "{id}" } } }] }] },
  "ui/screens/order-detail.part.json": { ...head, kind: "part", name: "order-detail", title: "注文の中身", props: { id: { type: "text" } }, reads: { page: { op: "orders.get", input: { id: "{$props.id}" } } },
    body: [{ type: "detail", rows: [{ label: "品物", value: "{$reads.page.name}" }, { label: "メモ", value: "{$reads.page.note}" }] }, { type: "action", label: "送ったことにする", op: "orders.send", input: { id: "{$props.id}" }, confirm: "「{$reads.page.name}」を送ったことにします。", done: "送りました。" }] },
  "ui/screens/sales-note.part.json": { ...head, kind: "part", name: "sales-note", title: "売り上げのメモ", reads: { page: { op: "orders.list" } }, body: [{ type: "text", value: "{$reads.page.total}" }] },
  "ui/interface/shop.operations.json": { ...head, kind: "operations", name: "shop", contract: "shop-front/1", operations: {
    "orders.list": { level: "read", about: "注文の一覧", input: { type: "object", additionalProperties: false, properties: {} } },
    "orders.get": { level: "read", about: "注文 1 件", input: { type: "object", additionalProperties: false, properties: { id: { type: "string" } }, required: ["id"] } } } },
  "ui/interface/answers/orders.json": { "orders.list": { output: { orders: [{ id: "text", name: "text", state: "=waiting|sent", ordered_at: "iso" }] } }, "orders.get": { output: { id: "text", name: "text", note: "text?" } } },
  "ui/interface/planned/orders.json": { "orders.send": { level: "write", about: "送った印を付ける", input: { id: "text:40" }, output: { ok: "flag" }, why: "配送の会社とまだつながっていない", route: "POST /orders/{id}/send" } },
}).map(([path, one]) => [path, JSON.stringify(one, null, 2)]).concat([["spec/orders.md", "---\nid: SHOP-1\ntitle: 注文を届ける順に見る\nscenes: [orders]\n---\n\n注文を、届ける順に並べる。`orders.list` で読む。\n"]]));
