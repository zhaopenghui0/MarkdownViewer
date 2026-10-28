#include "code_formatter.h"

#include <algorithm>
#include <cwctype>
#include <set>
#include <sstream>
#include <vector>

namespace {

std::wstring Lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), towlower);
    return value;
}

std::wstring Trim(const std::wstring& value) {
    size_t first = 0;
    while (first < value.size() && iswspace(value[first])) ++first;
    size_t last = value.size();
    while (last > first && iswspace(value[last - 1])) --last;
    return value.substr(first, last - first);
}

std::wstring NormalizeLanguage(std::wstring language) {
    language = Lower(Trim(language));
    size_t separator = language.find_first_of(L" \t{,");
    if (separator != std::wstring::npos) language.resize(separator);
    if (language == L"c++") return L"cpp";
    if (language == L"js") return L"javascript";
    if (language == L"ts") return L"typescript";
    if (language == L"cs") return L"csharp";
    if (language == L"htm") return L"html";
    if (language == L"yml") return L"yaml";
    if (language == L"py") return L"python";
    if (language == L"ps1") return L"powershell";
    if (language == L"sh") return L"shell";
    return language;
}

std::wstring NormalizeWhitespace(const std::wstring& input, bool tabsToSpaces) {
    std::wstring normalized;
    normalized.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == L'\r') {
            if (i + 1 < input.size() && input[i + 1] == L'\n') ++i;
            normalized += L'\n';
        } else {
            normalized += input[i];
        }
    }
    std::wstringstream stream(normalized);
    std::wstring line;
    std::wstring result;
    bool first = true;
    while (std::getline(stream, line)) {
        if (tabsToSpaces) {
            std::wstring expanded;
            int column = 0;
            for (wchar_t c : line) {
                if (c == L'\t') {
                    int count = 4 - column % 4;
                    expanded.append(static_cast<size_t>(count), L' ');
                    column += count;
                } else {
                    expanded += c;
                    ++column;
                }
            }
            line.swap(expanded);
        }
        while (!line.empty() && (line.back() == L' ' || line.back() == L'\t'))
            line.pop_back();
        if (!first) result += L'\n';
        result += line;
        first = false;
    }
    while (!result.empty() && result.back() == L'\n') result.pop_back();
    return result;
}

void AddIndent(std::wstring& output, int level) {
    output.append(static_cast<size_t>(std::max(0, level) * 4), L' ');
}

void NewLine(std::wstring& output, int level) {
    while (!output.empty() && (output.back() == L' ' || output.back() == L'\t'))
        output.pop_back();
    if (!output.empty() && output.back() != L'\n') output += L'\n';
    AddIndent(output, level);
}

bool FormatJson(const std::wstring& input, std::wstring& output,
                std::wstring& message) {
    output.clear();
    int indent = 0;
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    wchar_t previousSignificant = 0;
    for (wchar_t c : input) {
        if (inString) {
            output += c;
            if (escaped) escaped = false;
            else if (c == L'\\') escaped = true;
            else if (c == L'"') inString = false;
            continue;
        }
        if (c == L'"') {
            inString = true;
            output += c;
        } else if (c == L'{' || c == L'[') {
            output += c;
            ++indent;
            ++depth;
            NewLine(output, indent);
        } else if (c == L'}' || c == L']') {
            if (depth == 0) {
                message = L"JSON 括号不匹配，未修改代码块";
                return false;
            }
            --indent;
            --depth;
            if (previousSignificant != L'{' && previousSignificant != L'[')
                NewLine(output, indent);
            else {
                while (!output.empty() && iswspace(output.back())) output.pop_back();
            }
            output += c;
        } else if (c == L',') {
            output += c;
            NewLine(output, indent);
        } else if (c == L':') {
            output += L": ";
        } else if (!iswspace(c)) {
            output += c;
        }
        if (!iswspace(c)) previousSignificant = c;
    }
    if (inString || depth != 0) {
        message = L"JSON 内容不完整，未修改代码块";
        return false;
    }
    output = Trim(output);
    message = L"JSON 已格式化";
    return true;
}

bool IsXmlVoidTag(const std::wstring& name) {
    static const std::set<std::wstring> tags = {
        L"area", L"base", L"br", L"col", L"embed", L"hr", L"img",
        L"input", L"link", L"meta", L"param", L"source", L"track", L"wbr"};
    return tags.count(Lower(name)) != 0;
}

bool FormatXml(const std::wstring& input, std::wstring& output,
               std::wstring& message) {
    output.clear();
    int indent = 0;
    size_t position = 0;
    while (position < input.size()) {
        size_t open = input.find(L'<', position);
        if (open == std::wstring::npos) {
            std::wstring text = Trim(input.substr(position));
            if (!text.empty()) { NewLine(output, indent); output += text; }
            break;
        }
        std::wstring text = Trim(input.substr(position, open - position));
        if (!text.empty()) { NewLine(output, indent); output += text; }
        size_t close = input.find(L'>', open + 1);
        if (close == std::wstring::npos) {
            message = L"XML/HTML 标签不完整，未修改代码块";
            return false;
        }
        std::wstring tag = Trim(input.substr(open, close - open + 1));
        bool closing = tag.size() > 1 && tag[1] == L'/';
        bool special = tag.size() > 1 && (tag[1] == L'!' || tag[1] == L'?');
        bool selfClosing = tag.size() > 1 && tag[tag.size() - 2] == L'/';
        size_t nameStart = closing ? 2 : 1;
        size_t nameEnd = tag.find_first_of(L" \t/>", nameStart);
        std::wstring name = tag.substr(nameStart, nameEnd - nameStart);
        if (closing) indent = std::max(0, indent - 1);
        NewLine(output, indent);
        output += tag;
        if (!closing && !special && !selfClosing && !IsXmlVoidTag(name)) ++indent;
        position = close + 1;
    }
    output = Trim(output);
    message = L"XML/HTML 已格式化";
    return true;
}

bool IsWordChar(wchar_t c) {
    return iswalnum(c) || c == L'_' || c >= 0x2E80;
}

bool FormatSql(const std::wstring& input, std::wstring& output) {
    static const std::set<std::wstring> keywords = {
        L"select", L"from", L"where", L"group", L"by", L"order", L"having",
        L"limit", L"offset", L"join", L"left", L"right", L"inner", L"outer",
        L"full", L"on", L"union", L"all", L"insert", L"into", L"values",
        L"update", L"set", L"delete", L"create", L"alter", L"drop", L"table",
        L"as", L"and", L"or", L"not", L"null", L"is", L"in", L"exists",
        L"case", L"when", L"then", L"else", L"end", L"distinct", L"asc", L"desc"};
    static const std::set<std::wstring> lineStarts = {
        L"select", L"from", L"where", L"group", L"order", L"having", L"limit",
        L"offset", L"join", L"left", L"right", L"inner", L"outer", L"full",
        L"union", L"insert", L"update", L"delete", L"values", L"set"};
    output.clear();
    bool inQuote = false;
    wchar_t quote = 0;
    bool pendingSpace = false;
    for (size_t i = 0; i < input.size();) {
        wchar_t c = input[i];
        if (inQuote) {
            output += c;
            if (c == quote) {
                if (i + 1 < input.size() && input[i + 1] == quote) output += input[++i];
                else inQuote = false;
            }
            ++i;
            continue;
        }
        if (c == L'\'' || c == L'"' || c == L'`') {
            if (pendingSpace && !output.empty() && output.back() != L'\n') output += L' ';
            pendingSpace = false;
            inQuote = true;
            quote = c;
            output += c;
            ++i;
            continue;
        }
        if (IsWordChar(c)) {
            size_t end = i + 1;
            while (end < input.size() && IsWordChar(input[end])) ++end;
            std::wstring token = input.substr(i, end - i);
            std::wstring lower = Lower(token);
            if (lineStarts.count(lower) && !output.empty()) NewLine(output, 0);
            else if (pendingSpace && !output.empty() && output.back() != L'\n') output += L' ';
            output += keywords.count(lower) ? std::wstring(token.size(), L' ') : L"";
            if (keywords.count(lower)) {
                std::wstring upper = token;
                std::transform(upper.begin(), upper.end(), upper.begin(), towupper);
                output.replace(output.size() - token.size(), token.size(), upper);
            } else {
                output += token;
            }
            pendingSpace = true;
            i = end;
            continue;
        }
        if (c == L',') { output += L','; output += L' '; pendingSpace = false; }
        else if (c == L';') { output += L';'; NewLine(output, 0); pendingSpace = false; }
        else if (iswspace(c)) pendingSpace = true;
        else {
            if (pendingSpace && !output.empty() && output.back() != L'\n' &&
                c != L')' && c != L'.') output += L' ';
            output += c;
            pendingSpace = false;
        }
        ++i;
    }
    output = Trim(output);
    return true;
}

bool FormatBraceLanguage(const std::wstring& input, std::wstring& output) {
    output.clear();
    int indent = 0;
    int parentheses = 0;
    bool inString = false;
    bool escaped = false;
    bool lineComment = false;
    bool blockComment = false;
    wchar_t quote = 0;
    bool pendingSpace = false;
    for (size_t i = 0; i < input.size(); ++i) {
        wchar_t c = input[i];
        wchar_t next = i + 1 < input.size() ? input[i + 1] : 0;
        if (lineComment) {
            output += c;
            if (c == L'\n') { lineComment = false; AddIndent(output, indent); }
            continue;
        }
        if (blockComment) {
            output += c;
            if (c == L'*' && next == L'/') { output += next; ++i; blockComment = false; }
            continue;
        }
        if (inString) {
            output += c;
            if (escaped) escaped = false;
            else if (c == L'\\') escaped = true;
            else if (c == quote) inString = false;
            continue;
        }
        if (c == L'/' && next == L'/') {
            if (pendingSpace) output += L' ';
            output += L"//"; ++i; lineComment = true; pendingSpace = false; continue;
        }
        if (c == L'/' && next == L'*') {
            if (pendingSpace) output += L' ';
            output += L"/*"; ++i; blockComment = true; pendingSpace = false; continue;
        }
        if (c == L'\'' || c == L'"' || c == L'`') {
            if (pendingSpace && !output.empty() && output.back() != L'\n') output += L' ';
            pendingSpace = false; inString = true; quote = c; output += c; continue;
        }
        if (c == L'(' || c == L'[') {
            if (pendingSpace && !output.empty() && output.back() != L'\n' &&
                c == L'(' && iswalnum(output.back())) output += L' ';
            output += c; ++parentheses; pendingSpace = false; continue;
        }
        if (c == L')' || c == L']') {
            output += c; parentheses = std::max(0, parentheses - 1);
            pendingSpace = false; continue;
        }
        if (c == L'{') {
            if (pendingSpace && !output.empty() && output.back() != L'\n') output += L' ';
            output += L'{'; ++indent; NewLine(output, indent); pendingSpace = false; continue;
        }
        if (c == L'}') {
            --indent; indent = std::max(0, indent); NewLine(output, indent); output += L'}';
            if (next != L';' && next != L',' && next != L')' && next != L']')
                NewLine(output, indent);
            pendingSpace = false; continue;
        }
        if (c == L';') {
            output += c;
            if (parentheses == 0) NewLine(output, indent);
            else output += L' ';
            pendingSpace = false; continue;
        }
        if (c == L',') { output += c; output += L' '; pendingSpace = false; continue; }
        if (iswspace(c)) { pendingSpace = true; continue; }
        if (pendingSpace && !output.empty() && output.back() != L'\n' &&
            output.back() != L'(' && output.back() != L'[' && output.back() != L'.' &&
            c != L'.' && c != L')' && c != L']') output += L' ';
        output += c;
        pendingSpace = false;
    }
    output = Trim(output);
    return true;
}

} // namespace

bool FormatCodeBlock(const std::wstring& language,
                     const std::wstring& input,
                     std::wstring& output,
                     std::wstring& message) {
    std::wstring normalized = NormalizeLanguage(language);
    std::wstring source = NormalizeWhitespace(input, false);
    if (normalized.empty() || normalized == L"text" || normalized == L"plaintext" ||
        normalized == L"txt") {
        message = L"请在代码围栏后标注语言，例如 ```json";
        return false;
    }
    if (normalized == L"json" || normalized == L"jsonc")
        return FormatJson(source, output, message);
    if (normalized == L"xml" || normalized == L"html" || normalized == L"xhtml" ||
        normalized == L"svg")
        return FormatXml(source, output, message);
    if (normalized == L"sql") {
        FormatSql(source, output);
        message = L"SQL 已格式化";
        return true;
    }
    static const std::set<std::wstring> braceLanguages = {
        L"c", L"cpp", L"h", L"hpp", L"java", L"csharp", L"javascript",
        L"typescript", L"jsx", L"tsx", L"css", L"scss", L"less", L"go",
        L"rust", L"swift", L"kotlin", L"php", L"dart", L"objective-c"};
    if (braceLanguages.count(normalized)) {
        FormatBraceLanguage(source, output);
        message = normalized + L" 已格式化";
        return true;
    }
    static const std::set<std::wstring> whitespaceLanguages = {
        L"python", L"yaml", L"shell", L"bash", L"powershell", L"dockerfile",
        L"toml", L"ini", L"properties", L"makefile"};
    if (whitespaceLanguages.count(normalized)) {
        output = NormalizeWhitespace(source, true);
        message = normalized + L" 已规范缩进与行尾空白";
        return true;
    }
    message = L"暂不支持格式化语言：“" + normalized + L"”";
    return false;
}

