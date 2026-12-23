# 墨阅

免费、轻巧、流畅的 Windows 本地 Markdown 阅读与编辑器。

无广告、无账号、无联网依赖，所有文档均在本地处理。基于原生 Win32 + WebView2 与 TOAST UI Editor 构建，兼顾所见即所得的简洁阅读体验与低内存占用。

## 界面预览

| 浅色模式 | 深色模式 |
| --- | --- |
| ![墨阅浅色模式](assets/screenshots/light.png) | ![墨阅深色模式](assets/screenshots/dark.png) |

---

## 下载与安装

### 系统要求
- Windows 10 / 11（64 位）
- Microsoft Edge WebView2 Runtime（Windows 11 已自带；缺失时安装向导会提示前往微软官方页面下载）

### 安装版（推荐）
前往 **[Releases 最新版下载](https://github.com/zhaopenghui0/MarkdownViewer/releases/latest)**，下载并运行 `MoYue-Setup-1.0.0-x64.exe`（约 4.04 MB）：
- 支持选择安装模式：**仅为我安装（免管理员）** 或 **为所有用户安装**，并可自由选择安装目录，后续升级自动复用原目录。
- 可选创建桌面快捷方式及为 `.md` / `.markdown` 添加右键菜单「使用墨阅打开」。
- 安装完成页可勾选 **「设为 .md / .markdown 默认打开方式」**；Windows 10/11 若已绑定其他默认软件，点击「完成」后会自动打开系统“默认应用”供一键确认。
- 卸载时会检测并提示先关闭运行中的「墨阅」窗口，彻底清理程序文件、注册表与快捷方式，仅保留 `%LOCALAPPDATA%\MoYueMarkdown` 中的历史记录与偏好设置。

### 绿色便携版
在 **[Releases 最新版下载](https://github.com/zhaopenghui0/MarkdownViewer/releases/latest)** 下载 `MoYue-1.0.0-win-x64-portable.zip`（约 2.39 MB），解压后运行 `MoYue\MoYueMarkdown.exe` 即可使用。如需将设置、历史记录与缓存保存在自定义目录，可设置环境变量 `MOYUE_DATA_DIR`。

---

## 核心特性

- **流畅的阅读与所见即所得编辑**
  - 即时渲染标题、列表、任务项、引用、表格、分隔线与行内样式（中文输入法组词期间不触发误转换）。
  - 顶部多标签页复用单个编辑器实例，保持低内存占用；支持 `Ctrl+Tab` / `Ctrl+Shift+Tab` 切换、`Ctrl+W` 或中键关闭，已打开文件自动去重。
  - 左侧栏可在「大纲」与「文件」（按目录懒加载 `.md` 文件树）间切换，支持收起 / 展开。
  - 浅色 / 深色模式一键切换，系统标题栏、菜单栏、工具栏、编辑区与圆角弹窗风格统一。

- **丰富的 Markdown 扩展语法（按需加载）**
  - **Mermaid 图表**（约 2.6 MB，首次遇到时按需加载）与 **块级公式**（`$$...$$`）、**HTML 区块**默认仅展示渲染结果；直接点击预览区域或移入光标即可展开「源码 + 实时预览」，失焦或按 `Esc` 收起，Mermaid 语法错误时自动保持源码展开。
  - **KaTeX 数学公式**（`$...$` 与 `$$...$$`，约 544 KB，按需加载）。
  - **受控 HTML 预览**（自动过滤 `<script>` / `<iframe>` 等危险标签与事件属性）、行内 HTML（`<kbd>`、`<sub>`、`<sup>`、`<mark>`、`<u>`、`<br>`、注释）、可点击跳转与返回的脚注（`[^1]` ↔ `↩ 返回引用`）、`[TOC]` 目录、`:emoji:` 短代码与 `==高亮==`。
  - **代码块语法高亮**：GitHub 风格配色（Python、JS/TS、Bash、JSON、SQL、HTML、Java、C/C++、Go、Rust 等），语言标签悬停显示，支持 `Ctrl+Alt+L` 代码格式化。

- **大文件秒开与安全保存**
  - 超过 50 万字符的文档默认进入轻量只读预览（分帧渲染，不卡顿），可随时一键切换为编辑模式。
  - 保存采用临时文件替换写入，沿用原文件的换行符、BOM、无序列表符号、嵌套列表缩进、表格分隔行与多余空行；文件加载失败或处于只读模式时禁止保存，非 UTF-8 文件不会被当作空文档覆盖。
  - front matter、HTML 区块/注释、引用式链接、脚注、数学公式、行尾硬换行、嵌套围栏等特殊语法会以「原样块」保护，保存时逐字还原（详见 [protect.js](assets/web/protect.js)）。

- **图片、链接与导出**
  - 粘贴或拖入图片自动保存至 `<文档名>.assets\` 目录并插入相对路径链接（未保存新文档暂用 data URL）；缺失图片显示带 alt 文本的虚线占位框。
  - `Ctrl+点击` 打开链接：网页调用默认浏览器，相对 `.md` 文件在应用内标签页打开，`#锚点` 跳转到对应标题。
  - 支持导出独立 HTML（保持浅色纸面样式并内嵌 KaTeX 字体）、导出 PDF 与打印（`Ctrl+P`）。

- **低内存优化**
  - 默认关闭 WebView2 GPU 加速与部分后台服务（小文档实测约 94 MB → 67 MB）；如遇滚动不够流畅，可设置环境变量 `MOYUE_GPU=1` 恢复硬件加速。

---

## 常用快捷键

| 快捷键 | 功能 |
| --- | --- |
| `Ctrl+N` | 新建文档 / 标签页 |
| `Ctrl+O` | 打开文件（也支持直接拖入多个 `.md` 文件） |
| `Ctrl+S` / `Ctrl+Shift+S` | 保存 / 另存为 |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | 切换标签页 |
| `Ctrl+W` | 关闭当前标签页 |
| `Ctrl+F` | 文档内查找（`Enter` / `Shift+Enter` 跳转） |
| `Ctrl+Alt+L` | 格式化光标所在代码块 |
| `Ctrl+P` | 打印 |
| `Ctrl+=` / `Ctrl+-` / `Ctrl+0` | 放大 / 缩小 / 实际大小 |
| `Esc` | 收起查找栏、弹窗或图表/公式/HTML 源码编辑态 |

---

## 从源码构建

需要 Windows、Microsoft Edge WebView2 Runtime 与 MinGW-w64（C++17）。

```powershell
# 编译便携版到 dist\
.\build.ps1

# 同时生成 Inno Setup 6 安装包（需先执行 winget install JRSoftware.InnoSetup）
.\build.ps1 -Installer
# 可选指定版本号：
.\build.ps1 -Installer -AppVersion 1.0.0
```

## 测试

```powershell
# 代码块格式化器单元测试
.\test.ps1

# 浏览器级测试（首次需先 npm install；若 PowerShell 策略拦截 npm.ps1 请改用 npm.cmd）
npm test

# 额外驱动真实 dist\MoYueMarkdown.exe 验证原生壳（保存保留 BOM/CRLF、图片落盘、多标签页、关闭弹窗等）
npm run test:native
```

测试通过 `tests\harness.cjs` 自动查找本地 Edge / Chromium，可用 `PLAYWRIGHT_PACKAGE`、`CHROMIUM_PATH`、`WEB_ASSET_ROOT` 覆盖。最近一次实际文档保存回归记录见 [REGRESSION-2026-10-28.md](tests/REGRESSION-2026-10-28.md)。

---

## 目录结构

- `src\webview_main.cpp`：Win32 窗口、DWM 深色标题栏、文件操作、拖放、WebView2 通信、导出/打印、图片落盘、代码格式化命令与运行检测互斥锁。
- `src\code_formatter.cpp`：JSON、XML/HTML、SQL 及常见语言代码格式化。
- `assets\web\index.html`：编辑器界面、主题菜单栏、圆角弹窗、大纲/文件树、多标签页、装饰渲染与导出逻辑。
- `assets\web\protect.js`：特殊 Markdown 语法的原样保护与还原。
- `assets\web\katex\`、`assets\web\mermaid.min.js`、`assets\web\prism-bundle.js`：按需加载的公式/图表渲染与语法高亮资源。
- `installer\moyue.iss`、`installer\ChineseSimplified.isl`：Inno Setup 6 安装脚本与简体中文语言包。
- `src\app.rc`、`src\moyue.ico`：应用程序资源与图标。

---

## 隐私与说明

- 墨阅完全本地运行，不收集、不上传任何文档或使用数据；配置与历史记录保存在 `%LOCALAPPDATA%\MoYueMarkdown`。
- 交互细节参考 [Typora 官方 Markdown 文档](https://support.typora.io/Markdown-Reference/)，不包含 Typora 源码。
- 界面与渲染基于 Microsoft Edge WebView2、[TOAST UI Editor](https://github.com/nhn/tui.editor)、[KaTeX](https://katex.org/)、[Mermaid](https://mermaid.js.org/) 与 [Prism.js](https://prismjs.com/)。
