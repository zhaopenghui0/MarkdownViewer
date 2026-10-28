#include "../src/code_formatter.h"

#include <iostream>
#include <string>

namespace {

int failures = 0;

void Expect(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "FAILED: " << name << '\n';
        ++failures;
    }
}

} // namespace

int main() {
    std::wstring output;
    std::wstring message;

    Expect(FormatCodeBlock(L"json", L"{\"a\":1,\"b\":[2,3]}", output, message),
           "json accepted");
    Expect(output == L"{\n    \"a\": 1,\n    \"b\": [\n        2,\n        3\n    ]\n}",
           "json formatting");

    Expect(FormatCodeBlock(L"cpp", L"int main(){return 0;}", output, message),
           "cpp accepted");
    Expect(output.find(L"{\n    return 0;\n}") != std::wstring::npos,
           "cpp indentation");

    Expect(FormatCodeBlock(L"sql", L"select id,name from docs where id=1;", output, message),
           "sql accepted");
    Expect(output.find(L"SELECT") != std::wstring::npos &&
           output.find(L"FROM") != std::wstring::npos &&
           output.find(L"WHERE") != std::wstring::npos,
           "sql keywords");

    Expect(FormatCodeBlock(L"html", L"<main><p>Hello</p></main>", output, message),
           "html accepted");
    Expect(output.find(L"\n    <p>") != std::wstring::npos,
           "html indentation");

    Expect(!FormatCodeBlock(L"brainfuck", L"+++", output, message),
           "unsupported language rejected");

    if (failures == 0) std::cout << "All formatter tests passed\n";
    return failures == 0 ? 0 : 1;
}
