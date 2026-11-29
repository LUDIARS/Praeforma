export default {
  post: ({ problems, guids }, metadata) => {
    const expected = new Set();
    for (const content of metadata.values()) {
      const matches = [...content.matchAll(/^guid:([^\r\n]*)/gm)];
      const guid = matches[0]?.[1].trim().toLowerCase();
      if (matches.length === 1 && /^[0-9a-f]{32}$/.test(guid)) expected.add(guid);
    }
    return problems.length === metadata.size - expected.size
      && guids.size === expected.size
      && [...expected].every(guid => guids.has(guid));
  },
};
