$ErrorActionPreference = "Stop"
$className = "MoYueMarkdown.Document"
Remove-Item -LiteralPath "HKCU:\Software\Classes\$className" -Recurse -Force -ErrorAction SilentlyContinue
foreach ($extension in ".md", ".markdown") {
    $extensionRoot = "HKCU:\Software\Classes\$extension"
    $item = Get-Item -LiteralPath $extensionRoot -ErrorAction SilentlyContinue
    if ($item -and $item.GetValue("") -eq $className) {
        Remove-Item -LiteralPath $extensionRoot -Recurse -Force
    }
}
Write-Host "Removed MoYue Markdown file associations."
