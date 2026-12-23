param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",
    [ValidatePattern('^[^\\/:*?"<>|]+\.exe$')]
    [string]$OutputName = "MoYueMarkdown.exe",
    [string]$Compiler = "",
    [switch]$Installer,
    [string]$AppVersion = "1.0.0",
    [string]$IsccPath = ""
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $projectRoot "tools\toolchain.ps1")

$sourceRoot = Join-Path $projectRoot "src"
$outputRoot = Join-Path $projectRoot "dist"
$outputFile = Join-Path $outputRoot $OutputName
# Intermediate objects stay out of src\ and are rebuilt only when an input changed.
$objectRoot = Join-Path $projectRoot "build\obj\$([IO.Path]::GetFileNameWithoutExtension($OutputName))-$Configuration"
$mainObject = Join-Path $objectRoot "main.o"
$formatterObject = Join-Path $objectRoot "code_formatter.o"
$resourceObject = Join-Path $objectRoot "res.o"

$compilerPath = Get-Compiler $Compiler
$resourceCompiler = Join-Path (Split-Path -Parent $compilerPath) "windres.exe"
if (-not (Test-Path -LiteralPath $resourceCompiler)) { throw "windres.exe was not found: $resourceCompiler" }
$env:Path = "$(Split-Path -Parent $compilerPath);$env:Path"

New-Item -ItemType Directory -Path $outputRoot, $objectRoot -Force | Out-Null

$optimization = if ($Configuration -eq "Release") { "-O2" } else { "-O0" }
$debugFlag = if ($Configuration -eq "Debug") { "-g" } else { "-s" }
$common = @("-pipe", "-std=c++17", $optimization, $debugFlag, "-Wall", "-Wextra")

function Src([string[]]$names) { $names | ForEach-Object { Join-Path $sourceRoot $_ } }

if (Test-Stale $mainObject ((Src "webview_main.cpp", "code_formatter.h", "resource.h") + (Join-Path $projectRoot "third_party\WebView2.h"))) {
    & $compilerPath @common "-I$projectRoot\third_party" -c (Join-Path $sourceRoot "webview_main.cpp") -o $mainObject
    if ($LASTEXITCODE -ne 0) { throw "webview_main.cpp compilation failed" }
}
if (Test-Stale $formatterObject (Src "code_formatter.cpp", "code_formatter.h")) {
    & $compilerPath @common -c (Join-Path $sourceRoot "code_formatter.cpp") -o $formatterObject
    if ($LASTEXITCODE -ne 0) { throw "code_formatter.cpp compilation failed" }
}
if (Test-Stale $resourceObject (Src "app.rc", "resource.h", "app.manifest", "moyue.ico")) {
    & $resourceCompiler -I $sourceRoot (Join-Path $sourceRoot "app.rc") -O coff -o $resourceObject
    if ($LASTEXITCODE -ne 0) { throw "Windows resource compilation failed" }
}

& $compilerPath "-mwindows" "-municode" "-static" "-static-libgcc" "-static-libstdc++" `
    $mainObject $formatterObject $resourceObject -o $outputFile `
    "-lcomctl32" "-lcomdlg32" "-lshell32" "-lole32" "-luuid" "-lgdi32" "-luser32" "-ladvapi32" "-ldwmapi"
if ($LASTEXITCODE -ne 0) { throw "Link failed" }

# Copy the resource contents, not the enclosing web directory.  Otherwise a
# subsequent build creates dist\web\web and the running application keeps
# loading the stale dist\web\index.html.
$webDestination = Join-Path $outputRoot "web"
if (Test-Path -LiteralPath $webDestination) { Remove-Item -LiteralPath $webDestination -Recurse -Force }
New-Item -ItemType Directory -Path $webDestination -Force | Out-Null
Copy-Item -Path (Join-Path $projectRoot "assets\web\*") -Destination $webDestination -Recurse -Force

# An already running editor locks the loader. There is no reason to replace
# an identical DLL when building an independent verification executable.
$loaderSource = Join-Path $projectRoot "third_party\webview2-sdk\runtimes\win-x64\native\WebView2Loader.dll"
$loaderDestination = Join-Path $outputRoot "WebView2Loader.dll"
if (-not (Test-Path -LiteralPath $loaderDestination) -or
    (Get-FileHash -LiteralPath $loaderSource).Hash -ne (Get-FileHash -LiteralPath $loaderDestination).Hash) {
    Copy-Item -LiteralPath $loaderSource -Destination $loaderDestination -Force
}

Write-Host "Build complete: $outputFile"

if ($Installer) {
    $iscc = $null
    if ($IsccPath -and (Test-Path -LiteralPath $IsccPath)) {
        $iscc = (Resolve-Path -LiteralPath $IsccPath).Path
    } else {
        $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
        if ($cmd) { $iscc = $cmd.Source }
    }
    if (-not $iscc) {
        $candidates = @(
            (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"),
            "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
            "C:\Program Files\Inno Setup 6\ISCC.exe"
        )
        foreach ($candidate in $candidates) {
            if ($candidate -and (Test-Path -LiteralPath $candidate)) { $iscc = $candidate; break }
        }
    }
    if (-not $iscc) { throw "ISCC.exe was not found. Install Inno Setup 6 (winget install JRSoftware.InnoSetup)." }
    $issFile = Join-Path $projectRoot "installer\moyue.iss"
    & $iscc "/DAppVersion=$AppVersion" $issFile
    if ($LASTEXITCODE -ne 0) { throw "Installer packaging failed" }
    $setupFile = Join-Path $outputRoot "installer\MoYue-Setup-$AppVersion-x64.exe"
    Write-Host "Installer complete: $setupFile"
}
