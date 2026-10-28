param([string]$Compiler = "D:\c++\mingw64\bin\g++.exe")
$ErrorActionPreference = "Stop"
$projectRoot = $PSScriptRoot
if (-not (Test-Path -LiteralPath $Compiler)) { $Compiler = (Get-Command g++.exe).Source }
$env:Path = (Split-Path -Parent $Compiler) + ";" + $env:Path
$testDirectory = Join-Path $projectRoot "dist\tests"
New-Item -ItemType Directory -Path $testDirectory -Force | Out-Null
$cases = @(
    @{ Name = "code_formatter_test"; Sources = @("tests\code_formatter_test.cpp", "src\code_formatter.cpp") }
)
foreach ($case in $cases) {
    $sources = @($case.Sources | ForEach-Object { Join-Path $projectRoot $_ })
    $executable = Join-Path $testDirectory ($case.Name + ".exe")
    & $Compiler -std=c++17 -O2 -Wall -Wextra -static @sources -o $executable `
        -lcomctl32 -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32 -ladvapi32
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $($case.Name)" }
    Push-Location $testDirectory
    try {
        & $executable
        if ($LASTEXITCODE -ne 0) { throw "Test failed: $($case.Name) ($LASTEXITCODE)" }
    } finally { Pop-Location }
}
Write-Host "All regression tests passed."
