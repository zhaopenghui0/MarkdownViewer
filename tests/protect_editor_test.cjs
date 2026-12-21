// Editor-level checks that constructs the WYSIWYG editor cannot round-trip are
// kept intact (see assets/web/protect.js), and that a failed load can never
// overwrite a file with stale editor content.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {chromium} = require(process.env.PLAYWRIGHT_PACKAGE || 'playwright');

const squash = s => s.replace(/\r\n/g, '\n').replace(/\n{2,}/g, '\n\n').replace(/\s+$/, '');

(async () => {
  const root = process.env.WEB_ASSET_ROOT || path.resolve(__dirname, '../assets/web');
  const browser = await chromium.launch({headless:true, executablePath:process.env.CHROMIUM_PATH});
  try {
    const page = await browser.newPage({viewport:{width:1200,height:800}});
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    await page.addInitScript(() => {window.chrome = {webview:{postMessage(message){(window.messages ||= []).push(message);}}};});
    await page.route('https://moyue.local/**', route => {
      const name = new URL(route.request().url()).pathname.slice(1) || 'index.html';
      const file = path.join(root, name);
      if (!fs.existsSync(file)) return route.fulfill({status:404, body:''});
      return route.fulfill({body:fs.readFileSync(file),
        contentType:name.endsWith('.html')?'text/html':name.endsWith('.css')?'text/css':'application/javascript'});
    });
    await page.goto('https://moyue.local/index.html');
    await page.waitForFunction(() => window.Moyue);
    const pass = text => console.log('PASS: ' + text);
    const load = md => page.evaluate(markdown => { Moyue.setDocument({path:'x.md', markdown, base:'https://document.local/', history:[]}); return Moyue.getMarkdown(); }, md);

    const preserved = {
      'front matter': '---\ntitle: 标题\ntags: [a, b]\n---\n\n正文\n',
      'inline html comment': '前<!-- 注释 -->后\n',
      'html tags': '按 <kbd>Ctrl</kbd>+<kbd>C</kbd>，H<sub>2</sub>O，<mark>高亮</mark>，换行<br>第二行\n',
      'html block': '<div align="center">\n  <b>居中</b>\n</div>\n\n正文\n',
      'html table': '<table><tr><td>a</td><td>b</td></tr></table>\n',
      'img attrs': '<img src="a.png" width="100"> 与 ![alt](a.png "标题")\n',
      'generics': '泛型 Vec<String> 和 <T> 与 List<int>\n',
      'reference links': '[链接][ref] 与 ![图][img]\n\n[ref]: https://ref.example.com "t"\n[img]: pic.png\n',
      'footnote': '脚注[^1]。\n\n[^1]: 脚注内容。\n',
      'math': '行内 $E=mc^2$ 与 $a_b$\n\n$$\n\\int_0^1 x^2 dx\n$$\n',
      'bare url': '访问 https://github.com/a/b_c?x=1&y=2 了解。\n',
      'hard breaks': '行尾两空格  \n换行\n\n反斜杠\\\n下一行\n',
      'cjk emphasis': '**注意：**这是重点。**“引”**文。中文**加粗**中文\n',
      'subscript': 'H~2~O\n',
      'nested fences': '````md\n```js\nx\n```\n````\n\n后文\n',
      'table code pipe': '| a | b |\n| --- | --- |\n| `x\\|y` | z |\n',
      'list item two paragraphs': '* 第一段\n\n    第二段\n* 下一项\n',
    };
    for (const [name, md] of Object.entries(preserved)) {
      const saved = await load(md);
      assert.equal(squash(saved), squash(md), name + ' must be saved exactly as read');
    }
    assert.equal(await page.evaluate(() => messages.filter(m => m === 'dirty').length), 0, 'loading must not mark the document dirty');
    pass(Object.keys(preserved).length + ' constructs survive open and save unchanged');

    // Islands are visible and the rest of the document stays editable.
    const doc = '---\ntitle: 标题\n---\n\n# 标题\n\n正文 <kbd>K</kbd> 结尾\n\n<div>\nraw\n</div>\n';
    await load(doc);
    assert.equal(await page.locator('.toastui-editor-ww-container .ProseMirror h1').textContent(), '标题');
    assert.ok(await page.locator('.toastui-editor-ww-container .ProseMirror').innerText().then(t => t.includes('title: 标题') && t.includes('<kbd>')));
    await page.locator('.toastui-editor-ww-container .ProseMirror p').first().click();
    await page.keyboard.press('End');
    await page.keyboard.type('追加');
    const edited = await page.evaluate(() => Moyue.getMarkdown());
    assert.equal(squash(edited), squash(doc.replace('结尾', '结尾追加')));
    assert.equal(await page.evaluate(() => messages.filter(m => m === 'dirty').length), 1);
    pass('islands render as raw source; editing nearby text keeps them intact');

    // Editing the raw source of an island is saved as written.
    const raw = await page.evaluate(() => { Moyue.setDocument({path:'x.md', markdown:'a <b>x</b> b\n', history:[]}); return Moyue.getMarkdown(); });
    assert.equal(raw.trim(), 'a <b>x</b> b');

    // A document that cannot be loaded refuses to be saved and shows no stale text.
    await page.evaluate(() => { Moyue.setDocument({path:'good.md', markdown:'原有内容 ORIGINAL', history:[]}); });
    await page.evaluate(() => { window.__protect = MoyueProtect.protect; MoyueProtect.protect = () => { throw new Error('boom'); }; });
    await page.evaluate(() => { messages.length = 0; Moyue.setDocument({path:'bad.md', markdown:'坏文档', history:[]}); });
    assert.ok(await page.evaluate(() => messages.includes('load-failed')), 'native side is told about the failed load');
    assert.equal(await page.locator('.toastui-editor-ww-container .ProseMirror').innerText().then(t => t.includes('原有内容')), false, 'stale document must not stay visible');
    assert.equal(await page.evaluate(() => { try { Moyue.getMarkdownForSave(); return 'returned'; } catch (e) { return 'threw'; } }), 'threw', 'saving is refused');
    await page.evaluate(() => { MoyueProtect.protect = window.__protect; });
    assert.equal((await load('恢复正常\n')).trim(), '恢复正常');
    assert.equal(await page.evaluate(() => { try { return Moyue.getMarkdownForSave().trim(); } catch (e) { return 'threw'; } }), '恢复正常');
    pass('failed load disables saving and recovers on the next good document');

    // An exception while loading must not leave change tracking switched off.
    await page.evaluate(() => { MoyueProtect.protect = () => { throw new Error('boom'); }; Moyue.setDocument({path:'bad.md', markdown:'x', history:[]}); MoyueProtect.protect = window.__protect; });
    await page.evaluate(() => { messages.length = 0; Moyue.setDocument({path:'ok.md', markdown:'正常', history:[]}); });
    await page.waitForTimeout(150);
    await page.locator('.toastui-editor-ww-container .ProseMirror p').first().click();
    await page.keyboard.type('x');
    await page.waitForTimeout(300);
    assert.ok(await page.evaluate(() => messages.includes('dirty')), 'edits after a failed load are still tracked');
    pass('change tracking survives a failed load');

    assert.deepEqual(errors, []);
    console.log('All editor protection checks passed.');
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exit(1); });
