const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const {chromium} = require(process.env.PLAYWRIGHT_PACKAGE || 'playwright');

(async () => {
  assert.ok(process.env.MARKDOWN_CONTEXT_FILE, 'MARKDOWN_CONTEXT_FILE must name a real document');
  const source = path.resolve(process.env.MARKDOWN_CONTEXT_FILE);
  const hash = file => crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
  const originalHash = hash(source);
  const root = process.env.WEB_ASSET_ROOT || path.resolve(__dirname, '../assets/web');
  const output = process.env.REGRESSION_OUTPUT_DIR || path.resolve(__dirname, '../dist/tests/真实文档回归');
  fs.mkdirSync(output, {recursive:true});
  fs.copyFileSync(path.join(__dirname,'fixtures/regression-image.svg'),path.join(output,'regression-image.svg'));
  const initial = fs.readFileSync(source,'utf8').replace(/^\uFEFF/,'') + '\n\n' + fs.readFileSync(path.join(__dirname,'fixtures/document-regression.md'),'utf8');
  const nativeInput = path.join(output,'实际文件综合回归.md');
  const roundtrip = path.join(output,'浏览器保存重开.md');
  const browser = await chromium.launch({headless:true, executablePath:process.env.CHROMIUM_PATH});
  const page = await browser.newPage({viewport:{width:1440,height:1000}});
  page.setDefaultTimeout(4000);
  const errors=[], checks=[];
  const pass = name => {checks.push(name); console.log('PASS:', name);};
  page.on('pageerror',error=>errors.push(error.message));
  await page.route('https://moyue.local/**',async route=>{
    const name=new URL(route.request().url()).pathname.slice(1)||'index.html';
    const file=path.join(root,name);
    if(!fs.existsSync(file)) return route.fulfill({status:404,body:''});
    let body=fs.readFileSync(file);
    if(name==='index.html') body=body.toString().replace('<script src="toastui-editor-all.min.js"></script>', `<script src="toastui-editor-all.min.js"></script><script>
      window.chrome={webview:{postMessage(message){(window.messages ||= []).push(message);}}};
      toastui.Editor=class extends toastui.Editor{constructor(options){super(options);window.testEditor=this;}};
    </script>`);
    return route.fulfill({body,contentType:name.endsWith('.html')?'text/html':name.endsWith('.css')?'text/css':'application/javascript'});
  });
  await page.route('https://document.local/**',async route=>{
    if(new URL(route.request().url()).pathname==='/regression-image.svg') return route.fulfill({body:fs.readFileSync(path.join(output,'regression-image.svg')),contentType:'image/svg+xml'});
    return route.fulfill({status:404,body:''});
  });
  const surface=page.locator('.toastui-editor-ww-container .ProseMirror');
  async function load(markdown) {
    await page.evaluate(({markdown,file})=>Moyue.setDocument({path:file,base:'https://document.local/',markdown,history:[file]}),{markdown,file:nativeInput});
    await page.waitForTimeout(70);
  }
  async function snapshot() {
    return surface.evaluate(el=>({
      headings:[...el.querySelectorAll('h1,h2,h3,h4,h5,h6')].map(n=>[n.tagName,n.textContent]),
      tables:[...el.querySelectorAll('table')].map(t=>[...t.rows].map(r=>[...r.cells].map(c=>({text:c.innerText,align:c.getAttribute('align')||'',html:c.innerHTML.replace(/ class="[^"]*"/g,'')})))),
      code:[...el.querySelectorAll('pre')].map(n=>n.textContent),
      links:[...el.querySelectorAll('a')].map(n=>[n.textContent,n.getAttribute('href')]),
      images:[...el.querySelectorAll('img[alt]')].filter(n=>n.alt).map(n=>[n.alt,n.getAttribute('src')]),
      tasks:[...el.querySelectorAll('li.task-list-item')].map(n=>[n.textContent,n.classList.contains('checked')])
    }));
  }
  try {
    await page.goto('https://moyue.local/index.html');
    await page.waitForFunction(()=>window.Moyue);
    await load(initial);
    const baseline=await snapshot();
    assert.ok(baseline.tables.length>=4);
    assert.ok(await surface.locator('img[alt="本地回归图示"]').evaluate(n=>n.complete && n.naturalWidth>0));
    const beforeTables=baseline.tables.slice(0,-1);
    const table=surface.locator('table').last();
    const rows=await table.locator('tr').count();
    await table.getByText('回归单元A',{exact:true}).click();
    await page.keyboard.press('Home');
    await page.keyboard.press('Shift+End');
    await page.keyboard.insertText('单元格中文修改');
    assert.equal(await table.locator('td').first().textContent(),'单元格中文修改');
    await page.keyboard.press('Tab');
    await page.keyboard.insertText('Tab导航');
    assert.match(await table.locator('td').nth(1).textContent(),/Tab导航/);
    await page.keyboard.press('Shift+Tab');
    await page.keyboard.press('End');
    await page.keyboard.insertText('|竖线');
    assert.match(await table.locator('td').first().textContent(),/\|竖线/);
    await page.keyboard.press('Enter');
    await page.keyboard.insertText('第二行');
    assert.equal(await table.locator('tr').count(),rows);
    assert.equal(await table.locator('td').count(),6);
    assert.match(await table.locator('td').first().textContent(),/第二行/);
    assert.ok((await table.locator('td').first().locator('br').count())>0 || (await table.locator('td').first().locator('p').count())>1);
    pass('实际文档中的表格：中文替换、Tab/Shift+Tab、竖线和单元格换行');

    await table.locator('td').nth(1).click();
    await page.keyboard.press('End');
    await page.keyboard.type(' **表格内新增样式**',{delay:15});
    assert.equal(await table.locator('td').nth(1).locator('strong').textContent(),'表格内新增样式');
    assert.equal(await table.locator('td code').textContent(),'原有代码');
    pass('表格内新增加粗不破坏原有行内代码或相邻单元格');

    const beforeStructure=(await snapshot()).tables.at(-1);
    await table.locator('td').last().click();
    await page.keyboard.press('End');
    await page.keyboard.press('Tab');
    const afterTabRows=await table.locator('tr').count();
    if(afterTabRows===rows+1) {
      await page.keyboard.insertText('新行内容');
      assert.match(await table.locator('tr').last().textContent(),/新行内容/);
      pass('表格末尾 Tab 新建行并继续编辑');
    } else {
      await table.locator('td').last().click();
      await page.waitForTimeout(70);
      await page.evaluate(()=>testEditor.exec('addRowToDown'));
      await page.waitForTimeout(70);
      assert.equal(await table.locator('tr').count(),rows+1);
      pass('表格行插入命令');
    }
    await table.locator('tr').last().locator('td').first().click();
    await page.waitForTimeout(70);
    await page.evaluate(()=>testEditor.exec('removeRow'));
    await page.waitForTimeout(70);
    assert.equal(await table.locator('tr').count(),rows);
    await table.locator('td').first().click();
    await page.waitForTimeout(70);
    const columns=await table.locator('tr').first().locator('th').count();
    await page.evaluate(()=>testEditor.exec('addColumnToRight'));
    await page.waitForTimeout(70);
    assert.equal(await table.locator('tr').first().locator('th').count(),columns+1);
    await table.locator('tr').nth(1).locator('td').nth(1).click();
    await page.waitForTimeout(70);
    await page.evaluate(()=>testEditor.exec('removeColumn'));
    await page.waitForTimeout(70);
    assert.equal(await table.locator('tr').first().locator('th').count(),columns);
    assert.deepEqual((await snapshot()).tables.at(-1),beforeStructure,'删除刚插入的空行列后，原有内容与对齐应保留');
    pass('表格插入／删除行列后结构正常');

    await surface.locator('p').last().click();
    await page.waitForFunction(()=>testEditor.wwEditor.view.state.selection.$from.parent.textContent==='最后一段用于追加语法测试。');
    await page.keyboard.press('Control+End');
    await page.keyboard.press('Enter');
    await page.keyboard.type('### ');
    await page.keyboard.insertText('综合回归新增标题');
    assert.equal(await surface.locator('h3').last().textContent(),'综合回归新增标题');
    await page.keyboard.press('Enter');
    for(const text of ['**新增加粗** ','*新增斜体* ','~~新增删除线~~ ','`新增代码` ','[新增链接](https://example.com/roundtrip) ']) await page.keyboard.type(text,{delay:10});
    await page.keyboard.insertText('中文与 Emoji 😀，引号 "test"，反斜杠 C:\\test。');
    await page.waitForTimeout(250);
    assert.ok(await page.evaluate(()=>messages.includes('dirty')),'编辑后应通知原生端文档已修改');
    assert.match(await page.evaluate(()=>Moyue.getMarkdown()),/中文与 Emoji 😀/);
    pass('真实文件末尾的标题、行内语法、中文、Emoji 与编辑通知');
    assert.deepEqual((await snapshot()).tables.slice(0,-1),beforeTables,'原有实际文件表格不得被附录编辑改变');
    const edited=await snapshot();
    const markdown=await page.evaluate(()=>Moyue.getMarkdown());
    assert.ok(markdown.includes('](regression-image.svg)'),'保存应保留相对图片地址');
    assert.ok(markdown.includes('\\|竖线'),'保存应转义表格内竖线');
    assert.match(markdown,/### literal/);
    assert.match(markdown,/\*\*literal\*\*/);
    fs.writeFileSync(roundtrip,markdown,'utf8');
    await load(fs.readFileSync(roundtrip,'utf8'));
    assert.deepEqual(await snapshot(),edited,'保存后重开：标题、表格布局、样式、链接、图片与代码必须一致');
    const second=await page.evaluate(()=>Moyue.getMarkdown());
    await load(second);
    assert.equal(await page.evaluate(()=>Moyue.getMarkdown()),second,'第二次保存应稳定');
    fs.writeFileSync(nativeInput,second,'utf8');
    pass('真实磁盘 UTF-8 保存及两次重开：内容与表格结构一致');
    await surface.locator('p').last().click();
    await page.waitForTimeout(70);
    const selectedBefore=await page.evaluate(()=>testEditor.getSelection());
    await page.evaluate(file=>Moyue.setFileMetadata({path:file,base:'https://document.local/',history:[file]}),path.join(output,'另存为 中文 空格.md'));
    assert.equal(await page.locator('#file').textContent(),'另存为 中文 空格.md');
    assert.equal(await page.locator('.history-name').textContent(),'另存为 中文 空格.md');
    assert.deepEqual(await page.evaluate(()=>testEditor.getSelection()),selectedBefore);
    assert.equal(await page.evaluate(()=>Moyue.getMarkdown()),second);
    pass('另存为元数据同步：文件名、历史、内容与光标保持一致');
    assert.equal(hash(source),originalHash,'原文件不可改变');
    assert.deepEqual(errors,[],'编辑器不应抛出异常');
    await surface.locator('h3').last().scrollIntoViewIfNeeded();
    await page.screenshot({path:path.join(output,'web-regression.png')});
    fs.writeFileSync(path.join(output,'web-report.json'),JSON.stringify({source,originalHash,output,checks,errors,nativeInput},null,2),'utf8');
    console.log('NATIVE_INPUT',nativeInput);
  } finally {await browser.close();}
})().catch(error=>{console.error(error);process.exitCode=1;});
