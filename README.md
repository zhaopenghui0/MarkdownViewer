# 墨阅

Windows 本地 Markdown 查看与编辑器。当前版本使用原生 Win32 外壳承载 WebView2，并以 TOAST UI Editor 提供所见即所得编辑。

## 使用

- 运行 `dist\MoYueMarkdown.exe`。
- 使用“文件 > 打开”、`Ctrl+O`、拖入一个或多个 `.md` / `.markdown` 文件，或把文件路径作为命令行参数传入。
- 顶部支持多标签页（复用单个编辑器实例以保持低内存）：点击 `+` 或 `Ctrl+N` 新建标签页，`Ctrl+Tab` / `Ctrl+Shift+Tab` 切换，`Ctrl+W` 或中键关闭，已打开文件不会重复开标签；切换和关闭时均保留或提示未保存修改。
- `Ctrl+S` 保存，`Ctrl+Shift+S` 另存为。
- 左侧栏支持在“大纲”与“文件”（按目录懒加载 `.md` 文件树）间切换；标题栏的侧栏箭头可收起或展开侧栏。
- 标题栏按钮或“视图 > 切换深色模式”可切换深色模式（纯 CSS 变量，导出 HTML 与打印仍保持浅色纸面样式）。
- 鼠标位于代码块时按 `Ctrl+Alt+L` 格式化受支持语言的代码块。
- `` `mermaid `` 代码块、块级公式（`$$...$$`）与 HTML 区块默认仅显示渲染结果（与 Typora 一致），直接点击预览区域或移入光标即可展开“源码 + 实时预览”，失焦或按 `Esc` 自动收起；Mermaid 语法错误时自动保持源码展开。图表库 `mermaid.min.js`（约 2.6 MB）首次遇到时按需加载，普通文档不占内存。
- 数学公式（`$...$` 与 `$$...$$`）使用 KaTeX 渲染（首次遇到时按需加载 `katex\`，约 544 KB）；支持受控 HTML 区块预览（自动过滤 `<script>`/`<iframe>` 等危险标签和事件属性）、行内 HTML（`<kbd>`、`<sub>`、`<sup>`、`<mark>`、`<u>`、`<br>`、HTML 注释）、可点击跳转与返回的脚注（`[^1]` ↔ `↩ 返回引用`）、`[TOC]` 目录和 `:emoji:` 短代码。以上均为装饰渲染，保存的 Markdown 文本不变。
- 代码块按 Typora 的 GitHub 配色着色（Python、JS/TS、Bash、JSON、SQL、HTML、Java、C/C++、Go、Rust 等）；语言标签只在悬停时出现。`==高亮==` 会显示为高亮；`**注意：**这是` 这类解析器不认的加粗会按加粗显示（光标进入时显示原标记），保存的文本不变。
- 粘贴或拖入图片会保存到 `<文档名>.assets\` 目录并插入相对路径链接（未保存的新文档会暂用 data URL）；缺失图片显示带 alt 文本的虚线占位框。
- `Ctrl+点击` 打开链接：网页链接调用系统默认浏览器，相对 `.md` 链接在应用内标签页打开，`#锚点` 跳转到对应标题。
- 支持“文件 > 导出为 HTML”、“导出为 PDF”和“打印”（`Ctrl+P`）。
- `Ctrl+N` 新建，`Ctrl+F` 查找（`Enter` / `Shift+Enter` 上下跳转），`Ctrl+=` / `Ctrl+-` / `Ctrl+0` 缩放。
- 打开超过 50 万字符的大文件时，默认提供轻量只读预览（分帧渲染，不进入重型编辑解析；可点顶部按钮随时切换为编辑模式，只读模式下禁止直接保存）。关闭或重新载入时若有未保存修改会先询问；保存沿用原文件的换行符、BOM、无序列表符号、嵌套列表缩进（2 空格或与编号对齐），以及原样匹配的表格分隔行和多余空行，并通过临时文件替换写入，非 UTF-8 文件不会被当作空文档覆盖。
- 编辑器无法原样往返的写法（front matter、HTML 标签与区块、行内注释、引用式链接、脚注、数学公式、行尾硬换行、嵌套围栏、`<T>` 之类的尖括号文字等）会以“原样块”显示源码，保存时逐字还原，不会被丢弃或改写，详见 `assets\web\protect.js`。文档无法载入时会禁止保存，避免用残留内容覆盖原文件。
- 窗口位置、缩放、历史记录和 WebView2 数据保存在 `%LOCALAPPDATA%\MoYueMarkdown`（可用环境变量 `MOYUE_DATA_DIR` 改到别处，例如便携使用）。
- 为降低内存，默认关闭 WebView2 的 GPU 加速和部分后台服务（实测小文档约 94 MB → 67 MB）；若滚动不够流畅，设置环境变量 `MOYUE_GPU=1` 恢复。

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

如需生成 Windows 安装包（需先安装 Inno Setup 6：`winget install JRSoftware.InnoSetup`）：

```powershell
.\build.ps1 -Installer
```

输出为 `dist\installer\MoYue-Setup-1.0.0-x64.exe`（可用 `-AppVersion` 指定版本号）。安装时支持选择安装模式（仅当前用户免管理员 / 所有用户）和自定义安装目录，升级时自动复用原目录；安装完成页可勾选将「墨阅」设为 `.md` / `.markdown` 默认打开方式（Windows 10/11 若已绑定其他软件，会打开系统“默认应用”供一键确认），卸载时干净清理注册表与快捷方式并保留 `%LOCALAPPDATA%\MoYueMarkdown` 中的历史与设置。

运行下面的命令可测试代码块格式化器：

```powershell
.\test.ps1
```

运行全部测试（含保护、UI、快捷键、排版、回归 6 套测试；首次需先 `npm install`，若 PowerShell 策略拦截 `npm.ps1` 请改用 `npm.cmd`）：

```powershell
npm test
```

额外驱动真实 `dist\MoYueMarkdown.exe` 验证原生壳行为（保存保留 BOM/CRLF、粘贴图片、`Ctrl+点击` 跳转、未保存关闭提示等）：

```powershell
npm run test:native
```

测试通过 `tests\harness.cjs` 自动查找本地 Edge/Chromium，也可用 `PLAYWRIGHT_PACKAGE`、`CHROMIUM_PATH` 和 `WEB_ASSET_ROOT` 覆盖。实际文档回归测试默认使用内置的 `tests\fixtures\regression-source.md`，也可设置 `MARKDOWN_CONTEXT_FILE` 指定其他文件（只读原文件，副本写入 `dist\tests\真实文档回归` 或 `REGRESSION_OUTPUT_DIR`）。最近一次桌面程序保存实测及范围见 [实际文件回归记录](tests/REGRESSION-2026-10-28.md)。

## 源码结构

- `src\webview_main.cpp`：Win32 窗口、文件操作、拖放、WebView2 通信、导出/打印、图片落盘和代码格式化命令。
- `src\code_formatter.cpp`：JSON、XML/HTML、SQL 和常见编程语言的代码格式化。
- `assets\web\index.html`：编辑器界面、目录、装饰渲染、导出 HTML 和编辑行为。
- `assets\web\protect.js`：特殊 Markdown 语法的原样保护与还原。
- `assets\web\katex\`、`assets\web\mermaid.min.js`、`assets\web\prism-bundle.js`：按需加载的公式/图表渲染与语法高亮资源。
- `src\app.rc`、`src\moyue.ico`：应用程序资源。
- `installer\moyue.iss`、`installer\ChineseSimplified.isl`：Inno Setup 6 安装包脚本与简体中文语言文件。
