// Domain: declared-frontend
// 画面の口 (/ui/v1) とつながる所。見た目は持たない。まとめて 1 回で読み、変わった物だけを受け、見えていない間は読まず、断られたら待つ。
//   const front = pfFront({ contract, carry, reads, onData, onState });  await front.start();  await front.act("ux.stage.save", {…});
"use strict";

// 同じオリジンの口へ頼む。断りは { error, … } のまま返す
const carryHere = (base) => async (verb, body) => {
  const answer = await fetch(base + verb, { method: "POST", credentials: "same-origin", redirect: "error", headers: { "content-type": "application/json" }, body: JSON.stringify(body) });
  return answer.json();
};

function pfFront({ contract, carry, reads, onData, onState = () => {}, hidden = () => document.hidden, minMs = 30000 }) {
  const known = {};
  let session = null, timer = null, running = false, wrong = 0, busy = null, hello = null;
  // やり直しても変わらない断り。人が直すまで呼び続けない
  const FINAL = new Set(["contract_not_supported", "unauthorized", "operation_not_listed", "invalid_body"]);

  async function once(again = true) {
    if (!session) {
      onState({ state: "connecting" });
      const told = await carry("connect", { contract });
      if (told.error) return told;
      session = told.session;
      hello = told;
    }
    if (!reads.length) return { nextInMs: hello.nextInMs };
    const told = await carry("sync", { session, reads: [...reads], known });
    if (told.error === "not_connected") { session = null; return again ? once(false) : told; }
    if (told.error) return told;
    for (const one of told.results) {
      if (one.state === "same") continue;
      known[one.key] = one.mark;
      onData(one.key, one.state === "changed" ? one.data : null, one);
    }
    return told;
  }
  function plan(ms) { clearTimeout(timer); if (running) timer = setTimeout(sync, ms); }
  // 重ねて呼ばれても 1 本にまとめる
  function sync() {
    if (!running) return Promise.resolve();
    if (hidden()) { plan(minMs); return Promise.resolve(); }
    busy ??= (async () => {
      let told;
      try { told = await once(); } catch { told = { error: "unreachable" }; }
      busy = null;
      if (!told.error) { wrong = 0; onState({ state: "live", at: Date.now(), hello }); return plan(Math.max(minMs, told.nextInMs || 0)); }
      if (FINAL.has(told.error)) { running = false; clearTimeout(timer); return onState({ state: "refused", error: told.error }); }
      wrong += 1;
      onState({ state: "waiting", error: told.error });
      plan(told.retryAfterMs || Math.min(minMs, 1000 * 2 ** (wrong - 1)));
    })();
    return busy;
  }
  async function act(op, input, requestId) {
    if (!session) return { error: "not_connected", requestId };
    let told;
    // 届いたか分からない時は、同じ requestId で頼み直せば 2 回は行われない
    try { told = await carry("act", { session, requestId, op, input }); } catch { told = { error: "unreachable" }; }
    if (!told.error) void sync();
    return { ...told, requestId };
  }
  return { sync, act, start() { running = true; wrong = 0; return sync(); }, stop() { running = false; clearTimeout(timer); if (session) void carry("close", { session }).catch(() => {}); session = null; } };
}
