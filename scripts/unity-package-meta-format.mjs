import { randomBytes } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { extname } from 'node:path';

const textExtensions = new Set(['.md', '.json', '.txt', '.csv', '.tsv', '.yaml', '.yml', '.xml']);
const utf8 = new TextDecoder('utf-8', { fatal: true });

function isText(path, extension) {
  if (textExtensions.has(extension)) return true;
  const content = readFileSync(path);
  try {
    return !/[\u0000-\u0008\u000b\u000e-\u001f\u007f]/.test(utf8.decode(content));
  } catch {
    // An unrecognized file with invalid UTF-8 is treated as a binary asset.
    return false;
  }
}

function importerFor({ path, directory }) {
  if (directory) return 'DefaultImporter';
  const extension = extname(path).toLowerCase();
  if (extension === '.cs') return 'MonoImporter';
  if (extension === '.asmdef') return 'AssemblyDefinitionImporter';
  return isText(path, extension) ? 'TextScriptImporter' : 'DefaultImporter';
}

export function allocateGuid(guids) {
  let guid;
  do {
    guid = randomBytes(16).toString('hex');
  } while (guids.has(guid));
  guids.add(guid);
  return guid;
}

export function formatMetadata(asset, guid) {
  const importer = importerFor(asset);
  const lines = ['fileFormatVersion: 2', `guid: ${guid}`];
  if (asset.directory) lines.push('folderAsset: yes');
  lines.push(`${importer}:`, '  externalObjects: {}');
  if (importer === 'MonoImporter') {
    lines.push('  serializedVersion: 2', '  defaultReferences: []', '  executionOrder: 0', '  icon: {instanceID: 0}');
  }
  lines.push('  userData:', '  assetBundleName:', '  assetBundleVariant:', '');
  return lines.join('\n');
}
