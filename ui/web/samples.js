// Domain: declared-frontend
// 見本の答えを作る。サービスが答えの形 (output) を書いていればその通りに、書いていなければ、宣言が見せている欄と使い方から作る。
//   const made = sampleMaker({ declarations, shapes, reads });  made.answer("cards.list", "normal");
// 本物のデータは使わない。同じ欄の名前からは、いつも同じ値を作る (一覧の 1 件目と、その詳細の番地が合うように)。
"use strict";

const SAMPLE_LONG = "とても長い見本の文です。折り返しても、ほかの物に重ならず、横にもはみ出さないことを確かめるために、わざと長く書いています。LongUnbrokenIdentifierForChecking_0123456789";

// 宣言での使い方から、欄の名前ごとの手がかりを集める
function sampleHints(declarations) {
  const hints = new Map(), places = new Map(), of = (path) => { const spot = /(?:^|\.)(\d+)$/.exec(path)?.[1]; if (spot !== undefined) { if (!places.has(+spot)) places.set(+spot, { values: [], kinds: new Set() }); return places.get(+spot); } const name = String(path).split(".").filter((one) => !/^\d+$/.test(one)).at(-1); if (!hints.has(name)) hints.set(name, { values: [], kinds: new Set() }); return hints.get(name); };
  const plain = (one) => (typeof one === "string" ? !/[{}]/.test(one) && one !== "" : typeof one === "number" || typeof one === "boolean");
  for (const unit of declarations) {
    const visit = (one, key = "") => {
      if (typeof one === "string") {
        for (const [, inside] of one.matchAll(/\{([^{}]+)\}/g)) {
          const [paths, ...filters] = inside.split("|").map((each) => each.trim());
          for (const path of paths.split("??")) { of(path.trim()); for (const filter of filters) {
            const [name, table] = filter.split(":"), hint = of(path.trim());
            if (name === "words") hint.values.push(...Object.keys(unit.words?.[table] ?? {}));
            else if (name === "seconds") hint.kinds.add("sec");
            else if (["datetime", "date", "time", "ago"].includes(name)) hint.kinds.add("time");
            else if (["join", "count"].includes(name)) hint.kinds.add("list");
            else if (name === "number") hint.kinds.add("number");
          } }
          if (key === "to") of(paths.split("??")[0].trim()).kinds.add("url");
        }
        return;
      }
      if (Array.isArray(one)) return one.forEach((each) => visit(each, key));
      if (one === null || typeof one !== "object") return;
      if (typeof one.path === "string") for (const how of ["is", "not", "in", "notIn"]) for (const each of [one[how]].flat()) if (plain(each)) of(one.path).values.push(each);
      if (one.from && one.key) for (const path of [one.from].flat()) of(path).kinds.add("rows");
      for (const [name, each] of Object.entries(one)) visit(each, name);
    };
    visit(unit.body ?? []);
    visit(unit.reads ?? {});
  }
  return { hints, places };
}

function sampleMaker({ declarations, shapes, reads }) {
  const { hints, places } = sampleHints(declarations), now = Date.now(), HOUR = 3600000;
  const hint = (name) => hints.get(name) ?? { values: [], kinds: new Set() };
  const isId = (name) => /(^|_|-)(id|key|slug|code)$|[a-z](Id|ID|Key)$/.test(name);

  function word(name, i, fill) {
    const given = hint(name).values.filter((one) => typeof one === "string");
    if (given.length) return given[i % given.length];
    if (isId(name)) return `mihon-${i + 1}`;
    if (hint(name).kinds.has("url") || /url|href|link/i.test(name)) return `https://example.com/mihon/${i + 1}`;
    if (hint(name).kinds.has("time") || /(_at|At|_on|date)$/.test(name) || name === "at") return new Date(now - (i * 7 + 2) * HOUR).toISOString();
    if (fill === "long") return SAMPLE_LONG;
    if (/sha|commit|hash|mark/i.test(name)) return ["4f1c9a2e", "b07d33c1", "91e5f0aa"][i % 3];
    if (/project|repo|service/i.test(name)) return ["sample-game", "sample-tools", "sample-engine"][i % 3];
    if (/branch|ref$/i.test(name)) return ["main", "feature/sample", "fix/sample"][i % 3];
    if (/path|file|folder|dir/i.test(name)) return ["src/sample.cpp", "docs/sample.md", "assets/sample.png"][i % 3];
    if (/email/i.test(name)) return "user@example.com";
    if (/user|owner|assignee|author|who|(_|[a-z])[bB]y$/.test(name)) return ["見本の利用者", "見本の担当", "見本の確認者"][i % 3];
    if (/title|name|label|subject|summary/i.test(name)) return ["見本の項目その 1", "見本の項目その 2", "見本の項目その 3"][i % 3];
    if (/body|text|content|description|message|detail|reason|note|why|about/i.test(name)) return "見本の文です。実際には、ここにサービスの文が入ります。";
    return `見本 (${name || "値"})`;
  }
  const number = (name, i, schema) => {
    if (hint(name).kinds.has("sec") || /秒\)/.test(schema.description ?? "") && !/ミリ/.test(schema.description)) return Math.floor((now - (i * 7 + 2) * HOUR) / 1000);
    if (hint(name).kinds.has("time") || /ミリ秒/.test(schema.description ?? "") || /(_at|At|_ms)$/.test(name) || name === "at") return now - (i * 7 + 2) * HOUR;
    const given = hint(name).values.filter((one) => typeof one === "number" && one !== 0);
    const made = given.length ? given[i % given.length] : schema.type === "number" && /rate|ratio|percent|share/i.test(name) ? 0.42 : [3, 12, 0][i % 3];
    return Math.min(schema.maximum ?? Infinity, Math.max(schema.minimum ?? -Infinity, made));
  };

  // 宣言が見せている欄 ("teams[].name") から形を作る
  function shapeFrom(paths) {
    const root = { type: "object", properties: {} };
    for (const path of paths) {
      let here = root;
      const names = path.split(".");
      names.forEach((written, i) => {
        const name = written.replace(/(\[\])+$/, ""), deep = (written.match(/\[\]/g) ?? []).length, last = i === names.length - 1;
        here.properties ??= {};
        here.type = "object";
        let next = here.properties[name] ??= {};
        for (let n = 0; n < deep; n += 1) { next.type = "array"; next = next.items ??= {}; }
        if (last && !next.type) {
          const known = hint(name);
          if (known.kinds.has("rows") || known.kinds.has("list")) Object.assign(next, { type: "array", items: {} });
          else if (known.values.some((one) => typeof one === "boolean")) next.type = "boolean";
          else if (known.values.some((one) => typeof one === "number") || known.kinds.has("number")) next.type = "integer";
        }
        here = next;
      });
    }
    return root;
  }
  const under = (paths, at) => paths.filter((one) => one.startsWith(at) && one.length > at.length).map((one) => one.slice(at.length).replace(/^\./, ""));

  function make(schema, name, i, fill, paths, at, depth = 0) {
    const types = [schema.type].flat().filter(Boolean), type = types.find((one) => one !== "null");
    if (depth > 12) return null;
    // 空にできる欄は、3 件目で空にして、両方の見え方を出す
    if (types.includes("null") && (fill === "empty" || i % 3 === 2)) return null;
    // うまくいっていない印は、2 件目だけに出す
    const trouble = /error|problem|broken|failed|failure/i.test(name);
    if (trouble && types.includes("null") && i % 3 !== 1) return null;
    if (!type) {
      const inside = under(paths, at);
      if (!inside.length) return word(name, i, fill);
      const made = shapeFrom(inside.map((one) => (one.startsWith("[]") ? `_${one}` : one)));
      return make(made.properties._ ?? made, name, i, fill, inside, "", depth + 1);
    }
    if (schema.enum) { const all = schema.enum.filter((one) => one !== null); return all[i % all.length]; }
    if (type === "string") { const made = /ISO 8601/.test(schema.description ?? "") ? new Date(now - (i * 7 + 2) * HOUR).toISOString() : word(name, i, fill); return schema.maxLength ? [...made].slice(0, schema.maxLength).join("") : made; }
    if (type === "integer" || type === "number") return number(name, i, schema);
    if (type === "boolean") return trouble ? i % 3 === 1 : i % 2 === 0;
    // 欄の名前が無く、何番目かで読む並び ("{3|number}")。読んでいる所まで、使い方に合う値を置く
    if (type === "array" && /\[\]$/.test(at) && places.size && !schema.items?.type && !schema.items?.properties) return Array.from({ length: Math.max(...places.keys()) + 1 }, (_, n) => (places.get(n)?.kinds.has("number") ? number("", n, {}) : places.get(n)?.kinds.has("time") ? now - (i * 7 + 2) * HOUR : word(name, n, fill)));
    if (type === "array") return fill === "empty" ? [] : Array.from({ length: 3 }, (_, n) => make(schema.items ?? {}, name, n, fill, paths, `${at}[]`, depth + 1));
    if (!schema.properties) return schema.additionalProperties && fill !== "empty" ? Object.fromEntries([0, 1].map((n) => [`見本 ${n + 1}`, make(schema.additionalProperties, name, n, fill, paths, at, depth + 1)])) : {};
    return Object.fromEntries(Object.entries(schema.properties).map(([key, one]) => [key, make(one, key, i, fill, paths, at ? `${at}.${key}` : key, depth + 1)]));
  }

  const fieldsOf = new Map((reads ?? []).map((one) => [one.op, one.fields.map((each) => each.path)]));
  const follows = new Map(declarations.flatMap((one) => Object.values(one.reads ?? {})).filter((one) => one.follow).map((one) => [one.op, one.follow]));
  return {
    answer(op, fill) {
      const paths = fieldsOf.get(op) ?? [], made = make(shapes[op] ?? shapeFrom(paths), "", 0, fill, paths, ""), follow = follows.get(op);
      if (!follow) return made;
      // 続きだけを受ける読み取りは、1 回で終わる形にする
      return { ...made, [follow.items]: made[follow.items] ?? [], [follow.next]: "mihon-end", ...(follow.more ? { [follow.more]: false } : {}), ...(follow.continued ? { [follow.continued]: true } : {}) };
    },
    // 番地で受ける値。メニューに無いシーンは、一覧の 1 件目を開いた形にする
    state(scene) { return Object.fromEntries(Object.entries(scene.state ?? {}).map(([name, first]) => [name, first === "" ? word(name, 0, "normal") : first])); },
  };
}
