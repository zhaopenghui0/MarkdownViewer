#pragma once

#include <string>

// Formats a fenced Markdown code block without external tools. Returns false
// for unsupported languages or malformed structured input (for example JSON).
bool FormatCodeBlock(const std::wstring& language,
                     const std::wstring& input,
                     std::wstring& output,
                     std::wstring& message);

