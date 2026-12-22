# Builds dist\TapalightSetup.exe. Needs the .NET 10 SDK, g++ (LLVM-MinGW) and Inno Setup 6.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
function Invoke-Checked([scriptblock]$Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "failed with exit code $LASTEXITCODE" }
}

$iscc = @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe") |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 was not found.' }

if (Test-Path dist) { Remove-Item dist -Recurse -Force }
Invoke-Checked { dotnet test tests\Tapalight.Tests -c Release --nologo }
Invoke-Checked { dotnet publish src\Tapalight -c Release -r win-x64 --self-contained -o dist\app --nologo }
Invoke-Checked { g++ -std=c++20 -Os -s -static -municode -mwindows -Wall -Werror src\hook\hook.cpp -o dist\app\tapalight-hook.exe -lws2_32 }
Copy-Item LICENSE, THIRD-PARTY-NOTICES.txt dist\app

# The full licence texts of what the installer redistributes, taken from the tools that supplied it.
$toolchain = Split-Path (Split-Path (Get-Command g++).Source)
New-Item -ItemType Directory dist\app\licenses | Out-Null
# .NET's MIT texts come from the runtime packages that supplied the files (the SDK folder has other terms).
$packages = if ($env:NUGET_PACKAGES) { $env:NUGET_PACKAGES } else { "$env:USERPROFILE\.nuget\packages" }
$frameworks = (Get-Content dist\app\Tapalight.runtimeconfig.json -Raw | ConvertFrom-Json).runtimeOptions.includedFrameworks
foreach ($framework in $frameworks) {
    $name = $framework.name.ToLowerInvariant()
    $pack = "$packages\$name.runtime.win-x64\$($framework.version)"
    $licence = Get-ChildItem $pack -File | Where-Object Name -in 'LICENSE', 'LICENSE.TXT' | Select-Object -First 1
    if (-not $licence -or -not (Select-String -Path $licence.FullName -Pattern 'MIT License' -Quiet)) { throw "No MIT licence in $pack" }
    Copy-Item $licence.FullName "dist\app\licenses\$name-LICENSE.txt"
    if (Test-Path "$pack\THIRD-PARTY-NOTICES.TXT") { Copy-Item "$pack\THIRD-PARTY-NOTICES.TXT" "dist\app\licenses\$name-THIRD-PARTY-NOTICES.txt" }
}
if (Get-ChildItem dist\app -Recurse -Filter 'Microsoft.DiaSymReader.Native*') { throw 'A file under the .NET Library licence is being shipped.' }
Copy-Item "$toolchain\LICENSE.TXT" dist\app\licenses\llvm-LICENSE.txt
Copy-Item "$toolchain\x86_64-w64-mingw32\share\mingw32\COPYING.MinGW-w64-runtime.txt" dist\app\licenses\

# Nothing shipped may carry this PC's folders (and with them the builder's user name).
$latin1 = [Text.Encoding]::GetEncoding(28591)
$private = @($PSScriptRoot, $env:USERPROFILE)
foreach ($file in Get-ChildItem dist\app -Recurse -File) {
    $bytes = [IO.File]::ReadAllBytes($file.FullName)
    $texts = @($latin1.GetString($bytes), [Text.Encoding]::Unicode.GetString($bytes),
        [Text.Encoding]::Unicode.GetString($bytes, 1, $bytes.Length - 1))
    foreach ($path in $private) {
        foreach ($text in $texts) {
            if ($text.IndexOf($path, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                throw "$($file.Name) contains the local path $path"
            }
        }
    }
}

Invoke-Checked { & $iscc /Qp installer\Tapalight.iss }
