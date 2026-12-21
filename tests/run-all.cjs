// Runs every test in turn and prints a summary:  npm test   (or: node tests/run-all.cjs [--native])
// The native test drives the built executable, so it only runs with --native.
const {spawnSync} = require('node:child_process');
const path = require('node:path');

const suites = ['ui_behavior_test', 'markdown_shortcuts_test', 'typography_test', 'document_regression_test',
                'protect_test', 'protect_editor_test'];
if (process.argv.includes('--native')) suites.push('native_test');

const results = suites.map(name => {
  const started = Date.now();
  const run = spawnSync(process.execPath, [path.join(__dirname, name + '.cjs')], {encoding:'utf8'});
  const output = (run.stdout || '') + (run.stderr || '');
  const passed = (output.match(/^PASS/gm) || []).length;
  if (run.status !== 0) process.stdout.write(`\n--- ${name} output ---\n${output.split('\n').slice(-25).join('\n')}\n`);
  return {name, ok:run.status === 0, passed, seconds:((Date.now() - started) / 1000).toFixed(1)};
});
console.log('\n' + results.map(r => `${r.ok ? 'ok  ' : 'FAIL'} ${r.name.padEnd(28)} ${String(r.passed).padStart(3)} checks  ${r.seconds}s`).join('\n'));
process.exit(results.every(r => r.ok) ? 0 : 1);
