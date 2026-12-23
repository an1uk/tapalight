# Builds dist\TapalightSetup.exe. Needs g++ and windres (LLVM-MinGW) and Inno Setup 6.
# -TestsOnly stops once the tests, hook and app are built into build\ and the tests have run; it needs
# LLVM-MinGW only. Nothing built here is installed, and of what is built only the tests are run.
param([switch]$TestsOnly)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
function Invoke-Checked([scriptblock]$Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "failed with exit code $LASTEXITCODE" }
}
# Windows programs without a window of their own must be GUI programs, or a console flashes up.
function Assert-GuiProgram([string]$Path) {
    $bytes = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot $Path))
    $subsystem = [BitConverter]::ToUInt16($bytes, [BitConverter]::ToInt32($bytes, 0x3C) + 24 + 68)
    if ($subsystem -ne 2) { throw "$Path is not a GUI program (subsystem $subsystem)." }
}
# Nothing shipped may carry this PC's folders (and with them the builder's user name).
function Assert-NoLocalPaths([IO.FileInfo[]]$Files) {
    $latin1 = [Text.Encoding]::GetEncoding(28591)
    $private = @($PSScriptRoot, $env:USERPROFILE) | ForEach-Object { $_; $_.Replace('\', '/') }
    foreach ($file in $Files) {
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
}
function Assert-Size([string]$What, [long]$Bytes, [long]$Limit) {
    Write-Host ('{0}: {1:N0} bytes (limit {2:N0})' -f $What, $Bytes, $Limit)
    if ($Bytes -ge $Limit) { throw "$What is $Bytes bytes; it must be under $Limit." }
}

if (-not $TestsOnly) {
    $iscc = @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $iscc) { throw 'Inno Setup 6 was not found.' }
}

$flags = @('-std=c++20', '-Os', '-flto', '-ffunction-sections', '-Wl,--gc-sections', '-s', '-static', '-municode',
    '-DUNICODE', '-D_UNICODE', '-D_WIN32_WINNT=0x0A00', '-Wall', '-Wextra', '-Werror',
    "-ffile-prefix-map=$PSScriptRoot=.", '-Isrc')
$sources = @('tests\native', 'src\core', 'src\tools', 'src\actions' |
    ForEach-Object { Get-ChildItem $_ -Filter *.cpp } | ForEach-Object { Resolve-Path $_.FullName -Relative })
New-Item -ItemType Directory -Force build | Out-Null
# The tests take the app's parts that reach no device, send no key and open nothing: hid_port.cpp and
# world.cpp are deliberately not among them.
$sources += 'src\app\engine.cpp', 'src\app\control.cpp', 'src\app\connections.cpp', 'src\app\labels.cpp',
    'src\app\hands.cpp'
Invoke-Checked { g++ @flags @sources -o build\tests.exe -lws2_32 -ladvapi32 -lshell32 -lole32 -luuid }
Invoke-Checked { g++ @flags -mwindows src\hook\hook.cpp -o build\tapalight-hook.exe -lws2_32 }
Assert-GuiProgram build\tapalight-hook.exe
# The app, which tests\e2e.py runs.
Invoke-Checked { windres --include-dir src\app src\app\app.rc -O coff -o build\app.res.o }
$appSources = @('src\app', 'src\core', 'src\tools', 'src\actions' | ForEach-Object { Get-ChildItem $_ -Filter *.cpp } |
    ForEach-Object { Resolve-Path $_.FullName -Relative })
$libraries = '-lws2_32', '-lhid', '-lsetupapi', '-lgdi32', '-lcomdlg32', '-lcomctl32', '-ladvapi32', '-lshell32',
    '-lole32', '-luuid'
Invoke-Checked { g++ @flags -mwindows @appSources build\app.res.o -o build\Tapalight.exe @libraries }
Assert-GuiProgram build\Tapalight.exe
# The same with 20 tools, also for tests\e2e.py. It is never shipped.
$manySources = @($appSources | Where-Object { $_ -ne '.\src\tools\all.cpp' }) + 'tests\many_tools.cpp'
if ($manySources.Count -ne $appSources.Count) { throw 'src\tools\all.cpp was not found.' }
Invoke-Checked { g++ @flags -mwindows @manySources build\app.res.o -o build\Tapalight-many.exe @libraries }
Invoke-Checked { & build\tests.exe }
if ($TestsOnly) { return }

if (Test-Path dist) { Remove-Item dist -Recurse -Force }
New-Item -ItemType Directory dist\app\licenses | Out-Null
Copy-Item build\Tapalight.exe, build\tapalight-hook.exe, LICENSE, THIRD-PARTY-NOTICES.txt dist\app
# The full licence texts of what is linked into the programs, taken from the toolchain that supplied it.
$toolchain = Split-Path (Split-Path (Get-Command g++).Source)
Copy-Item "$toolchain\LICENSE.TXT" dist\app\licenses\llvm-LICENSE.txt
Copy-Item "$toolchain\x86_64-w64-mingw32\share\mingw32\COPYING.MinGW-w64-runtime.txt" dist\app\licenses\

$shipped = Get-ChildItem dist\app -Recurse -File
Assert-NoLocalPaths $shipped
Assert-Size "Tapalight's own files" ($shipped | Measure-Object Length -Sum).Sum 2MB

# The version is kept in one place.
$numbers = [regex]::Matches((Get-Content src\app\version.h -Raw), '#define TL_(?:MAJOR|MINOR|PATCH) (\d+)')
if ($numbers.Count -ne 3) { throw 'src\app\version.h does not hold the version.' }
$version = ($numbers | ForEach-Object { $_.Groups[1].Value }) -join '.'
if ((Get-Item dist\app\Tapalight.exe).VersionInfo.ProductVersion -ne $version) { throw "The app is not $version." }
Invoke-Checked { & $iscc /Qp "/DVersion=$version" installer\Tapalight.iss }
$installer = Get-Item dist\TapalightSetup.exe
Assert-NoLocalPaths $installer
Assert-Size 'The installer' $installer.Length 4MB
