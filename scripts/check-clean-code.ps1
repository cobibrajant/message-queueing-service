# Provere "clean code" (README, napomena o clean code). Pokretanje iz bilo kog foldera:  ./scripts/check-clean-code.ps1
# Izlaz: 0 = sve u redu, 1 = bar jedna provera nije prosla. Poruke su u GitHub Actions formatu (::error / ::warning).

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $root

$libs     = 'Common', 'ClientLib'
$apps     = 'Service1', 'Service2', 'SenderClient', 'ReceiverClient', 'Tests', 'StressTests'
$needsClientLib = 'SenderClient', 'ReceiverClient', 'Tests', 'StressTests'
$noMagicCheck   = 'Tests', 'StressTests'

$script:failed = 0
$script:warned = 0

function Rel([string]$path) { $path.Substring($root.Length + 1).Replace('\', '/') }

function Fail([string]$check, [string]$file, [int]$line, [string]$msg) {
    $script:failed++
    if ($line -gt 0) { Write-Host "::error file=$file,line=$line::[$check] $msg" }
    else             { Write-Host "::error file=$file::[$check] $msg" }
}

function Warn([string]$check, [string]$file, [int]$line, [string]$msg) {
    $script:warned++
    Write-Host "::warning file=$file,line=$line::[$check] $msg"
}

# svi .h/.cpp fajlovi projekata (bez build izlaza)
$files = @()
foreach ($d in ($libs + $apps)) {
    if (Test-Path $d) {
        $files += Get-ChildItem $d -Recurse -Include *.h, *.cpp -File |
                  Where-Object { $_.FullName -notmatch '\\(x64|x86|Debug|Release)\\' }
    }
}

function IsCommentLine([string]$trimmed) {
    return $trimmed.StartsWith('//') -or $trimmed.StartsWith('/*') -or $trimmed.StartsWith('*')
}

# ---------------------------------------------------------------- 1. bez STL-a
$stlHeaders = 'vector|queue|map|unordered_map|set|unordered_set|string|list|deque|array|stack|forward_list|bitset|thread|mutex|atomic|condition_variable|future|memory|algorithm|functional'
foreach ($f in $files) {
    $rel = Rel $f.FullName
    $lines = Get-Content -LiteralPath $f.FullName -Encoding UTF8
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $t = $lines[$i].Trim()
        if (IsCommentLine $t) { continue }
        if ($t -match "^#\s*include\s*<($stlHeaders)>") { Fail 'STL' $rel ($i + 1) "STL header <$($Matches[1])> nije dozvoljen" }
        if ($t -match '\bstd::')                          { Fail 'STL' $rel ($i + 1) 'std:: nije dozvoljen (strukture podataka se implementiraju samostalno)' }
    }
}

# ---------------------------------------------------------------- 2. odvojeni .h i .cpp
foreach ($f in ($files | Where-Object { $_.Extension -eq '.cpp' })) {
    $rel = Rel $f.FullName
    $text = Get-Content -LiteralPath $f.FullName -Raw -Encoding UTF8
    if ($text -match '(?m)^\s*(int|void)\s+(w?main|WinMain)\s*\(') { continue }   # ulazne tacke nemaju .h
    $h = [System.IO.Path]::ChangeExtension($f.FullName, '.h')
    if (-not (Test-Path -LiteralPath $h)) { Fail 'H-CPP' $rel 0 "nedostaje zaglavlje $($f.BaseName).h pored $($f.Name)" }
}

# ---------------------------------------------------------------- 3. dokumentovane metode
$skipStart = '^(#|//|/\*|\*|\}|\{|struct\b|enum\b|class\b|typedef\b|using\b|extern\b|static_assert\b|namespace\b|template\b)'
foreach ($f in ($files | Where-Object { $_.Extension -eq '.h' })) {
    $rel = Rel $f.FullName
    $lines = Get-Content -LiteralPath $f.FullName -Encoding UTF8
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $line = $lines[$i]
        if ($line.Length -eq 0 -or $line[0] -eq ' ' -or $line[0] -eq "`t") { continue }
        $isFunc = ($line -notmatch $skipStart) -and ($line -match '\w\s*\(')
        $isType = ($line -match '^(struct|enum|class)\s+\w+') -and ($line -notmatch ';\s*$')
        if (-not ($isFunc -or $isType)) { continue }
        $prev = if ($i -gt 0) { $lines[$i - 1].Trim() } else { '' }
        if (-not ($prev.EndsWith('*/') -or $prev.StartsWith('//'))) {
            $what = if ($isType) { 'tip' } else { 'funkcija' }
            Fail 'DOC' $rel ($i + 1) "$what nema komentar iznad: $($line.Trim())"
        }
    }
}

# ---------------------------------------------------------------- 4. zajednicke biblioteke i struktura projekata
foreach ($p in ($libs + $apps)) {
    $proj = "$p/$p.vcxproj"
    if (-not (Test-Path $proj)) { Fail 'PROJEKAT' $proj 0 'projekat ne postoji'; continue }
    $t = Get-Content -LiteralPath $proj -Raw -Encoding UTF8
    if ($libs -contains $p) {
        if ($t -match '<ConfigurationType>(Application|DynamicLibrary)</ConfigurationType>') { Fail 'BIBLIOTEKA' $proj 0 "$p mora biti StaticLibrary" }
    } else {
        if ($t -notmatch '<ConfigurationType>Application</ConfigurationType>') { Fail 'PROJEKAT' $proj 0 "$p mora biti Application" }
        if ($t -notmatch 'ProjectReference Include="\.\.\\Common\\Common\.vcxproj"') { Fail 'BIBLIOTEKA' $proj 0 "$p mora referencirati Common" }
        if (($needsClientLib -contains $p) -and ($t -notmatch 'ProjectReference Include="\.\.\\ClientLib\\ClientLib\.vcxproj"')) {
            Fail 'BIBLIOTEKA' $proj 0 "$p mora referencirati ClientLib"
        }
        if ($t -notmatch 'ws2_32\.lib') { Fail 'PROJEKAT' $proj 0 "$p mora linkovati ws2_32.lib" }
    }
    if ($t -match '<PrecompiledHeader[^>]*>(Use|Create)<') { Fail 'PROJEKAT' $proj 0 'precompiled header nije dozvoljen' }
}

# ---------------------------------------------------------------- 5. ista funkcija definisana u vise projekata (treba u Common)
$defs = @{}
foreach ($f in ($files | Where-Object { $_.Extension -eq '.cpp' })) {
    $project = ($f.FullName.Substring($root.Length + 1) -split '\\')[0]
    $lines = Get-Content -LiteralPath $f.FullName -Encoding UTF8
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $line = $lines[$i]
        if ($line.Length -eq 0 -or $line[0] -eq ' ' -or $line[0] -eq "`t") { continue }
        if ($line -match '^(static\b|inline\b)' -or $line -match $skipStart -or $line -match ';\s*$') { continue }
        if ($line -match '\b([A-Za-z_]\w*)\s*\(') {
            $name = $Matches[1]
            if ($name -in 'main', 'wmain', 'WinMain') { continue }
            $next = if ($i + 1 -lt $lines.Count) { $lines[$i + 1].Trim() } else { '' }
            if ($line.TrimEnd().EndsWith('{') -or $next.StartsWith('{')) {
                if (-not $defs.ContainsKey($name)) { $defs[$name] = @() }
                $defs[$name] += [pscustomobject]@{ Project = $project; File = (Rel $f.FullName); Line = $i + 1 }
            }
        }
    }
}
foreach ($name in $defs.Keys) {
    $projects = $defs[$name] | Select-Object -ExpandProperty Project -Unique
    if (@($projects).Count -gt 1) {
        foreach ($d in $defs[$name]) { Fail 'DUPLIKAT' $d.File $d.Line "funkcija $name je definisana u vise projekata ($($projects -join ', ')); premesti je u Common" }
    }
}

# ---------------------------------------------------------------- 6. magicni brojevi (samo upozorenje)
foreach ($f in $files) {
    $project = ($f.FullName.Substring($root.Length + 1) -split '\\')[0]
    if ($noMagicCheck -contains $project) { continue }
    $rel = Rel $f.FullName
    $lines = Get-Content -LiteralPath $f.FullName -Encoding UTF8
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $t = $lines[$i].Trim()
        if ($t -eq '' -or (IsCommentLine $t) -or $t.StartsWith('#') -or $t -match '^(const|constexpr|static_assert|enum)\b') { continue }
        $code = $t -replace '//.*$', ''
        $code = $code -replace '/\*.*?\*/', ''
        $code = $code -replace '"(\\.|[^"\\])*"', '""'
        $code = $code -replace "'(\\.|[^'\\])+'", "''"
        foreach ($m in [regex]::Matches($code, '(?<![\w.])(0[xX][0-9A-Fa-f]+|\d+(\.\d+)?)(?![\w.])')) {
            if ($m.Value -in '0', '1') { continue }
            Warn 'MAGICNI-BROJ' $rel ($i + 1) "literal $($m.Value): izdvoj u konstantu (Constants.h)"
            break
        }
    }
}

Write-Host ""
Write-Host "Clean code provere: gresaka $script:failed, upozorenja $script:warned"
if ($script:failed -gt 0) { exit 1 }
exit 0
