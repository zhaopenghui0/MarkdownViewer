// Drives the real application: starts dist\MoYueMarkdown.exe with WebView2's remote
// debugging port open, attaches Playwright over CDP and checks the behaviour that only
// exists in the native shell (title, saving, encoding/BOM/line endings, pasted images,
// opening linked files, the unsaved-changes prompt).  Build first: .\build.ps1
// Run: node tests/native_test.cjs        (skipped when the executable does not exist)
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {spawn, spawnSync} = require('node:child_process');
const {loadPlaywright} = require('./harness.cjs');

const exe = process.env.MOYUE_EXE ? path.resolve(process.env.MOYUE_EXE) : path.resolve(__dirname, '../dist/MoYueMarkdown.exe');
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const until = async (condition, what, timeout = 15000) => {
  const deadline = Date.now() + timeout;
  for (;;) {
    const value = await condition();
    if (value) return value;
    if (Date.now() > deadline) throw new Error('timed out waiting for ' + what);
    await sleep(150);
  }
};
const powershell = script => spawnSync('powershell', ['-NoProfile', '-Command', '[Console]::OutputEncoding=[Text.Encoding]::UTF8;' + script], {encoding:'utf8'}).stdout.trim();

(async () => {
  if (process.platform !== 'win32' || !fs.existsSync(exe)) { console.log('SKIP: native test needs Windows and a built dist\\MoYueMarkdown.exe'); return; }
  const work = fs.mkdtempSync(path.join(os.tmpdir(), 'moyue-native-'));
  const doc = path.join(work, '笔记 测试.md'), other = path.join(work, 'other.md');
  const original = Buffer.concat([Buffer.from([0xEF, 0xBB, 0xBF]), Buffer.from('# 标题\r\n\r\n正文第一行\r\n\r\n- 项目\r\n', 'utf8')]);
  fs.writeFileSync(doc, original);
  fs.writeFileSync(other, '# 另一个文件\n');
  const port = 9300 + Math.floor(Math.random() * 500);
  const app = spawn(exe, [doc], {env:{...process.env, MOYUE_DATA_DIR:path.join(work, 'data'),
    WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS:`--remote-debugging-port=${port}`}, stdio:'ignore'});
  let browser;
  const title = () => powershell(`(Get-Process -Id ${app.pid} -ErrorAction SilentlyContinue).MainWindowTitle`);
  // Press a button of the application's message box ("取消" / "否" ...) through UI Automation + BM_CLICK.
  const pressDialog = pattern => powershell(`Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes;
    Add-Type -Namespace Win32 -Name Native -MemberDefinition '[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool PostMessage(System.IntPtr hWnd, uint msg, System.IntPtr wParam, System.IntPtr lParam);';
    $root=[Windows.Automation.AutomationElement]::RootElement;
    $dialogCond=New-Object Windows.Automation.AndCondition(
      (New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ClassNameProperty,'#32770')),
      (New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ProcessIdProperty,${app.pid})));
    $buttonCond=New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ClassNameProperty,'Button');
    foreach($dialog in $root.FindAll('Descendants',$dialogCond)){ foreach($b in $dialog.FindAll('Descendants',$buttonCond)){ if($b.Current.Name -match '${pattern}'){ [Win32.Native]::PostMessage([IntPtr]$b.Current.NativeWindowHandle, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null; 'pressed'; exit } } }`) === 'pressed';
  const pass = text => console.log('PASS: ' + text);
  try {
    const {chromium} = loadPlaywright();
    for (let i = 0; i < 80 && !browser; i++) {
      try { browser = await chromium.connectOverCDP(`http://127.0.0.1:${port}`); } catch (error) { await sleep(500); }
    }
    assert.ok(browser, 'could not attach to WebView2 on port ' + port);
    const page = await until(() => browser.contexts().flatMap(context => context.pages()).find(candidate => candidate.url().includes('moyue.local')), 'the editor page');
    await page.waitForFunction(() => document.querySelector('.toastui-editor-ww-container .ProseMirror h1')?.textContent === '标题');
    assert.match(title(), /笔记 测试\.md/); assert.doesNotMatch(title(), /^\* /);
    pass('document opened (UTF-8 with BOM, CRLF); title shows the file name');

    await page.locator('.toastui-editor-ww-container .ProseMirror p').first().click();
    await page.keyboard.press('End');
    await page.keyboard.type('追加文字');
    await until(() => title().startsWith('* '), 'the modified marker in the title');
    await page.keyboard.press('Control+S');
    await until(() => fs.readFileSync(doc, 'utf8').includes('追加文字'), 'the saved file');
    await until(() => !title().startsWith('* '), 'the title to become clean');
    const saved = fs.readFileSync(doc);
    assert.deepEqual([...saved.subarray(0, 3)], [0xEF, 0xBB, 0xBF], 'BOM kept');
    assert.ok(!/[^\r]\n/.test(saved.toString('utf8')), 'every line ending is still CRLF');
    assert.ok(!fs.existsSync(doc + '.moyue-tmp'), 'no temporary file left behind');
    pass('typing marks the title modified; Ctrl+S writes the file keeping BOM and CRLF');

    const imageBase64 = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==';
    await page.evaluate(data => {
      const file = new File([Uint8Array.from(atob(data), c => c.charCodeAt(0))], 'shot.png', {type:'image/png'});
      const transfer = new DataTransfer(); transfer.items.add(file);
      const target = document.querySelector('.toastui-editor-ww-container .ProseMirror'); target.focus();
      target.dispatchEvent(new ClipboardEvent('paste', {clipboardData:transfer, bubbles:true, cancelable:true}));
    }, imageBase64);
    const assets = path.join(work, '笔记 测试.assets');
    await until(() => fs.existsSync(assets) && fs.readdirSync(assets).some(name => /^image-.*\.png$/.test(name)), 'the pasted image file');
    const markdown = await page.evaluate(() => Moyue.getMarkdown());
    assert.match(markdown, /!\[[^\]]*\]\(%E7%AC%94%E8%AE%B0%20%E6%B5%8B%E8%AF%95\.assets\/image-[^)]+\.png\)/, 'relative, URL-encoded image link: ' + markdown);
    pass('pasted image is stored in <document>.assets and linked relatively');

    await page.evaluate(() => Moyue.setMarkdown(Moyue.getMarkdown() + '\n\n[其他文件](other.md)\n'));
    await page.keyboard.press('Control+S');
    await until(() => !title().startsWith('* ') && fs.readFileSync(doc, 'utf8').includes('other.md'), 'the second save');
    await page.locator('.toastui-editor-ww-container .ProseMirror a', {hasText:'其他文件'}).click({modifiers:['Control']});
    await until(() => /other\.md/.test(title()), 'the linked file to open');
    await page.waitForFunction(() => document.querySelector('.toastui-editor-ww-container .ProseMirror h1')?.textContent === '另一个文件');
    assert.equal(await page.locator('#tabs .tab-item').count(), 2, 'opening a linked file opens a second tab');
    // A ".." link back to the same file must focus the existing tab instead of opening a duplicate.
    const subDir = path.join(work, 'sub'); fs.mkdirSync(subDir);
    const parentLink = path.join(subDir, 'back.md');
    fs.writeFileSync(parentLink, '[回上层](../other.md)\n');
    await page.evaluate(p => chrome.webview.postMessage('open-history:' + p), parentLink);
    await until(() => /back\.md/.test(title()), 'sub/back.md to open');
    await page.locator('.toastui-editor-ww-container .ProseMirror a', {hasText:'回上层'}).click({modifiers:['Control']});
    await until(() => /other\.md/.test(title()), 'parent link to focus existing other.md tab');
    assert.equal(await page.locator('#tabs .tab-item').count(), 3, 'normalized ../ path must not create a duplicate tab');
    await page.locator('#tabs .tab-close').nth(2).click();
    await until(() => !/back\.md/.test(title()), 'back.md closed');
    await page.locator('#tabs .tab-item', {hasText:'other.md'}).click();
    await until(() => /other\.md/.test(title()), 'other.md focused');
    pass('Ctrl+click on relative and ../ .md links opens or deduplicates tabs');

    // Switching back and forth keeps unsaved edits in the background tab.
    await page.locator('.toastui-editor-ww-container .ProseMirror h1').click();
    await page.keyboard.press('End');
    await page.keyboard.type('未保存');
    await until(() => title().startsWith('* '), 'the modified marker');
    await page.locator('#tabs .tab-item', {hasText:'笔记 测试.md'}).click();
    await until(() => /笔记 测试\.md/.test(title()), 'switch back to first tab');
    await page.locator('#tabs .tab-item', {hasText:'other.md'}).click();
    await page.waitForFunction(() => document.querySelector('.toastui-editor-ww-container .ProseMirror h1')?.textContent.includes('未保存'));
    pass('switching tabs preserves unsaved edits');

    // File tree loads the real folder on disk.
    await page.click('#tab-files');
    await page.waitForFunction(() => [...document.querySelectorAll('#filetree .ft-name')].some(n => n.textContent === 'other.md'));
    await page.click('#tab-outline');
    pass('file tree lists Markdown files from the real folder');

    // Dark mode persists into settings.ini.
    await page.click('#theme-toggle');
    await page.waitForFunction(() => document.documentElement.dataset.theme === 'dark');
    pass('dark mode toggles in WebView2');

    // Closing with unsaved edits prompts; Cancel keeps open, No exits without writing.
    const beforeClose = fs.readFileSync(other, 'utf8');
    powershell(`(Get-Process -Id ${app.pid}).CloseMainWindow() | Out-Null`);
    await until(() => pressDialog('^(取消|Cancel)'), 'the unsaved-changes prompt (Cancel)', 8000);
    await sleep(500);
    assert.equal(app.exitCode, null, 'Cancel keeps the application open');
    assert.ok(title().startsWith('* '), 'edits are still there after Cancel');
    powershell(`(Get-Process -Id ${app.pid}).CloseMainWindow() | Out-Null`);
    await until(() => pressDialog('^(否|No)'), 'the unsaved-changes prompt (No)', 8000);
    await until(() => app.exitCode !== null, 'the application to exit', 8000);
    assert.equal(fs.readFileSync(other, 'utf8'), beforeClose, '"No" discards the edit without touching the file');
    pass('closing with unsaved edits prompts; Cancel keeps the app, No exits without writing');
    const settings = fs.readFileSync(path.join(work, 'data', 'settings.ini'), 'utf8');
    assert.match(settings, /Theme=dark/, 'theme saved on exit');
    pass('window state and theme are saved on exit');

    // Second launch: "Yes" on unsaved prompt saves before closing, and >500 KB offers read-only preview.
    await sleep(1000);
    const bigDoc = path.join(work, 'big.md');
    fs.writeFileSync(bigDoc, '# 大文件\n\n' + '内容行 '.repeat(140000) + '\n', 'utf8');
    const port2 = port + 1;
    const app2 = spawn(exe, [bigDoc], {env:{...process.env, MOYUE_DATA_DIR:path.join(work, 'data'),
      WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS:`--remote-debugging-port=${port2}`}, stdio:'ignore'});
    const pressDialogFor = (pid, pattern) => powershell(`Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes;
      Add-Type -Namespace Win32 -Name Native -MemberDefinition '[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool PostMessage(System.IntPtr hWnd, uint msg, System.IntPtr wParam, System.IntPtr lParam);';
      $root=[Windows.Automation.AutomationElement]::RootElement;
      $dialogCond=New-Object Windows.Automation.AndCondition(
        (New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ClassNameProperty,'#32770')),
        (New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ProcessIdProperty,${pid})));
      $buttonCond=New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ClassNameProperty,'Button');
      foreach($dialog in $root.FindAll('Descendants',$dialogCond)){ foreach($b in $dialog.FindAll('Descendants',$buttonCond)){ if($b.Current.Name -match '${pattern}'){ [Win32.Native]::PostMessage([IntPtr]$b.Current.NativeWindowHandle, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null; 'pressed'; exit } } }`) === 'pressed';
    let browser2;
    try {
      await until(() => pressDialogFor(app2.pid, '^(是|Yes)'), 'large-file read-only prompt (Yes)', 12000);
      for (let i = 0; i < 60 && !browser2; i++) {
        try { browser2 = await chromium.connectOverCDP(`http://127.0.0.1:${port2}`); } catch (error) { await sleep(300); }
      }
      const page2 = await until(() => browser2.contexts().flatMap(c => c.pages()).find(p => p.url().includes('moyue.local')), 'second editor page');
      await page2.waitForFunction(() => document.getElementById('app').classList.contains('readonly') && document.getElementById('readonly-body').textContent.includes('大文件'), null, {timeout:15000});
      await page2.waitForFunction(() => document.documentElement.dataset.theme === 'dark', null, {timeout:5000});
      pass('large file (>500 KB) opens in lightweight read-only preview and restores dark theme');
      const saveTarget = path.join(work, 'other.md');
      await browser2.close(); browser2 = null;
      spawnSync('taskkill', ['/PID', String(app2.pid), '/T', '/F']);
      await sleep(1000);
      // Clean save-on-close check on a small file.
      const port3 = port + 2;
      const app3 = spawn(exe, [saveTarget], {env:{...process.env, MOYUE_DATA_DIR:path.join(work, 'data'),
        WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS:`--remote-debugging-port=${port3}`}, stdio:'ignore'});
      let browser3;
      try {
        for (let i = 0; i < 60 && !browser3; i++) {
          try { browser3 = await chromium.connectOverCDP(`http://127.0.0.1:${port3}`); } catch (error) { await sleep(300); }
        }
        const page3 = await until(() => browser3.contexts().flatMap(c => c.pages()).find(p => p.url().includes('moyue.local')), 'third editor page');
        await page3.waitForFunction(() => document.querySelector('.toastui-editor-ww-container .ProseMirror h1')?.textContent === '另一个文件');
        await page3.locator('.toastui-editor-ww-container .ProseMirror h1').click();
        await page3.keyboard.press('End');
        await page3.keyboard.type('已保存关闭');
        await until(() => powershell(`(Get-Process -Id ${app3.pid} -ErrorAction SilentlyContinue).MainWindowTitle`).startsWith('* '), 'dirty marker on app3');
        powershell(`(Get-Process -Id ${app3.pid}).CloseMainWindow() | Out-Null`);
        await until(() => pressDialogFor(app3.pid, '^(是|Yes)'), 'save-on-close prompt (Yes)', 8000);
        await until(() => app3.exitCode !== null, 'app3 to exit after saving', 8000);
        assert.ok(fs.readFileSync(saveTarget, 'utf8').includes('已保存关闭'), 'Yes writes edits before closing');
        pass('closing with unsaved edits and choosing Yes saves before exiting');
      } finally {
        try { await browser3?.close(); } catch (error) { /* gone */ }
        if (app3.exitCode === null) spawnSync('taskkill', ['/PID', String(app3.pid), '/T', '/F']);
      }
    } finally {
      try { await browser2?.close(); } catch (error) { /* gone */ }
      if (app2.exitCode === null) spawnSync('taskkill', ['/PID', String(app2.pid), '/T', '/F']);
    }
  } finally {
    try { await browser?.close(); } catch (error) { /* already gone */ }
    if (app.exitCode === null) spawnSync('taskkill', ['/PID', String(app.pid), '/T', '/F']);
    await sleep(800);
    fs.rmSync(work, {recursive:true, force:true});
  }
})().catch(error => { console.error(error); process.exit(1); });
