param([string]$Compiler = "")
$ErrorActionPreference = "Stop"
$projectRoot = $PSScriptRoot
. (Join-Path $projectRoot "tools\toolchain.ps1")

$compilerPath = Get-Compiler $Compiler
$env:Path = (Split-Path -Parent $compilerPath) + ";" + $env:Path
$testDirectory = Join-Path $projectRoot "build\tests"
New-Item -ItemType Directory -Path $testDirectory -Force | Out-Null

# The formatter is plain C++ with no Windows UI dependencies.
$cases = @(
    @{ Name = "code_formatter_test"; Sources = @("tests\code_formatter_test.cpp", "src\code_formatter.cpp") }
)
foreach ($case in $cases) {
    $sources = @($case.Sources | ForEach-Object { Join-Path $projectRoot $_ })
    $executable = Join-Path $testDirectory ($case.Name + ".exe")
    & $compilerPath -std=c++17 -O2 -Wall -Wextra -static @sources -o $executable
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $($case.Name)" }
    Push-Location $testDirectory
    try {
        & $executable
        if ($LASTEXITCODE -ne 0) { throw "Test failed: $($case.Name) ($LASTEXITCODE)" }
    } finally { Pop-Location }
}
Write-Host "All regression tests passed."
