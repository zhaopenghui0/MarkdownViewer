const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require(process.env.PLAYWRIGHT_PACKAGE || 'playwright');

(async () => {
  const browser = await chromium.launch({ headless: true, executablePath: process.env.CHROMIUM_PATH });
  const page = await browser.newPage();
  page.setDefaultTimeout(3000);
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  const root = process.env.WEB_ASSET_ROOT || path.resolve(__dirname, '../assets/web');
  await page.route('https://moyue.local/**', async route => {
    const name = new URL(route.request().url()).pathname.slice(1) || 'index.html';
    if(!fs.existsSync(path.join(root,name))) { await route.fulfill({status:404,body:''}); return; }
    let body = fs.readFileSync(path.join(root, name));
    if (name === 'index.html') {
      body = body.toString().replace('<script src="toastui-editor-all.min.js"></script>', `<script src="toastui-editor-all.min.js"></script><script>
        window.chrome = {webview:{postMessage(message){(window.messages ||= []).push(message);}}};
        toastui.Editor = class extends toastui.Editor {
          constructor(options) { super(options); window.testEditor = this; }
        };
      </script>`);
    }
    await route.fulfill({ body, contentType: name.endsWith('.html') ? 'text/html' : name.endsWith('.css') ? 'text/css' : 'application/javascript' });
  });
  await page.route('https://document.local/**', route=>route.fulfill({status:404,body:''}));
  try {
    await page.goto('https://moyue.local/index.html');
    await page.waitForFunction(() => window.Moyue);
    const surface = page.locator('.toastui-editor-ww-container .ProseMirror');
    async function reset(markdown = '') {
      // Match the native shell payload. Omitting base used to hide a load-time
      // image hook exception that permanently suppressed editing notifications.
      await page.evaluate(text => Moyue.setDocument({
        path:'C:\\Users\\fixture\\Desktop\\context.md',
        base:'https://document.local/', markdown:text
      }), markdown);
      await page.waitForTimeout(50);
      await surface.click();
      await page.keyboard.press('Control+End');
    }
    await page.evaluate(() => {
      window.documentResets = 0;
      const setMarkdown = testEditor.setMarkdown.bind(testEditor);
      testEditor.setMarkdown = (...args) => { window.documentResets++; return setMarkdown(...args); };
    });
    for (let level = 1; level <= 6; level++) {
      await reset();
      const baseline = await page.evaluate(() => documentResets);
      await page.keyboard.type('#'.repeat(level), {delay:50});
      assert.equal(await surface.locator('p').textContent(), '#'.repeat(level));
      await page.keyboard.press('Space');
      // The space alone must format the empty heading, before Chinese input.
      await surface.locator(`h${level}`).waitFor();
      await page.keyboard.insertText('中文标题');
      await page.waitForTimeout(80);
      await page.keyboard.insertText('继续');
      await page.keyboard.press('Backspace');
      assert.equal(await surface.locator(`h${level}`).textContent(), '中文标题继');
      assert.equal(await page.evaluate(() => documentResets), baseline, 'heading must not reset the document');
      console.log(`PASS H${level}: hashes + space, Chinese, continued typing, single Backspace`);
    }
    await reset('## 已有标题\n\n| 字段 | 内容 |\n| --- | --- |\n| 名称 | **加粗** |\n\n- 列表末尾');
    const table = await surface.locator('table').innerHTML();
    await page.keyboard.press('Enter');
    await page.keyboard.press('Enter');
    await page.keyboard.type('###', {delay:60});
    await page.keyboard.press('Space');
    await page.keyboard.insertText('列表后的标题');
    await page.waitForTimeout(250);
    assert.equal(await surface.locator('h3').textContent(), '列表后的标题');
    assert.equal(await surface.locator('table').innerHTML(), table);
    assert.equal(await surface.locator('h2').textContent(), '已有标题');
    console.log('PASS: heading after exiting list; existing heading/table preserved');

    await reset();
    await surface.dispatchEvent('compositionstart');
    await page.keyboard.insertText('#### 中文输入');
    await page.waitForTimeout(200);
    assert.equal(await surface.locator('h4').count(), 0, 'do not replace an active IME composition');
    await surface.dispatchEvent('compositionend');
    await surface.locator('h4').waitFor();
    await page.keyboard.insertText('继续');
    assert.equal(await surface.locator('h4').textContent(), '中文输入继续');
    console.log('PASS: composition commit and caret preservation');

    await reset();
    await page.keyboard.type('####### invalid', {delay:20});
    await page.waitForTimeout(200);
    assert.equal(await surface.locator('p').textContent(), '####### invalid');
    await reset('正文');
    await page.keyboard.type(' ### inline');
    await page.waitForTimeout(200);
    assert.equal(await surface.locator('p').textContent(), '正文 ### inline');
    await reset('```text\ncode\n```');
    await page.keyboard.press('Enter');
    await page.keyboard.type('### literal');
    await page.waitForTimeout(200);
    assert.equal(await surface.locator('h3').count(), 0);
    assert.match(await surface.locator('pre').textContent(), /### literal/);
    console.log('PASS: invalid prefix, inline hashes and code remain literal');
    const formats=[
      ['**加粗**','strong','加粗'], ['__加粗__','strong','加粗'],
      ['*斜体*','em','斜体'], ['_斜体_','em','斜体'],
      ['~~删除线~~','del','删除线'], ['`代码`','code','代码'],
      ['[链接](https://example.com)','a','链接']
    ];
    for(const [syntax,tag,label] of formats) {
      await reset('已有正文');
      await page.keyboard.press('Enter');
      const baseline=await page.evaluate(()=>documentResets);
      await page.keyboard.type(syntax,{delay:10});
      assert.equal(await surface.locator(tag).textContent(),label);
      await page.keyboard.insertText('后续');
      assert.equal(await surface.locator('p').last().textContent(),label+'后续');
      assert.equal(await page.evaluate(()=>documentResets),baseline);
    }
    console.log('PASS: bold, emphasis, strike, inline code, link; caret preserved without document reset');
    for(const [syntax,selector] of [['- ','ul'],['1. ','ol'],['> ','blockquote'],['- [ ] ','ul li.task-list-item']]) {
      await reset();
      await page.keyboard.type(syntax,{delay:25});
      await page.keyboard.insertText('内容');
      assert.equal(await surface.locator(selector).textContent(),'内容');
      await page.keyboard.press('Backspace');
      assert.equal(await surface.locator(selector).textContent(),'内');
    }
    console.log('PASS: bullet list, ordered list, quote and task list; continued editing');
    await reset();
    await page.keyboard.type('```javascript');
    await page.keyboard.press('Enter');
    await page.keyboard.type('const x = 1;');
    assert.match(await surface.locator('pre').textContent(),/const x = 1;/);
    await reset();
    await page.keyboard.type('---');
    await page.keyboard.press('Enter');
    assert.equal(await surface.locator('hr').count(),1);
    await page.keyboard.insertText('分隔线后正文');
    assert.equal(await surface.locator('p').textContent(),'分隔线后正文');
    console.log('PASS: fenced code block and horizontal rule on Enter');

    await reset('| 字段 | 内容 |\n| --- | --- |\n| 名称 | 单元格 |');
    await surface.locator('td').last().click();
    await page.keyboard.press('End');
    const tableBefore=await page.evaluate(()=>documentResets);
    await page.keyboard.type(' **新增加粗**',{delay:15});
    assert.equal(await surface.locator('td strong').textContent(),'新增加粗');
    assert.equal(await surface.locator('tr').count(),2);
    assert.equal(await page.evaluate(()=>documentResets),tableBefore);
    console.log('PASS: inline formatting within table without rebuilding table');

    await reset('原有段落');
    await page.keyboard.press('Enter');
    await page.waitForTimeout(550);
    await page.keyboard.type('### ');
    await page.keyboard.insertText('可撤销标题');
    await page.waitForTimeout(550);
    await page.keyboard.press('Control+z');
    assert.equal(await surface.locator('p').first().textContent(),'原有段落');
    await page.keyboard.press('Control+Shift+Z');
    assert.equal(await surface.locator('h3').textContent(),'可撤销标题');
    console.log('PASS: undo and redo after live heading conversion');
    await page.keyboard.press('Control+z');
    await page.keyboard.press('Control+y');
    assert.equal(await surface.locator('h3').textContent(),'可撤销标题');
    await page.evaluate(()=>Moyue.undo());
    assert.equal(await surface.locator('h3').count(),0);
    await page.evaluate(()=>Moyue.redo());
    assert.equal(await surface.locator('h3').textContent(),'可撤销标题');
    console.log('PASS: Windows Ctrl+Y and native menu undo/redo bridge');
    await reset('## 原有标题\n\n保留 \\*星号\\* 和 \\# 标记\n\n| 字段 | 值 |\n| --- | --- |\n| 测试 | 数据 |\n\n末段');
    const preserved=await page.evaluate(()=>Moyue.getMarkdown());
    await page.keyboard.press('Enter');
    const beforeLocalEdit=await page.evaluate(()=>documentResets);
    await page.keyboard.type('### ');
    await page.keyboard.insertText('新增标题');
    assert.equal(await page.evaluate(()=>Moyue.getMarkdown()),preserved+'\n\n### 新增标题');
    await surface.dispatchEvent('wheel',{deltaY:100});
    await page.waitForTimeout(250);
    assert.equal(await page.evaluate(()=>documentResets),beforeLocalEdit);
    console.log('PASS: untouched escaped text/table preserved; scrolling does not reparse document');
    if(process.env.MARKDOWN_CONTEXT_FILE) {
      await reset(fs.readFileSync(process.env.MARKDOWN_CONTEXT_FILE,'utf8'));
      await page.keyboard.press('Enter');
      await page.keyboard.press('Enter');
      await page.keyboard.press('Enter');
      await page.keyboard.type('###',{delay:80});
      await page.keyboard.press('Space');
      await page.keyboard.insertText('飞机打瞌睡');
      await page.waitForTimeout(250);
      assert.equal(await surface.locator('h3').last().textContent(),'飞机打瞌睡');
      assert.match(await page.evaluate(()=>Moyue.getMarkdown()),/### 飞机打瞌睡$/);
      console.log('PASS: actual document, blank paragraphs after final list, heading conversion');
    }
    await reset('![本地图片](images/example.png)\n\n正文');
    assert.equal(await surface.locator('img[alt="本地图片"]').getAttribute('src'),'https://document.local/images/example.png');
    await page.keyboard.press('Enter');
    await page.keyboard.type('### ');
    await page.keyboard.insertText('有本地图片也能编辑');
    await page.waitForTimeout(250);
    assert.equal(await surface.locator('h3').last().textContent(),'有本地图片也能编辑');
    assert.ok(await page.evaluate(()=>messages.includes('dirty')),'编辑后应通知原生端文档已修改');
    assert.match(await page.evaluate(()=>Moyue.getMarkdown()),/### 有本地图片也能编辑$/);
    console.log('PASS: local image path initialization, heading conversion and native changed notification');
    assert.deepEqual(errors, []);
    await reset();
    await page.keyboard.type('####');
    await page.keyboard.press('Space');
    await page.keyboard.insertText('四级标题：继续输入正常');
    await page.waitForTimeout(250);
    const evidence = path.resolve(__dirname, '../dist/tests/heading-shortcuts.png');
    fs.mkdirSync(path.dirname(evidence), {recursive:true});
    await page.screenshot({path:evidence});
    console.log('Evidence:', evidence);
  } finally { await browser.close(); }
})().catch(error => { console.error(error); process.exitCode = 1; });
