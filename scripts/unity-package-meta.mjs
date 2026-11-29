import { writeFileSync } from 'node:fs';
import { join, relative } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { auditMetadataGuids, findMissingMetadata, scanPackageAssets } from './unity-package-meta-audit.mjs';
import { allocateGuid, formatMetadata } from './unity-package-meta-format.mjs';

const repoRoot = fileURLToPath(new URL('..', import.meta.url));
const packageNames = ['jp.ludiars.praeforma', 'jp.ludiars.praeforma.tela'];

export function runPackageMeta(root, args, { log, error }) {
  const check = args.length === 1 && args[0] === '--check';
  if (args.length !== 0 && !check) {
    error('Usage: node scripts/unity-package-meta.mjs [--check]');
    return 1;
  }

  const packages = packageNames.map(name => join(root, 'Packages', name));
  const { assets, metadata } = scanPackageAssets(packages);
  const missing = findMissingMetadata(assets, metadata);
  const { problems, guids } = auditMetadataGuids(metadata);
  for (const problem of problems) error(problem);

  if (check) {
    for (const { path } of missing) error(`Missing: ${relative(root, path)}.meta`);
    if (problems.length || missing.length) return 1;
    log(`Checked ${assets.length} assets and folders and ${guids.size} unique GUIDs in ${packages.length} packages.`);
    return 0;
  }

  if (problems.length) return 1;
  for (const asset of missing) {
    const content = formatMetadata(asset, allocateGuid(guids));
    // Exclusive creation protects GUIDs written after the directory scan.
    writeFileSync(`${asset.path}.meta`, content, { encoding: 'utf8', flag: 'wx' });
  }
  log(`Created ${missing.length} .meta files in ${packages.length} packages.`);
  return 0;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  try {
    process.exitCode = runPackageMeta(repoRoot, process.argv.slice(2), console);
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
