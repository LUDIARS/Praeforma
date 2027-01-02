// Domain: declared-frontend
// 画面の確かめと、書き出した写しに使う見本のプロジェクト。口 (API) だけを使って作るので、本物の道を通る。本物の企画の中身は入れない。
//   import { door, makeSample } from "./sample.mjs";
import { randomUUID } from "node:crypto";

export const SAMPLE_NAME = "見本: Praeforma を使う人の体験";

// 画面の口へ、画面と同じ頼み方をする。続けて読む時は、回数の上限に当たる前に自分でつなぎ直す
export function door(base) {
  const ask = async (verb, body) => (await fetch(`${base}/ui/v1/${verb}`, { method: "POST", headers: { "content-type": "application/json", origin: base }, body: JSON.stringify(body) })).json();
  let session = "", left = 0;
  const open = async () => { if (left-- > 0) return; session = (await ask("connect", { contract: "praeforma-front/1" })).session; left = 50; };
  return {
    async read(op, input = {}) { await open(); const told = await ask("sync", { session, reads: [{ key: "one", op, input }] }), one = told.results?.[0]; if (!one?.data) throw new Error(`${op}: ${JSON.stringify(one ?? told)}`); return one.data; },
    async act(op, input) { await open(); const told = await ask("act", { session, requestId: randomUUID(), op, input }); if (told.error) throw new Error(`${op}: ${JSON.stringify(told)}`); return told; },
  };
}

const STAGES = [
  ["出会う", "決めたことを探す", "前に決めた仕様を、会話とファイルから探す。", "不安", -3, "決めた場所がばらばらで、今も正しいのか分からない。", "", -4],
  ["書きためる", "断片を残す", "話して決めたことを、そのまま 1 行で残す。", "気が楽", 1, "形を整えなくてよいので、その場で書ける。", "specs", 1],
  ["書きためる", "体系にまとめる", "断片を仕様へまとめ、どこへ入ったかを見る。", "見通しが立つ", 3, "散らばっていた決めごとが、1 つの並びになる。", "specs", 2],
  ["確かめる", "食い違いに気づく", "原則と違う仕様に付いた印を見る。", "どきっとする", -2, "作り始める前に、体験と合わない仕様が見つかる。", "specs", null],
  ["確かめる", "体験から決め直す", "根拠の場面へ戻り、どちらに合わせるかを決める。", "納得する", 2, "なぜその決まりなのかが、場面の言葉で読める。", "ux", null],
  ["確かめる", "画面を開いてみる", "シーンを見本の中身で開き、欠けている所を見る。", "わくわくする", 5, "作る前に、動く画面として触れる。", "scene", null],
  ["続ける", "作った物と照らす", "実装の画面と仕様が、今も合っているかを見る。", "安心する", 4, "変わった所だけに、見直しの印が付く。", "scenes", null],
];
const PRINCIPLES = [
  ["P1", "決めた訳まで戻れる", "どの仕様からも、従う原則と根拠の場面へ、押す操作 2 回以内で移れる。", "探す間の不安が、体験のいちばん低い所だから。", [0, 4], true],
  ["P2", "食い違いは止めずに見せる", "原則と合わない仕様は、保存を止めず、一覧の先頭に印を付けて出す。", "作業を止めると、書きためる気楽さが消えるから。", [1, 3], true],
  ["P3", "作る前に、中身のある形で見せる", "画面は、実装が無くても、見本の中身を入れた形で開ける。", "いちばん気持ちが上がる場面を、早く迎えるため。", [5], true],
  ["P4", "変わった所だけを知らせる", "見直しの印は、仕様か原則の版が変わった物にだけ付ける。", "", [6], false],
];
const SPECS = [
  ["SPEC-01", "仕様の詳細に、従う原則と根拠の場面を並べる", "仕様の詳細の画面に、従う原則の文と、根拠にした場面の名前と感情を出す。", "must", "interaction", "approved", [["P1", "follows", ""]]],
  ["SPEC-02", "断片は 1 行から残せる", "断片には、題名も種類も求めない。", "must", "behavior", "approved", [["P2", "follows", "入力を止めないという所に従う。"]]],
  ["SPEC-03", "原則の無い仕様は保存できない", "原則を選ばないと、保存のボタンを押せない。", "should", "behavior", "review", [["P2", "conflicts", "保存を止めてしまう。印を付ける形に直す。"]]],
  ["SPEC-04", "シーンを見本の中身で開く", "実装が無い操作も、答えの形から作った見本で描く。", "must", "appearance", "approved", [["P3", "follows", ""]]],
  ["SPEC-05", "シーンの一覧を、欠けている物から並べる", "必須パーツや操作が欠けたシーンを、先に出す。", "should", "behavior", "draft", [["P1", "follows", ""], ["P3", "follows", ""]]],
  ["SPEC-06", "色の決まりを、明るい配色と暗い配色で分ける", "どちらの配色でも、文字の濃さを保つ。", "could", "appearance", "draft", []],
];
const FRAGMENTS = ["感情の値は、遊んでもらった後に実測も入れたい。", "原則を変えた時は、従う仕様の数を先に見せてほしい。", "シーンの確認は、スマホの幅を先に見ることが多い。"];

// すでにあれば、その id を返す
export async function makeSample(base) {
  const { read, act } = door(base), old = (await read("projects.list")).projects.find((one) => one.name === SAMPLE_NAME);
  if (old) return old.id;
  const api = async (method, path, body) => { const answer = await fetch(`${base}/api${path}`, { method, headers: { "content-type": "application/json", origin: base }, body: JSON.stringify(body) }), told = await answer.json(); if (!answer.ok) throw new Error(`${method} ${path}: ${JSON.stringify(told)}`); return told; };
  const made = await api("POST", "/projects", { name: SAMPLE_NAME, description: "画面を確かめるための作り物です。", org_id: "local", platforms: ["web"] }), project = made.id ?? made.project.id;
  const domain = await api("POST", `/projects/${project}/domains`, { name: "仕様を決める", description: "" }), domainId = domain.id ?? domain.domain.id;
  await api("PUT", `/projects/${project}/ux-goal`, { experience: "散らばった決めごとが、体験を根拠にした 1 つの並びになり、作る前に画面として触れる。", design: "", goal: "決めた訳が、いつでも分かる", story: "", emotions: "", catchcopy: "決めた訳まで、すぐ戻れる", target: "少人数でゲームやサービスを作る人", expectedRevision: 0 });
  const stages = [];
  for (const [phase, name, action, emotion, valence, cause, scene_ref, observed] of STAGES) stages.push((await act("ux.stage.save", { project, name, phase, action, emotion, valence, cause, scene_ref, observed })).id);
  const principles = {};
  for (const [code, title, statement, reason, from, adopted] of PRINCIPLES) {
    principles[code] = (await act("principles.save", { project, code, title, statement, reason, stages: from.map((one) => stages[one]) })).id;
    if (adopted) await act("principles.adopt", { project, id: principles[code] });
  }
  for (const [code, title, description, priority, category, status, follows] of SPECS) {
    const spec = await api("POST", `/projects/${project}/specs`, { code, title, description, priority, category, status, targets: [{ kind: "domain", ref_id: domainId }], acceptance: [{ text: `${title}ことを、画面で確かめられる。`, level: "manual" }] });
    for (const [principle, stance, note] of follows) await act("specs.follow", { project, spec: spec.id ?? spec.spec.id, principle: principles[principle], stance, note });
    // 決めた後に仕様が変わると「見直し」になる。見本に 1 件だけ入れる
    if (code === "SPEC-05") await api("PATCH", `/projects/${project}/specs/${spec.id ?? spec.spec.id}`, { prev_version: 1, description: "必須パーツや操作が欠けたシーンを先に出し、その次に、まだ口の無い操作を使うシーンを出す。" });
  }
  for (const content of FRAGMENTS) await api("POST", `/projects/${project}/spec-fragments`, { content, sourceEventId: randomUUID() });
  return project;
}

if (process.argv[1]?.endsWith("sample.mjs")) console.log(await makeSample(process.argv[2] ?? "http://localhost:8889"));
