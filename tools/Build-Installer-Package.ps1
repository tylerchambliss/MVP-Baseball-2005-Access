# Builds the C# .NET Framework 4.8 installer and launcher and assembles a clean,
# copyright-free, self-contained distribution folder in dist\ (ZERO ROMs, ISOs, XBEs, or game assets).
param(
    [string]$OutDir = "dist"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$csc = "C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if (-not (Test-Path $csc)) {
    throw "Could not find .NET Framework 4.x csc.exe at $csc"
}

$prebuilt = Join-Path $root "out\prebuilt-mingw"
foreach ($req in @("xbe_recomp.exe", "libmvp05_host.a", "libSDL3.a", "toolchain\bin\x86_64-w64-mingw32-clang++.exe")) {
    $reqPath = Join-Path $prebuilt $req
    if (-not (Test-Path $reqPath)) {
        throw "Missing portable build artifact: $reqPath. Build out\prebuilt-mingw first."
    }
}

$dist = Join-Path $root $OutDir
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Force -Path $dist, "$dist\Guides", "$dist\tools", "$dist\prebuilt", "$dist\config", "$dist\sdk\runtime\cpu" | Out-Null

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
if (Test-Path "$root\config\game.toml") {
    Copy-Item "$root\config\game.toml" "$dist\config\game.toml"
}
if (Test-Path "$root\sdk\xdk") {
    Copy-Item "$root\sdk\xdk" "$dist\sdk\xdk" -Recurse
}
Copy-Item "$root\sdk\runtime\cpu\x86_ops.h" "$dist\sdk\runtime\cpu\x86_ops.h"
Copy-Item "$root\sdk\runtime\cpu\x86_context.h" "$dist\sdk\runtime\cpu\x86_context.h"

# Copy static llvm-mingw xbe_recomp, prebuilt game-free host/SDL3 static libs, and trimmed portable compiler
Copy-Item "$prebuilt\xbe_recomp.exe" "$dist\tools\xbe_recomp.exe"
Copy-Item "$prebuilt\libmvp05_host.a" "$dist\prebuilt\libmvp05_host.a"
Copy-Item "$prebuilt\libSDL3.a" "$dist\prebuilt\libSDL3.a"
Copy-Item "$prebuilt\toolchain" "$dist\toolchain" -Recurse
if (Test-Path "$prebuilt\toolchain\LICENSE.TXT") {
    Copy-Item "$prebuilt\toolchain\LICENSE.TXT" "$dist\LLVM-MINGW-LICENSE.txt"
}

Write-Host "Clean self-contained BYO-ISO package assembled at: $dist"
$files = Get-ChildItem -Recurse $dist -File
$totalMb = [math]::Round((($files | Measure-Object -Property Length -Sum).Sum / 1MB), 1)
Write-Host "  Total: $($files.Count) files, $totalMb MB uncompressed"
