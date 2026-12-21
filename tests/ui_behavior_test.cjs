// Browser-level checks for the outline, dirty notification, welcome page and
// find bar.  Same harness conventions as markdown_shortcuts_test.cjs.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {chromium} = require(process.env.PLAYWRIGHT_PACKAGE || 'playwright');

(async () => {
  const root = process.env.WEB_ASSET_ROOT || path.resolve(__dirname, '../assets/web');
  const browser = await chromium.launch({headless:true, executablePath:process.env.CHROMIUM_PATH});
  try {
    const page = await browser.newPage({viewport:{width:1200,height:700}});
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    await page.addInitScript(() => {window.chrome = {webview:{postMessage(message){(window.messages ||= []).push(message);}}};});
    await page.route('https://moyue.local/**', route => {
      const name = new URL(route.request().url()).pathname.slice(1) || 'index.html';
      return route.fulfill({body:fs.readFileSync(path.join(root,name)),
        contentType:name.endsWith('.html')?'text/html':name.endsWith('.css')?'text/css':'application/javascript'});
    });
    await page.goto('https://moyue.local/index.html');
    await page.waitForFunction(() => window.Moyue);
    const pass = text => console.log('PASS: ' + text);

    // Welcome page: shown for an empty startup, lists history, hides on edit.
    await page.evaluate(() => Moyue.setDocument({path:'', markdown:'', welcome:true, history:['C:\\notes\\a.md','C:\\notes\\b.md']}));
    assert.equal(await page.locator('#welcome.show').count(), 1);
    assert.equal(await page.locator('#welcome-recent .history-item').count(), 2);
    await page.click('#welcome-new');
    assert.deepEqual(await page.evaluate(() => messages.filter(m => m.startsWith('command:'))), ['command:new']);
    assert.equal(await page.locator('#welcome.show').count(), 0);
    pass('welcome page, recent files and New command');

    // Outline comes from rendered headings: "#" inside code is not a heading.
    const lines = [];
    for (let i = 1; i <= 60; i++) lines.push(`## 小节 ${i}`, '', '正文 '.repeat(40), '');
    lines.splice(4, 0, '```bash', '# 这是注释不是标题', '```', '');
    const markdown = '# 总标题\n\n' + lines.join('\n');
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\long.md', markdown, welcome:false, history:[]}), markdown);
    await page.waitForFunction(() => document.querySelectorAll('#outline .outline-item').length === 61);
    assert.equal(await page.locator('#outline .outline-item', {hasText:'这是注释'}).count(), 0);
    assert.equal(await page.evaluate(() => messages.filter(m => m === 'dirty').length), 0, 'loading must not mark dirty');
    pass('outline built from headings, code comments ignored, load is clean');

    // Clicking scrolls; scrolling moves the highlighted item.
    await page.click('#outline .outline-item:nth-child(40)');
    await page.waitForFunction(() => document.querySelector('#outline .outline-item.active')?.textContent === '小节 39');
    const heading = page.locator('.toastui-editor-ww-container .ProseMirror h2', {hasText:'小节 39'});
    const box = await heading.boundingBox();
    assert.ok(box.y < 160 && box.y > 20, 'target heading should be near the top, got ' + box.y);
    await page.evaluate(() => { document.querySelector('.toastui-editor-ww-container .ProseMirror').parentElement; });
    await page.mouse.move(600, 400);
    await page.mouse.wheel(0, 6000);
    await page.waitForFunction(() => {
      const active = document.querySelector('#outline .outline-item.active');
      return active && Number(active.textContent.replace(/\D/g, '')) > 45;
    });
    pass('outline click scrolls to heading and highlight follows scrolling');

    // Dirty is announced once; the text is not pushed with each keystroke.
    await page.locator('.toastui-editor-ww-container .ProseMirror p').first().click();
    await page.keyboard.type('abc', {delay:20});
    await page.keyboard.type('def', {delay:20});
    await page.waitForTimeout(400);
    assert.equal(await page.evaluate(() => messages.filter(m => m === 'dirty').length), 1);
    assert.equal(await page.evaluate(() => messages.some(m => m.startsWith('changed:'))), false);
    // New headings appear in the outline after the debounce.
    await page.keyboard.press('Enter');
    await page.keyboard.type('## 新增小节 ');
    await page.keyboard.type('说明');
    await page.waitForFunction(() => [...document.querySelectorAll('#outline .outline-item')].some(b => b.textContent === '新增小节 说明' || b.textContent.startsWith('新增小节')));
    // A save that races with typing must not drop the dirty state.
    await page.evaluate(() => { Moyue.getMarkdownForSave(); });
    await page.keyboard.type('x');
    await page.evaluate(() => { messages.length = 0; Moyue.markSaved(); });
    assert.deepEqual(await page.evaluate(() => messages), ['dirty'], 'edit during save keeps dirty');
    await page.evaluate(() => { Moyue.getMarkdownForSave(); Moyue.markSaved(); });
    assert.equal(await page.locator('#state').textContent(), '已保存');
    pass('single dirty notification, outline updates, save race keeps dirty');

    // Find bar.
    await page.keyboard.press('Control+f');
    assert.equal(await page.locator('#findbar.show').count(), 1);
    await page.fill('#find-input', '小节 50');
    await page.waitForTimeout(150);
    assert.equal(await page.locator('#find-status').textContent(), '1/1');
    assert.equal(await page.evaluate(() => CSS.highlights.get('find-current').size), 1);
    const found = await page.locator('.toastui-editor-ww-container .ProseMirror h2', {hasText:'小节 50'}).boundingBox();
    assert.ok(found.y > 0 && found.y < 700, 'match scrolled into view, y=' + found.y);
    await page.fill('#find-input', '不存在的文字xyz');
    await page.waitForTimeout(150);
    assert.equal(await page.locator('#find-status').textContent(), '无结果');
    await page.fill('#find-input', '小节 5');
    await page.waitForTimeout(150);
    assert.equal(await page.locator('#find-status').textContent(), '1/11');
    await page.press('#find-input', 'Enter');
    assert.equal(await page.locator('#find-status').textContent(), '2/11');
    await page.press('#find-input', 'Shift+Enter');
    await page.press('#find-input', 'Shift+Enter');
    assert.equal(await page.locator('#find-status').textContent(), '11/11', 'wraps backwards');
    assert.equal(await page.evaluate(() => document.activeElement.id), 'find-input', 'focus stays in find box');
    await page.press('#find-input', 'Escape');
    assert.equal(await page.locator('#findbar.show').count(), 0);
    assert.equal(await page.evaluate(() => CSS.highlights.has('find-all')), false);
    // The match is selected shortly after the editor regains focus.
    await page.waitForFunction(() => /小节 5/.test(String(getSelection())), null, {timeout:3000});
    const first = '11 matches';
    pass('Ctrl+F find bar: match, no result, next, Escape (' + first + ')');

    // Sidebar preference is remembered.
    await page.evaluate(() => Moyue.toggleOutline());
    assert.equal(await page.evaluate(() => localStorage.getItem('moyue.sidebar')), 'collapsed');
    await page.evaluate(() => Moyue.toggleOutline());

    // Mermaid: loaded lazily, rendered under the block, errors shown inline,
    // and the widget never leaks into the saved Markdown.
    assert.equal(await page.evaluate(() => !!window.mermaid), false, 'mermaid must not load for ordinary documents');
    const diagram = '```mermaid\nflowchart TD\n  A["开始"] --> B["结束"]\n```\n\n```mermaid\nflowchart TD\n  A -->\n  ((((\n```\n';
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\diagram.md', markdown, welcome:false, history:[]}), diagram);
    await page.waitForFunction(() => document.querySelectorAll('.mermaid-preview svg').length === 1 && document.querySelectorAll('.mermaid-preview.error').length === 1, null, {timeout:30000});
    assert.match(await page.locator('.mermaid-preview svg').first().textContent(), /开始/);
    assert.equal(await page.evaluate(() => Moyue.getMarkdown().trim()), diagram.trim(), 'diagram widget must not change the Markdown');
    await page.locator('.toastui-editor-ww-container .ProseMirror pre').first().click();
    await page.evaluate(() => {
      const code = document.querySelector('.toastui-editor-ww-container .ProseMirror pre code') || document.querySelector('.toastui-editor-ww-container .ProseMirror pre');
      const range = document.createRange(); range.selectNodeContents(code); range.collapse(false);
      const selection = getSelection(); selection.removeAllRanges(); selection.addRange(range);
    });
    await page.waitForTimeout(100);
    await page.keyboard.type('\n  B --> C["新增节点"]');
    await page.waitForFunction(() => /新增节点/.test(document.querySelector('.mermaid-preview svg')?.textContent || ''), null, {timeout:15000});
    pass('mermaid: lazy load, diagram preview, inline error, live update, Markdown unchanged');

    // Code blocks: syntax colours are decorations only; the language tag shows on hover.
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\code.md', markdown, welcome:false, history:[]}),
      '```python\nimport os\nprint("hi", 42)  # note\n```\n\n```\nplain\n```\n');
    await page.waitForSelector('.toastui-editor-ww-code-block pre .tok-keyword');
    assert.ok(await page.locator('.toastui-editor-ww-code-block pre .tok-string').count() >= 1);
    assert.ok(await page.locator('.toastui-editor-ww-code-block pre .tok-comment').count() >= 1);
    assert.equal(await page.locator('.toastui-editor-ww-code-block:nth-of-type(2) pre [class^=tok-]').count(), 0, 'no language, no colours');
    assert.equal(await page.evaluate(() => Moyue.getMarkdown().trim()), '```python\nimport os\nprint("hi", 42)  # note\n```\n\n```\nplain\n```', 'highlighting must not change the Markdown');
    const labelOpacity = () => page.evaluate(() => getComputedStyle(document.querySelector('.toastui-editor-ww-code-block'), ':after').opacity);
    await page.mouse.move(5, 5);
    await page.waitForTimeout(300);
    assert.equal(await labelOpacity(), '0');
    const codeBox = await page.locator('.toastui-editor-ww-code-block').first().boundingBox();
    await page.mouse.move(codeBox.x + codeBox.width / 2, codeBox.y + codeBox.height / 2);
    await page.waitForTimeout(250);
    assert.equal(await labelOpacity(), '1');
    await page.mouse.click(codeBox.x + codeBox.width - 30, codeBox.y + 20);
    assert.equal(await page.locator('.toastui-editor-ww-code-block-language input').count(), 1, 'language editor still opens');
    pass('code blocks: syntax colours, hover-only language tag, language editor');

    // Inline styling by decoration: emphasis the parser rejects is drawn as bold with
    // hidden markers (shown again under the caret); ==highlight==; text unchanged.
    const styled = '**注意：**这是重点。**“引”**文。*斜体：*后文 与 ==高亮文字== 和 **粗体**。';
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\style.md', markdown, welcome:false, history:[]}), styled + '\n');
    await page.waitForSelector('.md-highlight');
    assert.deepEqual(await page.locator('.md-strong').allTextContents(), ['注意：', '“引”']);
    assert.deepEqual(await page.locator('.md-em').allTextContents(), ['斜体：']);
    assert.deepEqual(await page.locator('.md-highlight').allTextContents(), ['高亮文字']);
    assert.equal(await page.evaluate(() => Moyue.getMarkdown().trim()), styled, 'styling must not change the Markdown');
    const hiddenBefore = await page.locator('.md-hide').count();
    await page.evaluate(() => {
      const bold = document.querySelector('.md-strong'), range = document.createRange();
      range.setStart(bold.firstChild, 1); range.collapse(true);
      const selection = getSelection(); selection.removeAllRanges(); selection.addRange(range);
      document.querySelector('.toastui-editor-ww-container .ProseMirror').focus();
    });
    await page.waitForFunction(count => document.querySelectorAll('.md-hide').length < count, hiddenBefore);
    pass('inline styling: hidden-marker bold/italic, highlight, caret reveals markers, Markdown unchanged');

    // A large document announces itself before the page blocks on parsing it, and
    // cannot be exported (saved) half-loaded.
    const large = Array.from({length:2000}, (_, i) => `第 ${i} 段：` + '正文内容。'.repeat(14)).join('\n\n');
    assert.ok(large.length > 150000);
    const pending = await page.evaluate(markdown => {
      Moyue.setDocument({path:'C:\\notes\\large.md', markdown, welcome:false, history:[]});
      let exportError = '';
      try { Moyue.getMarkdownForSave(); } catch (error) { exportError = String(error.message); }
      return {state:document.getElementById('state').textContent, exportError};
    }, large);
    assert.equal(pending.state, '正在载入…');
    assert.match(pending.exportError, /not loaded/);
    await page.waitForFunction(() => document.getElementById('state').textContent === '就绪', null, {timeout:30000});
    assert.equal(await page.evaluate(() => Moyue.getMarkdown().length > 150000), true);
    pass('large documents: loading status first, no export while pending');

    // Saving keeps the bullet marker the file used ("*" is only what the editor writes).
    const savedWith = async markdown => {
      await page.evaluate(text => Moyue.setDocument({path:'C:\\notes\\bullets.md', markdown:text, welcome:false, history:[]}), markdown);
      await page.waitForFunction(() => document.getElementById('state').textContent === '就绪');
      return page.evaluate(() => Moyue.getMarkdown().trim());
    };
    assert.equal(await savedWith('- 一\n- 二\n\n> - 引用\n\n```\n* 代码里的星号\n```\n'), '- 一\n- 二\n\n> - 引用\n\n```\n* 代码里的星号\n```');
    assert.match(await savedWith('* 甲\n* 乙\n'), /^\* 甲\n\* 乙$/);
    assert.match(await savedWith('+ 甲\n+ 乙\n'), /^\+ 甲\n\+ 乙$/);
    assert.match(await savedWith('- [ ] 待办\n- [x] 完成\n'), /^- \[ \] 待办\n- \[x\] 完成$/);
    pass('bullet marker follows the file, code blocks untouched');

    // Shortcuts reach the native side.

    await page.evaluate(() => { messages.length = 0; });

    await page.keyboard.press('Control+n');
    await page.keyboard.press('Control+=');
    await page.keyboard.press('Control+-');
    await page.keyboard.press('Control+0');
    const commands = await page.evaluate(() => messages.filter(m => m.startsWith('command:')));
    assert.deepEqual(commands, ['command:new', 'command:zoom-in', 'command:zoom-out', 'command:zoom-reset']);
    pass('New and zoom shortcuts forwarded');

    assert.deepEqual(errors, []);
    console.log('All UI behaviour checks passed.');
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exit(1); });
