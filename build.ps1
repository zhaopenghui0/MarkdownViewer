param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",
    [ValidatePattern('^[^\\/:*?"<>|]+\.exe$')]
    [string]$OutputName = "MoYueMarkdown.exe"
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$sourceRoot = Join-Path $projectRoot "src"
$outputRoot = Join-Path $projectRoot "dist"
$outputFile = Join-Path $outputRoot $OutputName
$objectTag = [IO.Path]::GetFileNameWithoutExtension($OutputName)
$mainObject = Join-Path $sourceRoot "$objectTag-main.o"
$formatterObject = Join-Path $sourceRoot "$objectTag-code-formatter.o"
$resourceObject = Join-Path $sourceRoot "$objectTag-res.o"

$compilerCommand = Get-Command g++.exe -ErrorAction SilentlyContinue
if ($compilerCommand) {
    $compilerPath = $compilerCommand.Source
} else {
    $knownCompiler = "D:\c++\mingw64\bin\g++.exe"
    if (Test-Path -LiteralPath $knownCompiler) {
        $compilerPath = $knownCompiler
    } else {
        throw "g++.exe was not found. Install MinGW-w64 and add its bin directory to PATH."
    }
}

$compilerBin = Split-Path -Parent $compilerPath
$resourceCompiler = Join-Path $compilerBin "windres.exe"
if (-not (Test-Path -LiteralPath $resourceCompiler)) {
    throw "windres.exe was not found: $resourceCompiler"
}

$env:Path = "$compilerBin;$env:Path"
New-Item -ItemType Directory -Path $outputRoot -Force | Out-Null

$optimization = if ($Configuration -eq "Release") { "-O2" } else { "-O0" }
$debugFlag = if ($Configuration -eq "Debug") { "-g" } else { "-s" }
$common = @("-pipe", "-std=c++17", $optimization, $debugFlag, "-Wall", "-Wextra")

& $compilerPath @common "-I$projectRoot\third_party" -c (Join-Path $sourceRoot "webview_main.cpp") -o $mainObject
if ($LASTEXITCODE -ne 0) { throw "webview_main.cpp compilation failed" }

& $compilerPath @common -c (Join-Path $sourceRoot "code_formatter.cpp") -o $formatterObject
if ($LASTEXITCODE -ne 0) { throw "code_formatter.cpp compilation failed" }

& $resourceCompiler -I $sourceRoot (Join-Path $sourceRoot "app.rc") -O coff -o $resourceObject
if ($LASTEXITCODE -ne 0) { throw "Windows resource compilation failed" }

& $compilerPath "-mwindows" "-municode" "-static" "-static-libgcc" "-static-libstdc++" `
    $mainObject $formatterObject $resourceObject -o $outputFile `
    "-lcomctl32" "-lcomdlg32" "-lshell32" "-lole32" "-luuid" "-lgdi32" "-luser32" "-ladvapi32"
if ($LASTEXITCODE -ne 0) { throw "Link failed" }

$webAssets = Join-Path $projectRoot "assets\web"
$webDestination = Join-Path $outputRoot "web"
New-Item -ItemType Directory -Path $webDestination -Force | Out-Null
# Copy the resource contents, not the enclosing web directory.  Otherwise a
# subsequent build creates dist\web\web and the running application keeps
# loading the stale dist\web\index.html.
Copy-Item -Path (Join-Path $webAssets "*") -Destination $webDestination -Recurse -Force
$loaderSource = Join-Path $projectRoot "third_party\webview2-sdk\runtimes\win-x64\native\WebView2Loader.dll"
$loaderDestination = Join-Path $outputRoot "WebView2Loader.dll"
# An already running editor locks the loader. There is no reason to replace
# an identical DLL when building an independent verification executable.
if (-not (Test-Path -LiteralPath $loaderDestination) -or
    (Get-FileHash -LiteralPath $loaderSource).Hash -ne (Get-FileHash -LiteralPath $loaderDestination).Hash) {
    Copy-Item -LiteralPath $loaderSource -Destination $loaderDestination -Force
}

Write-Host "Build complete: $outputFile"
