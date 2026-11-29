export default {
  post: (missing, assets, metadata) => {
    const paths = new Set(missing.map(asset => asset.path));
    const expectedCount = assets.reduce((count, { path }) => count + Number(!metadata.has(`${path}.meta`)), 0);
    return missing.length === expectedCount
      && paths.size === expectedCount
      && assets.every(({ path }) => paths.has(path) !== metadata.has(`${path}.meta`));
  },
};
