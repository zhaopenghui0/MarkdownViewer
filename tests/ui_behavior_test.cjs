// Browser-level checks for the outline, dirty notification, welcome page and
// find bar.  Same harness conventions as markdown_shortcuts_test.cjs.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {openEditor} = require('./harness.cjs');

(async () => {
  const root = process.env.WEB_ASSET_ROOT || path.resolve(__dirname, '../assets/web');
  const {browser, page, errors} = await openEditor({viewport:{width:1200,height:700}});
  try {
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

    // Mermaid: loaded lazily, rendered with source hidden until clicked/focused,
    // syntax errors stay expanded, and the widget never leaks into the saved Markdown.
    assert.equal(await page.evaluate(() => !!window.mermaid), false, 'mermaid must not load for ordinary documents');
    const diagram = '```mermaid\nflowchart TD\n  A["开始"] --> B["结束"]\n```\n\n```mermaid\nflowchart TD\n  A -->\n  ((((\n```\n';
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\diagram.md', markdown, welcome:false, history:[]}), diagram);
    await page.waitForFunction(() => document.querySelectorAll('.mermaid-preview svg').length === 1 && document.querySelectorAll('.mermaid-preview.error').length === 1, null, {timeout:30000});
    assert.match(await page.locator('.mermaid-preview svg').first().textContent(), /开始/);
    assert.equal(await page.evaluate(() => Moyue.getMarkdown().trim()), diagram.trim(), 'diagram widget must not change the Markdown');
    // Valid diagram source starts hidden; broken diagram source stays visible.
    const blockDisplays = await page.evaluate(() => [...document.querySelectorAll('.toastui-editor-ww-container .toastui-editor-ww-code-block[data-language="mermaid"]')].map(el => getComputedStyle(el).display));
    assert.deepEqual(blockDisplays, ['none', 'block']);
    // Clicking the preview expands the source for editing; Escape collapses it again.
    await page.locator('.mermaid-preview').first().click();
    await page.waitForFunction(() => getComputedStyle(document.querySelector('.toastui-editor-ww-container .toastui-editor-ww-code-block[data-language="mermaid"]')).display !== 'none');
    await page.evaluate(() => {
      const code = document.querySelector('.toastui-editor-ww-container .ProseMirror pre code') || document.querySelector('.toastui-editor-ww-container .ProseMirror pre');
      const range = document.createRange(); range.selectNodeContents(code); range.collapse(false);
      const selection = getSelection(); selection.removeAllRanges(); selection.addRange(range);
    });
    await page.waitForTimeout(100);
    await page.keyboard.type('\n  B --> C["新增节点"]');
    await page.waitForFunction(() => /新增节点/.test(document.querySelector('.mermaid-preview svg')?.textContent || ''), null, {timeout:15000});
    await page.keyboard.press('Escape');
    await page.waitForFunction(() => getComputedStyle(document.querySelector('.toastui-editor-ww-container .toastui-editor-ww-code-block[data-language="mermaid"]')).display === 'none');
    pass('mermaid: lazy load, hidden source until clicked, inline error expanded, live update, Escape collapses');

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

    // Rendering of constructs the editor itself cannot draw (all by decoration; text unchanged).
    const rich = '[TOC]\n\n# 标题\n\n## 公式\n\n行内 $E=mc^2$ 与价格 $5 和 $10。\n\n$$\n\\int_0^1 x^2 dx\n$$\n\n按 <kbd>Ctrl</kbd>+<kbd>C</kbd>，H<sub>2</sub>O，换行<br>结束。表情 :rocket: 与脚注[^1]。\n\n[^1]: 脚注内容。\n\n<div align="center"><b>居中</b><script>window.hacked=1</script></div>\n';
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\rich.md', markdown, welcome:false, history:[]}), rich);
    await page.waitForFunction(() => document.querySelectorAll('.katex').length >= 2, null, {timeout:20000});
    assert.deepEqual(await page.locator('.md-toc-item').allTextContents(), ['标题', '公式']);
    assert.deepEqual(await page.locator('.md-kbd').allTextContents(), ['Ctrl', 'C']);
    assert.deepEqual(await page.locator('.md-sub').allTextContents(), ['2']);
    assert.ok(await page.locator('.ProseMirror-widget', {hasText:'\u{1F680}'}).count() >= 1, 'emoji shortcode drawn');
    assert.equal(await page.locator('.md-footnote').count(), 1);
    assert.equal(await page.locator('.html-preview b').textContent(), '居中');
    assert.equal(await page.locator('.html-preview script').count(), 0, 'scripts never reach the preview');
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector('.toastui-editor-ww-container .toastui-editor-ww-code-block[data-language="raw-math"]')).display), 'none', 'display math source starts hidden');
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector('.toastui-editor-ww-container .toastui-editor-ww-code-block[data-language="raw-html"]')).display), 'none', 'raw html source starts hidden');
    assert.equal(await page.evaluate(() => window.hacked), undefined);
    assert.equal(await page.evaluate(() => Moyue.getMarkdown().trim()), rich.trim(), 'rendering must not change the Markdown');
    assert.equal(await page.evaluate(() => /\$5 和 \$10/.test(document.querySelector('.toastui-editor-ww-container .ProseMirror').textContent)), true, 'prices stay text');
    pass('math, HTML preview (sanitized), kbd/sub, emoji, footnote mark and [TOC] are drawn; Markdown unchanged');

    // Nested lists keep the indentation style of the file.
    for (const markdown of ['- a\n  - b\n    - c\n- d', '1. x\n   - y\n   - z\n2. w', '- 说明\n\n  ```js\n  let a;\n  ```\n\n- 下一项'.replace('\n\n- 下一项', '\n- 下一项')]) {
      assert.equal(await savedWith(markdown + '\n'), markdown);
    }
    pass('nested list indentation follows the file');

    // Images: broken ones get a placeholder; pasted ones go through the native bridge.
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\img.md', base:'https://document.local/', markdown, welcome:false, history:[]}), '![缺失](nope.png)\n\n![有空格](<my pic.png>)\n');
    await page.waitForSelector('.toastui-editor-ww-container .ProseMirror img.img-broken');
    assert.equal(await page.evaluate(() => document.querySelectorAll('img[src*="%2520"]').length), 0, 'no double encoding of %20');
    await page.evaluate(() => { messages.length = 0; });
    await page.evaluate(() => {
      const file = new File([new Uint8Array([137, 80, 78, 71])], 'shot.png', {type:'image/png'});
      const transfer = new DataTransfer(); transfer.items.add(file);
      const target = document.querySelector('.toastui-editor-ww-container .ProseMirror'); target.focus();
      target.dispatchEvent(new ClipboardEvent('paste', {clipboardData:transfer, bubbles:true, cancelable:true}));
    });
    await page.waitForFunction(() => messages.some(message => /^save-image:\d+:png:/.test(message)));
    await page.evaluate(() => { const id = Number(messages.find(message => message.startsWith('save-image:')).split(':')[1]); Moyue.imageSaved(id, 'img.assets/image-1.png'); });
    await page.waitForFunction(() => Moyue.getMarkdown().includes('](img.assets/image-1.png)'));
    pass('broken image placeholder, no double encoding, pasted image saved through the native bridge');

    // Ctrl+click on links, print layout and HTML export.
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\links.md', base:'https://document.local/', markdown, welcome:false, history:[]}), '[外链](https://example.com) 与 [本地](other.md)\n\n' + Array.from({length:80}, (_, i) => `## 小节 ${i}\n\n正文内容。`).join('\n\n') + '\n');
    await page.evaluate(() => { messages.length = 0; });
    await page.locator('.toastui-editor-ww-container .ProseMirror a', {hasText:'外链'}).click({modifiers:['Control']});
    await page.locator('.toastui-editor-ww-container .ProseMirror a', {hasText:'本地'}).click({modifiers:['Control']});
    assert.deepEqual(await page.evaluate(() => messages.filter(message => message.startsWith('open-link:'))), ['open-link:https://example.com', 'open-link:https://document.local/other.md']);
    await page.emulateMedia({media:'print'});
    const pdf = await page.pdf({format:'A4'});
    assert.ok((pdf.toString('latin1').match(/\/Type\s*\/Page[^s]/g) || []).length > 3, 'a long document prints on several pages');
    await page.emulateMedia({media:'screen'});
    const exported = await page.evaluate(() => Moyue.exportHtml('links'));
    assert.ok(exported.startsWith('<!doctype html>') && exported.includes('小节 79') && !exported.includes('id="sidebar"'));
    pass('Ctrl+click opens links, long documents print on several pages, HTML export is standalone');

    // Footnote click jump, table separator & extra blank lines preservation.
    const formattedDoc = '# 首节\n\n\n第一段包含脚注[^n1]。\n\n' + '填充段落。\n\n'.repeat(28) +
      '| a | b |\n| :-- | --: |\n| 1 | 2 |\n\n[^n1]: 脚注说明正文。\n';
    assert.equal(await savedWith(formattedDoc), formattedDoc.trim());
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\fn.md', markdown, welcome:false, history:[]}), formattedDoc);
    await page.waitForSelector('.toastui-editor-ww-container .ProseMirror .md-footnote');
    await page.locator('.toastui-editor-ww-container .ProseMirror .md-footnote').first().click();
    await page.waitForFunction(() => {
      const def = document.querySelector('[data-language="raw-note"]');
      return def && def.getBoundingClientRect().top >= 0 && def.getBoundingClientRect().top < window.innerHeight;
    });
    await page.locator('.md-note-back').first().dispatchEvent('mousedown');
    await page.waitForFunction(() => {
      const ref = document.querySelector('.toastui-editor-ww-container .ProseMirror .md-footnote');
      return ref && ref.getBoundingClientRect().top >= 0 && ref.getBoundingClientRect().top < window.innerHeight;
    });
    pass('footnote click jumps to definition and back; table separator and extra blank lines preserved');

    // Dark mode toggle & standalone light export.
    await page.evaluate(() => { messages.length = 0; });
    await page.click('#theme-toggle');
    assert.equal(await page.evaluate(() => document.documentElement.dataset.theme), 'dark');
    assert.equal(await page.evaluate(() => localStorage.getItem('moyue.theme')), 'dark');
    assert.ok(await page.evaluate(() => messages.includes('theme:dark')));
    const lightExport = await page.evaluate(() => Moyue.exportHtml('dark-check'));
    assert.ok(lightExport.includes('background:#fff') && !/<html[^>]*data-theme="dark"/.test(lightExport));
    await page.click('#theme-toggle');
    assert.equal(await page.evaluate(() => document.documentElement.dataset.theme), 'light');
    pass('dark mode toggles, persists, and keeps HTML export light');

    // Read-only preview for large documents: fast render, Mermaid, nested lists, ref links,
    // cross-chunk blocks, outline, find focus restoration, and save protection.
    const bigRo = [
      '[TOC]', '',
      Array.from({length:145}, (_, i) => `## 大节 ${i}\n\n内容 ${i}，行内 $x^2$，关键词FINDME，脚注[^f1]。`).join('\n\n'),
      '',
      '<div>', '  <b>跨分块 HTML</b>', '</div>', '',
      '$$\n\\int_0^1 x^2 dx\n$$', '',
      '```mermaid\nflowchart LR\n  X["只读图"] --> Y["完成"]\n```', '',
      '- 外层', '  - 内层子项', '',
      '引用链接 [官网][home] 与硬换行  \n下一行。', '',
      '[home]: https://example.org', '',
      '[^f1]: 只读脚注。', ''
    ].join('\n');
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\huge.md', markdown, readOnly:true, welcome:false, history:[]}), bigRo);
    await page.waitForFunction(() => document.getElementById('app').classList.contains('readonly') && document.getElementById('state').textContent === '只读预览', null, {timeout:15000});
    await page.waitForFunction(() => document.querySelectorAll('#readonly-body .mermaid-preview svg').length === 1 && document.querySelectorAll('#readonly-body .katex').length >= 146, null, {timeout:15000});
    assert.equal(await page.locator('#readonly-body .md-footnote').count(), 145, 'read-only footnote marks preserved');
    assert.equal(await page.locator('#readonly-banner').isVisible(), true);
    assert.equal(await page.locator('#outline .outline-item').count(), 145);
    assert.equal(await page.locator('#readonly-body ul ul li').textContent(), '内层子项');
    assert.equal(await page.locator('#readonly-body a[href="https://example.org"]').textContent(), '官网');
    assert.equal(await page.locator('#readonly-body .html-preview b').textContent(), '跨分块 HTML');
    assert.equal(await page.evaluate(() => { try { Moyue.getMarkdownForSave(); return 'saved'; } catch (e) { return 'blocked'; } }), 'blocked');
    await page.keyboard.press('Control+f');
    await page.fill('#find-input', 'FINDME');
    await page.waitForFunction(() => document.getElementById('find-status').textContent === '1/145');
    await page.keyboard.press('Escape');
    assert.equal(await page.evaluate(() => document.activeElement?.id), 'readonly-view', 'closing find returns focus to read-only view');
    await page.evaluate(() => { messages.length = 0; });
    await page.evaluate(() => Moyue.exportHtmlWithFonts('math-export'));
    await page.waitForFunction(() => messages.some(m => m.startsWith('export-html-ready:')), null, {timeout:15000});
    const fontExport = await page.evaluate(() => messages.find(m => m.startsWith('export-html-ready:')));
    assert.ok(fontExport.includes('data:font/woff2;base64,') && !/#sidebar\s*\{/.test(fontExport), 'exported HTML embeds KaTeX fonts and drops UI CSS');
    pass('read-only preview renders Mermaid/math/HTML/nested lists/ref links across chunks, restores find focus, and exports inlined fonts');

    // loadFailed flag from native side blocks saving cleanly.
    await page.evaluate(() => Moyue.setDocument({path:'C:\\notes\\missing.md', markdown:'', loadFailed:true, welcome:false, history:[]}));
    assert.equal(await page.locator('#state').textContent(), '无法载入，已禁止保存');
    assert.equal(await page.evaluate(() => { try { Moyue.getMarkdownForSave(); return 'saved'; } catch (e) { return 'blocked'; } }), 'blocked');
    pass('native loadFailed state disables saving');

    // File tree tab & multi-tab bar protocol.
    await page.evaluate(() => { messages.length = 0; });
    await page.click('#tab-files');
    assert.ok(await page.evaluate(() => messages.some(m => m.startsWith('list-dir:'))));
    await page.evaluate(() => Moyue.setDirListing({path:'C:\\notes', root:true, entries:[{name:'sub', path:'C:\\notes\\sub', isDir:true},{name:'a.md', path:'C:\\notes\\a.md', isDir:false}]}));
    assert.deepEqual(await page.locator('#filetree .ft-name').allTextContents(), ['sub', 'a.md']);
    await page.locator('#filetree .ft-row', {hasText:'sub'}).click();
    assert.ok(await page.evaluate(() => messages.includes('list-dir:C:\\notes\\sub')));
    await page.evaluate(() => { messages.length = 0; });
    await page.locator('#filetree .ft-row', {hasText:'a.md'}).click();
    assert.ok(await page.evaluate(() => messages.includes('open-history:C:\\notes\\a.md')));
    // Opening a document from another folder switches the visible file tree root.
    await page.evaluate(() => { messages.length = 0; Moyue.setDocument({path:'D:\\other\\b.md', markdown:'# b', welcome:false, history:[]}); });
    assert.ok(await page.evaluate(() => messages.includes('list-dir-root:D:\\other')));
    await page.click('#tab-outline');
    await page.evaluate(() => Moyue.setTabs([{id:1,title:'one.md',path:'C:\\notes\\one.md',dirty:true},{id:2,title:'two.md',path:'C:\\notes\\two.md',dirty:false}], 1));
    assert.equal(await page.locator('#tabs .tab-item').count(), 2);
    assert.equal(await page.locator('#tabs .tab-dot').count(), 1);
    await page.evaluate(() => { messages.length = 0; });
    await page.locator('#tabs .tab-item').nth(1).click();
    await page.locator('#tabs .tab-close').nth(0).click();
    await page.keyboard.press('Control+w');
    await page.keyboard.press('Control+Tab');
    assert.deepEqual(await page.evaluate(() => messages.filter(m => /^(switch-tab|close-tab|command:(next|prev)-tab)/.test(m))), ['switch-tab:2', 'close-tab:1', 'close-tab:1', 'command:next-tab']);
    pass('file tree lazy loading and multi-tab bar protocol work');

    // Dropped image goes through the same native bridge as pasted image.
    await page.evaluate(markdown => Moyue.setDocument({path:'C:\\notes\\drop.md', base:'https://document.local/', markdown, welcome:false, history:[]}), '拖入测试\n');
    await page.evaluate(() => { messages.length = 0; });
    await page.evaluate(() => {
      const file = new File([new Uint8Array([137, 80, 78, 71])], 'drop.png', {type:'image/png'});
      const transfer = new DataTransfer(); transfer.items.add(file);
      const target = document.querySelector('.toastui-editor-ww-container .ProseMirror');
      target.dispatchEvent(new DragEvent('drop', {dataTransfer:transfer, bubbles:true, cancelable:true}));
    });
    await page.waitForFunction(() => messages.some(message => /^save-image:\d+:png:/.test(message)));
    pass('dropped image goes through the native save-image bridge');

    // Rounded in-app modal dialog: renders buttons, traps Tab, Enter picks primary, Escape cancels.
    await page.evaluate(() => {
      messages.length = 0;
      Moyue.showDialog({
        id: 7, kind: 'question', title: '文件有点大（约 0.56 MB）',
        message: '建议用只读预览打开，秒开且更省内存；也可以直接进入编辑。',
        buttons: [
          {id: 'cancel', label: '取消', style: 'secondary'},
          {id: 'edit', label: '进入编辑', style: 'secondary'},
          {id: 'readonly', label: '只读预览（推荐）', style: 'primary'}
        ]
      });
    });
    assert.equal(await page.locator('#dialog-overlay.show').count(), 1);
    assert.equal(await page.locator('#dialog-actions .dialog-btn').count(), 3);
    assert.equal(await page.evaluate(() => document.activeElement?.dataset.dialogBtn), 'readonly');
    await page.keyboard.press('Escape');
    assert.equal(await page.locator('#dialog-overlay.show').count(), 0);
    assert.ok(await page.evaluate(() => messages.includes('dialog-result:7:cancel')));
    await page.evaluate(() => {
      messages.length = 0;
      Moyue.showDialog({id: 8, kind: 'warning', title: '提示', message: '确认操作', buttons: [{id: 'cancel', label: '取消', style: 'secondary'}, {id: 'ok', label: '确认', style: 'primary'}]});
    });
    await page.keyboard.press('Enter');
    assert.ok(await page.evaluate(() => messages.includes('dialog-result:8:ok')));
    pass('rounded modal dialog renders, focuses primary button, and handles Enter/Escape');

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
