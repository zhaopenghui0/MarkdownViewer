const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {chromium} = require(process.env.PLAYWRIGHT_PACKAGE || 'playwright');

(async () => {
  const root = process.env.WEB_ASSET_ROOT || path.resolve(__dirname, '../assets/web');
  const browser = await chromium.launch({headless:true, executablePath:process.env.CHROMIUM_PATH});
  try {
    const page = await browser.newPage({viewport:{width:1440,height:1000}});
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    // The desktop host injects this bridge; browser-only tests supply a stub.
    await page.addInitScript(() => {window.chrome = {webview:{postMessage(){}}};});
    await page.route('https://moyue.local/**', route => {
      const name = new URL(route.request().url()).pathname.slice(1) || 'index.html';
      return route.fulfill({body:fs.readFileSync(path.join(root,name)),
        contentType:name.endsWith('.html')?'text/html':name.endsWith('.css')?'text/css':'application/javascript'});
    });
    await page.goto('https://moyue.local/index.html');
    await page.waitForFunction(() => window.Moyue);
    const markdown = '# 中文标题 Heading 123\n\n正文测试 ERP 123，**加粗文字 Bold**，`const value = 123;`。\n\n| 表头 Header | 数量 |\n| --- | --- |\n| 表格内容 ERP | 123 |\n\n```javascript\nconst value = 123; // 中文注释\n```\n';
    await page.evaluate(markdown => Moyue.setDocument({path:'typography.md',markdown}), markdown);
    const surface = '.toastui-editor-ww-container .ProseMirror';
    await page.locator(`${surface} table`).waitFor();
    await page.evaluate(() => document.fonts.ready);
    const cdp = await page.context().newCDPSession(page);
    await cdp.send('DOM.enable');
    await cdp.send('CSS.enable');
    const {root:doc} = await cdp.send('DOM.getDocument');
    const before = await page.evaluate(() => Moyue.getMarkdown());
    for (const [name, selector, family] of [
      ['heading','h1','Microsoft YaHei'],
      ['paragraph','p','Microsoft YaHei'],
      ['bold','strong','Microsoft YaHei'],
      ['table header','th','Microsoft YaHei'],
      ['table cell','td','Microsoft YaHei'],
      ['inline code','p code','Consolas'],
      ['code block','pre','Consolas']
    ]) {
      const fullSelector = `${surface} ${selector}`;
      const computed = await page.locator(fullSelector).first().evaluate(el => getComputedStyle(el).fontFamily);
      assert.equal(computed.split(',')[0].replaceAll('"','').trim(),family,`${name} CSS family`);
      const {nodeId} = await cdp.send('DOM.querySelector',{nodeId:doc.nodeId,selector:fullSelector});
      const {fonts} = await cdp.send('CSS.getPlatformFontsForNode',{nodeId});
      // DirectWrite reports the YaHei light face under its separate family
      // name when the editor requests a light table-header weight.
      assert.ok(fonts.some(font => (font.familyName === family ||
        (family === 'Microsoft YaHei' && font.familyName === 'Microsoft YaHei Light')) && font.glyphCount > 0),
        `${name} actual rendered fonts: ${JSON.stringify(fonts)}`);
      console.log(`PASS: ${name}: ${computed}; rendered ${fonts.map(f=>f.familyName).join(', ')}`);
    }
    assert.equal(await page.evaluate(() => Moyue.getMarkdown()),before,'Font rendering must not change Markdown');
    assert.deepEqual(errors,[]);
    const output = path.resolve(__dirname,'../dist/tests');
    fs.mkdirSync(output,{recursive:true});
    await page.screenshot({path:path.join(output,'typography.png')});
    console.log('PASS: Markdown unchanged; no script errors');
  } finally {
    await browser.close();
  }
})().catch(error => {console.error(error);process.exitCode=1;});
