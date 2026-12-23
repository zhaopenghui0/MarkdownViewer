# 墨阅 应用图标

2026-12-23：在原展开书页图标基础上，于右下角叠加天蓝色圆角方形小写 `m` 角标（候选方案 B），兼顾原有阅读辨识度与小尺寸识别性。

- 母版：`moyue-icon.png`，透明背景 PNG。
- Windows 资源：`../src/moyue.ico`，包含 16、20、24、32、40、48、64、96、128、256 像素的 RGBA 图像。
- 上一版：`moyue-icon-previous.png`、`../src/moyue-previous.ico`。
- 重新封装：`python tools/package_icon.py assets/moyue-icon.png src/moyue.ico`。

## 生成提示词

```text
Use case: logo-brand
Asset type: production Windows desktop application icon for 墨阅 Markdown, a reading and writing Markdown editor.
Primary request: redesign the app icon as a distinctive minimal open-book mark, with two broad folded pages that subtly form an M silhouette, and a single confident ink-like taper integrated into the page shape. Make it elegant, calm, highly legible and not generic clip art.
Style/medium: refined geometric app icon, nearly flat with very subtle depth, crisp broad shapes and optical balance. Dark ink-colored rounded-square tile with a bright paper-white open-book symbol and restrained blue accent compatible with an existing blue-and-ink app identity. No fine lines or tiny decorations.
Composition: one centered finished icon, front view, square canvas, rounded-square tile fills about 90 percent of the canvas, genuinely transparent outer corners and margin. Mark occupies most of the tile with balanced breathing room. Strong silhouette readable at 16, 24, 32 and 48 pixels.
Constraints: original design; no words, no letters added as text, no Chinese characters, no slogans, no watermark; no pen object, no feather, no ornamental flourishes; no surrounding desktop, no mockup, no cast shadow outside the tile; single icon only.
```
