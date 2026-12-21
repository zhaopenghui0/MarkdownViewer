// Pure-JS checks for assets/web/protect.js (no browser needed):
// protect() followed by restore() must give back the original text, and the
// protected text must contain no unsupported construct the editor would drop.
const assert = require('node:assert/strict');
const path = require('node:path');
const P = require(path.resolve(__dirname, '../assets/web/protect.js'));

const squash = s => s.replace(/\r\n/g, '\n').replace(/\n{2,}/g, '\n\n').replace(/\s+$/, '');
const roundTrip = md => P.restore(P.protect(md).text, P.protect(md));

const cases = {
  'front matter': '---\ntitle: 标题\ntags: [a, b]\n---\n\n正文\n',
  'hr at top is not front matter': '---\n\n正文\n',
  'inline comment': '前<!-- 注释 -->后\n',
  'block comment untouched': '<!-- 单独注释 -->\n\n正文\n',
  'inline html tags': '按 <kbd>Ctrl</kbd>+<kbd>C</kbd>，H<sub>2</sub>O，x<sup>2</sup>，<mark>高亮</mark>，<u>下划线</u>\n',
  'br variants': '第一行<br/>第二行<br />第三行<br>\n',
  'html block': '<div align="center">\n  <b>居中</b>\n</div>\n\n正文\n',
  'details split by blank': '<details>\n<summary>点击展开</summary>\n\n隐藏内容\n\n</details>\n',
  'html table': '<table><tr><td>a</td><td>b</td></tr></table>\n',
  'img block': '<p align="center"><img src="a.png" width="200"></p>\n',
  'img alone': '<img src="a.png" width="200">\n',
  'iframe': '<iframe src="https://example.com"></iframe>\n',
  'generics in prose': '泛型 Vec<String> 和 <T> 与 List<int>，a < b > c\n',
  'autolinks stay': '<https://auto.example.com> 与 <me@example.com>\n',
  'pre block': '<pre>\n\n  keep   this\n\n</pre>\n\n后文\n',
  'reference links': '[链接][ref] 与 ![图][img] 与 [ref][]\n\n[ref]: https://ref.example.com "标题"\n[img]: pic.png\n',
  'undefined reference not touched': 'a[i][j] = 1\n',
  'footnote': '脚注引用[^1]。\n\n[^1]: 这是脚注内容。\n    第二行。\n\n后文\n',
  'math': '行内 $E=mc^2$ 与 $a_b$ 公式\n\n$$\n\\int_0^1 x^2 dx\n$$\n\n$$x_1 + y_2$$\n',
  'currency not math': '价格 $5 和 $10，$ 单独\n',
  'bare url underscore': '访问 https://github.com/a/b_c?x=1&y=2 了解。\n',
  'link destination untouched': '[a](http://x.com/a_(b)) [c](<http://x.com/a b>)\n',
  'hard break spaces': '行尾两空格  \n换行\n',
  'hard break backslash': '反斜杠换行\\\n下一行\n',
  'hard break in list': '- 条目一  \n  续行\n- 条目二\n',
  'code untouched': '```html\n<div>x</div>\n<kbd>k</kbd> $a_b$ [^1]\n```\n\n行内 `<kbd>` 与 `$x_1$`\n',
  'chip next to code': '`code`<b>粗</b> 与 <i>x</i>`y`\n',
  'table br kept': '| a | b |\n|---|---|\n| 行1<br>行2 | <kbd>k</kbd> |\n',
  'table math not touched': '| a | b |\n| --- | --- |\n| $x_1$ | $a|b$ |\n',
  'image title': '![alt](a.png "标题") 与 ![b](b.png)\n',
  'subscript tilde': 'H~2~O 与 ~~删除~~ 与 约 ~5 到 ~10\n',
  'cjk emphasis': '**注意：**这是重点。**“引”**文。**（括号）**文字，*（斜）*字\n',
  'normal emphasis untouched': '中文**加粗**中文 和 *斜体* 与 **bold**\n',
  'nested fences': '````md\n```js\nx\n```\n````\n\n后文\n',
  'tilde fence containing backtick fence': '~~~md\n```js\nx\n```\n~~~\n',
  'plain fences untouched': '```js\nlet a = 1;\n```\n',
};

let failures = 0;
for (const [name, md] of Object.entries(cases)) {
  try {
    const state = P.protect(md);
    const back = P.restore(state.text, state);
    assert.equal(squash(back), squash(md), name + ': restore must reproduce the source');
    console.log('PASS: ' + name + (state.islands ? ` (${state.islands} islands)` : ''));
  } catch (error) { failures++; console.error('FAIL: ' + error.message); }
}

// What the editor sees must not contain the constructs it destroys.
const seen = P.protect('---\ntitle: x\n---\n\n前<!-- c -->后 Vec<String> <kbd>k</kbd>\n\n<div>\nx\n</div>\n').text;
assert.ok(!/^---$/m.test(seen), 'front matter delimiter hidden from the editor');
assert.ok(!/<kbd>(?!.*raw)/.test(seen.replace(/`\u2063\u2063[^`]*`/g, '')), 'tags only appear inside islands');
assert.match(seen, /```raw-html\n<div>\nx\n<\/div>\n```/);
assert.match(seen, /```raw-yaml\ntitle: x\n```/);

// Nothing special: text without constructs passes through untouched.
const plain = '# 标题\n\n普通 **文字**。\n\n- a\n- b\n';
assert.equal(P.protect(plain).text, plain);
assert.equal(P.restore(plain, P.protect(plain)), plain);

// The editor drops the backslash of an escaped pipe inside table code: put it back.
assert.equal(P.restore('| a | b |\n| --- | --- |\n| `x|y` | z |\n', null), '| a | b |\n| --- | --- |\n| `x\\|y` | z |\n');
assert.equal(P.restore('```\n| `x|y` |\n```\n', null), '```\n| `x|y` |\n```\n', 'code fences are not table rows');
assert.ok(/\u2063/.test(P.protect('**注意：**这是').text) && !/\u2063/.test(P.protect('中文**加粗**中文').text), 'only the failing emphasis is isolated');

// Editor-generated "<br>" filler between paragraphs of a list item is dropped.
assert.equal(P.restore('* 第一段\n<br>\n    第二段\n', null), '* 第一段\n\n    第二段\n');
// ...but a real <br> that the user wrote survives, because it was an island.
const user = '- a<br>\n';
const st = P.protect(user);
assert.equal(P.restore(st.text, st), user);

// The editor never writes the final newline; a file that had one keeps it, one without stays without.
assert.equal(P.restore('abc', P.protect('abc\n')), 'abc\n');
assert.equal(P.restore('abc', P.protect('abc')), 'abc');
assert.equal(P.restore('', P.protect('')), '');

if (failures) { console.error(failures + ' protect checks failed'); process.exit(1); }
console.log('All protect.js checks passed.');
