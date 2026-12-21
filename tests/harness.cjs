// Shared by the browser-level tests: serves assets/web at https://moyue.local/ in a
// headless Chromium/Edge page with a stand-in for the native WebView2 bridge.
//
//   const {openEditor} = require('./harness.cjs');
//   const {browser, page, errors} = await openEditor({viewport:{width:1200,height:800}});
//
// Environment (all optional):
//   PLAYWRIGHT_PACKAGE  path or name of playwright / playwright-core
//   CHROMIUM_PATH       Chromium or Edge executable (Edge is found automatically on Windows)
//   WEB_ASSET_ROOT      serve a different asset folder, e.g. the published dist\web
const fs = require('node:fs');
const path = require('node:path');

function loadPlaywright() {
  for (const name of [process.env.PLAYWRIGHT_PACKAGE, 'playwright', 'playwright-core']) {
    if (!name) continue;
    try { return require(name); } catch (error) { /* try the next candidate */ }
  }
  throw new Error('Playwright is not installed: run "npm install" in the project folder or set PLAYWRIGHT_PACKAGE.');
}

function browserPath() {
  if (process.env.CHROMIUM_PATH) return process.env.CHROMIUM_PATH;
  return ['C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe',
          'C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe'].find(fs.existsSync);
}

const CONTENT_TYPES = {'.html':'text/html', '.css':'text/css', '.js':'application/javascript', '.svg':'image/svg+xml',
                       '.png':'image/png', '.woff2':'font/woff2'};

// exposeEditor: make the Toast UI instance reachable as window.testEditor.
async function openEditor({viewport = {width:1280, height:720}, timeout, exposeEditor = false,
                           root = process.env.WEB_ASSET_ROOT || path.resolve(__dirname, '../assets/web')} = {}) {
  const {chromium} = loadPlaywright();
  const browser = await chromium.launch({headless:true, executablePath:browserPath()});
  const page = await browser.newPage({viewport});
  if (timeout) page.setDefaultTimeout(timeout);
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.addInitScript(() => { window.chrome = {webview:{postMessage(message){ (window.messages ||= []).push(message); }}}; });
  // Tests that need document images register their own route afterwards (later routes win).
  await page.route('https://document.local/**', route => route.fulfill({status:404, body:''}));
  await page.route('https://moyue.local/**', route => {
    const name = decodeURIComponent(new URL(route.request().url()).pathname.slice(1)) || 'index.html';
    const file = path.join(root, name);
    if (!fs.existsSync(file)) return route.fulfill({status:404, body:''});
    let body = fs.readFileSync(file);
    if (exposeEditor && name === 'index.html') {
      body = body.toString().replace('<script src="toastui-editor-all.min.js"></script>',
        '<script src="toastui-editor-all.min.js"></script><script>toastui.Editor = class extends toastui.Editor { constructor(options) { super(options); window.testEditor = this; } };</script>');
    }
    return route.fulfill({body, contentType:CONTENT_TYPES[path.extname(name)] || 'application/octet-stream'});
  });
  await page.goto('https://moyue.local/index.html');
  await page.waitForFunction(() => window.Moyue);
  return {browser, page, errors, root, pass:text => console.log('PASS: ' + text)};
}

module.exports = {openEditor, loadPlaywright, browserPath};
