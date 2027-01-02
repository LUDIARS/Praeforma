// Domain: declared-frontend
// 書き出した写しを読む所。ui/tools/export.mjs が置いた JSON だけを読み、書く操作は無い。page.js より先に読み込む。
"use strict";

globalThis.PF_COPY = (() => {
  const kept = new Map(), read = (name) => { if (!kept.has(name)) kept.set(name, fetch(name).then((answer) => { if (!answer.ok) throw new Error(`${name}: ${answer.status}`); return answer.json(); })); return kept.get(name); };
  const about = read("copy.json");
  about.then((told) => {
    const bar = document.getElementById("bar"), when = new Intl.DateTimeFormat("ja-JP", { month: "numeric", day: "numeric", hour: "numeric", minute: "2-digit" }).format(new Date(told.at));
    const line = document.createElement("p");
    line.textContent = `${when} に書き出した写しです。読むだけで、新しくはなりません。${told.note ?? ""}`;
    bar.replaceChildren(line);
  });
  const hash = async (body) => { let one = 5381; for (const letter of JSON.stringify(body)) one = (one * 33 ^ letter.codePointAt(0)) >>> 0; return String(one); };
  return {
    // 口と同じ形で答える。操作と入力から、置いてあるファイルの名前を引く
    async carry(verb, body) {
      const { files, reads } = await about;
      if (verb === "connect") return { session: "copy", reads, writes: [], humans: [], nextInMs: 3600000 };
      if (verb !== "sync") return { error: "operation_not_listed" };
      const results = await Promise.all(body.reads.map(async ({ key, op, input }) => {
        const file = files[op + " " + JSON.stringify(Object.fromEntries(Object.entries(input ?? {}).sort(([a], [b]) => (a < b ? -1 : 1))))];
        if (!file) return { key, state: "failed", error: "not_in_copy" };
        const [place, name] = file.split("#"), all = await read(place), data = name === undefined ? all : all[name], mark = await hash(data);
        return body.known?.[key] === mark ? { key, state: "same", mark } : { key, state: "changed", mark, data };
      }));
      return { results, nextInMs: 3600000 };
    },
  };
})();
