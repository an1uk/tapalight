# Runs the same generated inputs through 0.1.0's C# (tag v0.1.0) and the native code, and compares:
# powershell -File tests\parity\run.ps1 [-Keep]
# The C# left the tree after commit 13e4d07, the last with both side by side. It is taken here from tag
# v0.1.0, so this still runs where that tag exists; it is not part of the build.
# Needs the .NET 10 SDK, g++, git and Python. Everything happens in a new temporary folder; no keypad,
# port, registry value or real settings folder is reached. Nothing is downloaded.
param([switch]$Keep)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot)
function Invoke-Checked([scriptblock]$Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "failed with exit code $LASTEXITCODE" }
}

$temp = Join-Path ([IO.Path]::GetTempPath()) "tapalight-parity-$PID"
if (Test-Path $temp) { Remove-Item $temp -Recurse -Force }
$inputs = "$temp\inputs"; $work = "$temp\work"; $cs = "$temp\cs"
New-Item -ItemType Directory $inputs, $cs | Out-Null
$saved = @{}
foreach ($name in 'CLAUDE_CONFIG_DIR', 'CODEX_HOME', 'TAPALIGHT_DATA') {
    $saved[$name] = [Environment]::GetEnvironmentVariable($name)
    [Environment]::SetEnvironmentVariable($name, "$temp\never-real")
}
try {
    Invoke-Checked { python -I "$PSScriptRoot\generate.py" $inputs }

    Invoke-Checked { git -C $repo archive --format=zip "--output=$temp\v010.zip" v0.1.0 src/Tapalight.Core src/Tapalight/Connections.cs }
    Expand-Archive "$temp\v010.zip" "$temp\v010"
    Copy-Item "$temp\v010\src\Tapalight.Core\*.cs", "$temp\v010\src\Tapalight\Connections.cs", "$PSScriptRoot\Parity.cs" $cs
    Set-Content "$cs\Parity.csproj" -Encoding utf8 -Value @'
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <Nullable>enable</Nullable>
    <ImplicitUsings>enable</ImplicitUsings>
    <NoWarn>CA1416</NoWarn>
  </PropertyGroup>
</Project>
'@
    # No package source: the build needs none, and may fetch none.
    Set-Content "$cs\nuget.config" -Encoding utf8 -Value '<configuration><packageSources><clear /></packageSources></configuration>'
    Invoke-Checked { dotnet build "$cs\Parity.csproj" -c Release -o "$temp\csbin" --nologo -v quiet }

    Push-Location $repo
    try {
        $flags = '-std=c++20', '-Os', '-static', '-municode', '-DUNICODE', '-D_UNICODE', '-D_WIN32_WINNT=0x0A00',
            '-Wall', '-Wextra', '-Werror', '-Isrc'
        $sources = @('tests\parity\parity.cpp', 'src\app\connections.cpp') +
            @(Get-ChildItem src\core, src\tools -Filter *.cpp | ForEach-Object { $_.FullName })
        Invoke-Checked { g++ @flags @sources -o "$temp\parity.exe" -ladvapi32 -lshell32 -lole32 -luuid }
    } finally { Pop-Location }

    # Both work in the same folder, one after the other, so that the paths they write are the same.
    New-Item -ItemType Directory $work | Out-Null
    Invoke-Checked { & "$temp\csbin\Parity.exe" $inputs $work "$temp\csharp.txt" }
    Remove-Item $work -Recurse -Force
    New-Item -ItemType Directory $work | Out-Null
    Invoke-Checked { & "$temp\parity.exe" $inputs $work "$temp\native.txt" }

    # The one accepted difference in output: 0.1.0 wrote some of the user's characters as \u escapes,
    # and native writes them as they are. Only characters from U+007F up are put back before comparing.
    $escapes = [regex]'(?<!\\)((?:\\\\)*)((?:\\u[0-9A-F]{4})+)'
    $unescape = [Text.RegularExpressions.MatchEvaluator] {
        param($match)
        $text = $match.Groups[1].Value
        foreach ($one in [regex]::Matches($match.Groups[2].Value, '\\u([0-9A-F]{4})')) {
            $code = [Convert]::ToInt32($one.Groups[1].Value, 16)
            if ($code -ge 0x7F) { $text += [char]$code } else { $text += $one.Value }
        }
        $text
    }
    function Get-Unescaped([string]$Token) {
        if (-not $Token.StartsWith('b64:')) { return $Token }
        $bytes = [Convert]::FromBase64String($Token.Substring(4))
        $text = $escapes.Replace([Text.Encoding]::UTF8.GetString($bytes), $unescape)
        'b64:' + [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($text))
    }

    $old = [IO.File]::ReadAllLines("$temp\csharp.txt")
    $new = [IO.File]::ReadAllLines("$temp\native.txt")
    if ($old.Count -ne $new.Count) { Write-Host "DIFFERENT line counts: 0.1.0 $($old.Count), native $($new.Count)" }
    # The other difference in what is done, not in any file: a settings file with half a surrogate pair
    # somewhere and nothing of ours. 0.1.0 found nothing to remove and said it had disconnected; native
    # does not read such a file and says so. The file is untouched by both.
    $loneSurrogate = [regex]'\\u[dD][89abAB][0-9a-fA-F]{2}(?!\\u[dD][c-fC-F])|(?<!\\u[dD][89abAB][0-9a-fA-F]{2})\\u[dD][c-fC-F][0-9a-fA-F]{2}'
    $halfPairs = @{}
    $halfPairLines = 0
    function Test-HalfPair([string[]]$Old, [string[]]$New) {
        if ($Old.Count -ne $New.Count -or $Old.Count -lt 5 -or $Old[2] -cne 'disconnect') { return $false }
        if ($Old[3] -cne 'ok' -or $New[3] -cne 'refused') { return $false }
        for ($k = 4; $k -lt $Old.Count; $k++) { if (-not [string]::Equals($Old[$k], $New[$k], 'Ordinal')) { return $false } }
        $file = "$inputs\settings\$($Old[0]).json"
        (Test-Path $file) -and $loneSurrogate.IsMatch([IO.File]::ReadAllText($file)) -and
            [string]::Equals($Old[4], 'b64:' + [Convert]::ToBase64String([IO.File]::ReadAllBytes($file)), 'Ordinal')
    }
    $differences = New-Object Collections.Generic.List[string]
    $accepted = 0
    $acceptedCases = @{}
    for ($i = 0; $i -lt [Math]::Min($old.Count, $new.Count); $i++) {
        if ([string]::Equals($old[$i], $new[$i], 'Ordinal')) { continue }
        $a = $old[$i].Split(' ')
        $b = $new[$i].Split(' ')
        if (Test-HalfPair $a $b) { $halfPairLines++; $halfPairs[$a[0]] = $true; continue }
        $same = $a.Count -eq $b.Count
        for ($k = 0; $same -and $k -lt $a.Count; $k++) {
            $same = [string]::Equals($a[$k], $b[$k], 'Ordinal') -or [string]::Equals((Get-Unescaped $a[$k]), $b[$k], 'Ordinal')
        }
        if ($same) { $accepted++; $acceptedCases[$a[0]] = $true }
        else { $differences.Add("line $($i + 1)`n  0.1.0:  $($old[$i])`n  native: $($new[$i])") }
    }

    # What the inputs exercised, from 0.1.0's side.
    $reached = @{}; $shown = @{}
    $sequences = 0; $messages = 0; $rejected = 0
    $seen = @{}
    $connects = @{ 'Claude ok' = 0; 'Claude refused' = 0; 'Codex ok' = 0; 'Codex refused' = 0 }
    $files = 0; $oldEntries = 0; $removals = 0
    foreach ($line in $old) {
        $part = $line.Split(' ')
        if ($part[0] -ceq 'S') {
            foreach ($status in $seen.Keys) { $reached[$status] = 1 + $reached[$status] }
            $seen = @{}; $sequences++
        } elseif ($part[0] -cmatch '^\d{3}$') {
            if ($part[1] -ceq 'original' -and $part[2] -ceq 'state') { $files++; if ($part[3] -ceq 'yes') { $oldEntries++ } }
            elseif ($part[1] -ceq 'original') { if ($part[3] -ceq 'ok' -and @($part | Where-Object { $_ -ceq 'bak' }).Count) { $removals++ } }
            elseif ($part[2] -ceq 'connect') { $connects["$($part[1]) $($part[3])"]++ }
        } elseif ($part[0] -cmatch '^\d+$') {
            $seen[$part[3]] = $true
            $shown[$part[3]] = 1 + $shown[$part[3]]
            if ($part[1] -ceq '1') { $messages++ } elseif ($part[1] -ceq '0') { $rejected++ }
        }
    }
    foreach ($status in $seen.Keys) { $reached[$status] = 1 + $reached[$status] }

    $all = 'Idle', 'Running', 'Done', 'Failed', 'Attention'
    Write-Host "sequences: $sequences; messages accepted: $messages, rejected: $rejected"
    Write-Host ("sequences reaching each status: " + (($all | ForEach-Object { "$_ $($reached[$_])" }) -join ', '))
    Write-Host ("displayed after a step: " + (($all | ForEach-Object { "$_ $($shown[$_])" }) -join ', '))
    Write-Host "settings cases: $files; with old Tapalight entries: $oldEntries; disconnect alone rewrote: $removals"
    Write-Host ("connect: " + (($connects.Keys | Sort-Object | ForEach-Object { "$_ $($connects[$_])" }) -join ', '))
    Write-Host "lines compared: $($old.Count); accepted (\u written raw): $accepted lines in $($acceptedCases.Count) cases"
    Write-Host "disconnect refused for half a surrogate pair (0.1.0 did nothing): $halfPairLines lines in $($halfPairs.Count) cases"
    Write-Host "other differences: $($differences.Count)"
    $differences | Select-Object -First 30 | ForEach-Object { Write-Host $_ }
    if ($differences.Count -or $old.Count -ne $new.Count) { $script:failed = $true }
} finally {
    foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
    if ($Keep) { Write-Host "kept: $temp" } else { Remove-Item $temp -Recurse -Force -ErrorAction SilentlyContinue }
}
if ($failed) { exit 1 }
