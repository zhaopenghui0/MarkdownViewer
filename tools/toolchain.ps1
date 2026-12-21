# Shared by build.ps1 and test.ps1: locate MinGW-w64's g++.exe.
# Order: explicit -Compiler argument, then PATH, then the maintainer's install.
function Get-Compiler([string]$Preferred) {
    if ($Preferred -and (Test-Path -LiteralPath $Preferred)) { return (Resolve-Path -LiteralPath $Preferred).Path }
    $command = Get-Command g++.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    $known = "D:\c++\mingw64\bin\g++.exe"
    if (Test-Path -LiteralPath $known) { return $known }
    throw "g++.exe was not found. Install MinGW-w64 and add its bin directory to PATH."
}

# True when $Output is missing or older than any of $Inputs.
function Test-Stale([string]$Output, [string[]]$Inputs) {
    if (-not (Test-Path -LiteralPath $Output)) { return $true }
    $built = (Get-Item -LiteralPath $Output).LastWriteTimeUtc
    foreach ($path in $Inputs) {
        if ((Get-Item -LiteralPath $path).LastWriteTimeUtc -gt $built) { return $true }
    }
    return $false
}
