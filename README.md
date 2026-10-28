# 墨阅 Markdown

Windows 本地 Markdown 查看与编辑器。当前版本使用原生 Win32 外壳承载 WebView2，并以 TOAST UI Editor 提供所见即所得编辑。

## 使用

- 运行 `dist\MoYueMarkdown.exe`。
- 使用“文件 > 打开”、`Ctrl+O`、拖入 `.md` / `.markdown` 文件，或把文件路径作为命令行参数传入。
- `Ctrl+S` 保存，`Ctrl+Shift+S` 另存为。
- 点击左侧目录跳转到对应标题；标题栏的侧栏箭头可收起或展开目录。
- 鼠标位于代码块时按 `Ctrl+Alt+L` 格式化受支持语言的代码块。

所有文档均在本地处理。相对路径图片以 Markdown 文件所在目录作为基准加载。

输入 Markdown 时，仅通过 ProseMirror 事务转换当前编辑位置，不重载整篇文档：

- 行首 `#` 至 `######` 加空格转换为标题；`- `、`1. `、`> ` 转换为列表或引用。
- `- [ ] ` 创建任务项；闭合的加粗、斜体、删除线、行内代码和链接会原地渲染。
- 输入代码围栏（如三个反引号加 `javascript`）后回车创建代码块；`---` 后回车创建分隔线。
- 中文输入法组词期间不转换，提交后再处理；表格内只转换行内样式。

交互规则参考 [Typora 官方 Markdown 文档](https://support.typora.io/Markdown-Reference/)。Typora 主程序未开源，当前实现使用 TOAST UI/ProseMirror，不包含 Typora 编辑器源码；光标进入样式文字时展开 Markdown 标记的交互尚未实现。

## 从源码构建

需要 Windows、Microsoft Edge WebView2 Runtime 和 MinGW-w64（C++17）。在 PowerShell 中执行：

```powershell
.\build.ps1
```

输出为 `dist\MoYueMarkdown.exe`。构建会将 `assets\web` 复制到 `dist\web`，并部署所需的 `WebView2Loader.dll`。

运行下面的命令可测试代码块格式化器：

```powershell
.\test.ps1
```

实时编辑回归测试位于 `tests\markdown_shortcuts_test.cjs`，需要 Node.js、Playwright 及其 Chromium。可通过 `PLAYWRIGHT_PACKAGE`、`CHROMIUM_PATH` 指定本地路径，通过 `WEB_ASSET_ROOT` 验证发布目录中的资源。

实际文档的表格编辑及保存往返测试为 `tests\document_regression_test.cjs`，需设置 `MARKDOWN_CONTEXT_FILE` 为输入文件；测试只读原文件，将副本写到 `dist\tests\真实文档回归`（可通过 `REGRESSION_OUTPUT_DIR` 更换目录）。最近一次桌面程序保存实测及范围见 [实际文件回归记录](tests/REGRESSION-2026-10-28.md)。

## 源码结构

- `src\webview_main.cpp`：Win32 窗口、文件操作、拖放、WebView2 通信和代码格式化命令。
- `src\code_formatter.cpp`：JSON、XML/HTML、SQL 和常见编程语言的代码格式化。
- `assets\web\index.html`：编辑器界面、目录、样式和编辑行为。
- `src\app.rc`、`src\moyue.ico`：应用程序资源。

`versions` 目录保存了旧实现的历史快照，不参与当前构建；若不需要回退，可单独手动删除。
