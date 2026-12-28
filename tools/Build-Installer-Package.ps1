# Builds the C# .NET Framework 4.8 installer and launcher and assembles a clean,
# copyright-free distribution folder in dist\ (ZERO ROMs, ISOs, XBEs, or game assets).
param(
    [string]$OutDir = "dist"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$csc = "C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if (-not (Test-Path $csc)) {
    throw "Could not find .NET Framework 4.x csc.exe at $csc"
}

$dist = Join-Path $root $OutDir
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Force -Path $dist, "$dist\Guides" | Out-Null

Write-Host "Building MVP.2005.Access.Setup.exe..."
& $csc /nologo /target:winexe /platform:x64 /optimize+ `
    /out:"$dist\MVP.2005.Access.Setup.exe" `
    /r:System.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll `
    "$root\installer\MVP05AccessSetup\Program.cs" `
    "$root\installer\MVP05AccessSetup\MainForm.cs" `
    "$root\installer\MVP05AccessSetup\XisoExtractor.cs" `
    "$root\installer\MVP05AccessSetup\LocalBuilder.cs"
if ($LASTEXITCODE -ne 0) { throw "Setup build failed." }

Write-Host "Building Play MVP 2005.exe..."
& $csc /nologo /target:winexe /platform:x64 /optimize+ `
    /out:"$dist\Play MVP 2005.exe" `
    /r:System.dll /r:System.Windows.Forms.dll `
    "$root\installer\PlayMVP2005\Program.cs"
if ($LASTEXITCODE -ne 0) { throw "Launcher build failed." }

# Copy ONLY legal, redistributable runtime files (NO game files, NO generated code)
if (Test-Path "$root\third_party\prism\bin\prism.dll") {
    Copy-Item "$root\third_party\prism\bin\prism.dll" "$dist\prism.dll"
}
Copy-Item "$root\guides\*" "$dist\Guides\" -Recurse
Copy-Item "$root\mvp05-settings.toml" "$dist\mvp05-settings.toml"
foreach ($doc in @("README.md", "SDK-LICENSE.txt", "THIRD_PARTY.txt", "MICROSOFT-RUNTIME-NOTICE.txt")) {
    if (Test-Path "$root\$doc") { Copy-Item "$root\$doc" "$dist\$doc" }
}
if (Test-Path "$root\third_party\prism\NOTICE") {
    Copy-Item "$root\third_party\prism\NOTICE" "$dist\PRISM-NOTICE.txt"
}
if (Test-Path "$root\out\build\release\d3dcompiler_ms.dll") {
    Copy-Item "$root\out\build\release\d3dcompiler_ms.dll" "$dist\d3dcompiler_ms.dll"
}
if (Test-Path "$root\out\build\release\xbe_recomp.exe") {
    New-Item -ItemType Directory -Force -Path "$dist\tools" | Out-Null
    Copy-Item "$root\out\build\release\xbe_recomp.exe" "$dist\tools\xbe_recomp.exe"
}
if (Test-Path "$root\config\game.toml") {
    New-Item -ItemType Directory -Force -Path "$dist\config" | Out-Null
    Copy-Item "$root\config\game.toml" "$dist\config\game.toml"
}
if (Test-Path "$root\sdk\xdk") {
    Copy-Item "$root\sdk\xdk" "$dist\sdk\xdk" -Recurse
}

Write-Host "Clean BYO-ISO package assembled at: $dist"
Get-ChildItem -Recurse $dist -File | ForEach-Object { "  $($_.FullName.Substring($dist.Length + 1)) ($($_.Length) bytes)" }
