$ErrorActionPreference = "Stop"
$appPath = Join-Path $PSScriptRoot "dist\MoYueMarkdown.exe"
if (-not (Test-Path -LiteralPath $appPath)) {
    throw "Application not found: $appPath"
}

$className = "MoYueMarkdown.Document"
$classRoot = "HKCU:\Software\Classes\$className"
New-Item -Path $classRoot -Force | Out-Null
Set-Item -Path $classRoot -Value "Markdown Document"
New-Item -Path "$classRoot\DefaultIcon" -Force | Out-Null
Set-Item -Path "$classRoot\DefaultIcon" -Value "`"$appPath`",0"
New-Item -Path "$classRoot\shell\open\command" -Force | Out-Null
Set-Item -Path "$classRoot\shell\open\command" -Value "`"$appPath`" `"%1`""

foreach ($extension in ".md", ".markdown") {
    $extensionRoot = "HKCU:\Software\Classes\$extension"
    New-Item -Path $extensionRoot -Force | Out-Null
    Set-Item -Path $extensionRoot -Value $className
}

Write-Host "Associated .md and .markdown files with MoYue Markdown."
