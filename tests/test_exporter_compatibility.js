'use strict';

// Generate input with the actual IITC exporter's formatting functions, then
// feed that UTF-8 BOM file directly to the planner. No browser/network needed.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const vm = require('node:vm');
const { execFileSync } = require('node:child_process');

if (process.argv.length !== 4) {
  throw new Error('Usage: node test_exporter_compatibility.js FAN_BINARY EXPORTER_USER_JS');
}
const binary = path.resolve(process.argv[2]);
const exporterSource = path.resolve(process.argv[3]);
let context;
const appendScript = script => vm.runInContext(script.textContent, context, { timeout: 5000 });
context = vm.createContext({
  window: { iitcLoaded: false },
  document: {
    createElement: () => ({ textContent: '', appendChild(node) { this.textContent += node.textContent; } }),
    createTextNode: textContent => ({ textContent }),
    body: { appendChild: appendScript },
    head: { appendChild: appendScript },
    documentElement: { appendChild: appendScript },
  },
  console: { log() {}, warn() {}, error() {} },
  localStorage: { getItem: () => null, setItem() {} },
});
vm.runInContext(fs.readFileSync(exporterSource, 'utf8'), context, { timeout: 5000 });
const exporter = context.window.plugin.maxfieldPortalExporter;
const fixtures = [
  { guid: 'a', title: '[固定锚点]', lat: 39.9, lng: 116.39 },
  { guid: 'b', title: '重复;名称 #', lat: 39.902, lng: 116.388 },
  { guid: 'c', title: '重复;名称 #', lat: 39.903, lng: 116.39 },
  { guid: 'd', title: '中文, "引号"\n第二行', lat: 39.902, lng: 116.392 },
  { guid: 'e', title: 'East', lat: 39.9, lng: 116.393 },
];
const keys = { a: 2, b: 1, c: 1, d: 0, e: 0 };
exporter.getKeyCount = guid => keys[guid];
const named = exporter.makeUniqueNames(fixtures);
const ids = {};
named.forEach((portal, index) => { ids[exporter.portalIdentity(portal)] = index; });
const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'fan-exporter-'));
try {
  for (const [index, settings] of [
    { includeKeys: false, retained: false },
    { includeKeys: true, retained: false },
    { includeKeys: true, retained: true },
  ].entries()) {
    const run = path.join(directory, String(index));
    fs.mkdirSync(run);
    const lines = named.map(portal => exporter.formatPortalLine(portal, settings.includeKeys));
    if (settings.retained) {
      lines.push('', '# Existing friendly links retained in Intel');
      for (const [from, to] of [[1, 0], [1, 2], [2, 0]]) {
        lines.push(exporter.formatExistingLinkLine({ originPortal: named[from], destinationPortal: named[to] }, ids));
      }
    }
    const input = path.join(run, 'maxfield-portals.txt');
    const output = path.join(run, 'fan-result.txt');
    fs.writeFileSync(input, '\uFEFF' + lines.join('\r\n'), 'utf8');
    execFileSync(binary, ['--input', input, '--anchor-id', '0', '--output', output], { encoding: 'utf8', timeout: 10000 });
    const plan = JSON.parse(fs.readFileSync(output, 'utf8').split('Plan JSON:\n')[1]);
    const byId = new Map(plan.portals.map(portal => [portal.number, portal]));
    for (const [i, portal] of named.entries()) {
      assert.equal(byId.get(i).name, portal.exportName);
      assert.equal(byId.get(i).latlng, `${portal.lat.toFixed(6)},${portal.lng.toFixed(6)}`);
      assert.equal(byId.get(i).keysAvailable, settings.includeKeys ? keys[portal.guid] : 0);
      assert.equal(byId.get(i).keysProvided, settings.includeKeys);
      assert.equal(byId.get(i).guid, null);
    }
    assert.equal(plan.linkCount, settings.retained ? 4 : 7);
    assert.equal(plan.existingLinkCount, settings.retained ? 3 : 0);
    assert.equal(plan.newFieldCount, settings.retained ? 2 : 3);
    console.log(`Exporter case ${index + 1}: source-generated input accepted; names, IDs, coordinates, inventory and retained links match.`);
  }
} finally {
  const resolved = path.resolve(directory);
  assert.equal(path.dirname(resolved), path.resolve(os.tmpdir()));
  assert.ok(path.basename(resolved).startsWith('fan-exporter-'));
  fs.rmSync(resolved, { recursive: true, force: true });
}
