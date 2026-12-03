<#
.SYNOPSIS
Runs the tests of a test bundle on Windows with nothing installed: Windows
PowerShell 5.1 or later only (tools/make_test_bundle.py copies this file into
the bundle as run_tests.ps1; run_tests.py does the same on hosts with Python).

.DESCRIPTION
Reads gui_forms_test_bundle.json beside this file and runs its tests one at a
time, as ctest would: each test's command, working directory, environment
(ENVIRONMENT and ENVIRONMENT_MODIFICATION), WILL_FAIL, SKIP_RETURN_CODE and
pass, fail and skip expressions, with the bundle's directory in place of
"{bundle}" and GUI_FORMS_TEST_ROOT set to it. Each test runs under its own
timeout capped at -TimeoutCap seconds (60 by default; 0 keeps the tests'
own); a test that runs over is killed with its process tree.

A test whose command is not a program of the bundle (a CMake script, a Python
tool) runs only with -HostCommands, and then only when a program of its
command's name is on PATH; otherwise it is listed as NOT RUN.

Writes results.csv (one row per test, exit codes in hex) and summary.txt
(totals, the output of each failure, the WerFault processes still running at
the end and the WER report folders that appeared during the run) in the
current directory unless -Results and -Summary name other files.

Exit status 0 when every test run passed or was skipped, 1 otherwise.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File run_tests.ps1 -ExcludeLabel 'foreground|input_desktop'
#>
[CmdletBinding()]
param(
    # Run only the tests whose names match this regular expression (ctest -R).
    [string]$Include = '',
    # Leave out the tests whose names match this regular expression (ctest -E).
    [string]$Exclude = '',
    # Run only the tests with a label matching each expression (ctest -L).
    [Alias('L')]
    [string[]]$Label = @(),
    # Leave out the tests with a label matching any expression (ctest -LE).
    [Alias('LE')]
    [string[]]$ExcludeLabel = @(),
    # Also run tests whose command is a host program found on PATH.
    [switch]$HostCommands,
    # The most seconds any test may take; 0 keeps the tests' own limits.
    [double]$TimeoutCap = 60,
    [string]$Results = (Join-Path (Get-Location) 'results.csv'),
    [string]$Summary = (Join-Path (Get-Location) 'summary.txt'),
    # List the selected tests and run none.
    [switch]$List,
    # The bundle directory (default: this file's).
    [string]$Bundle = $PSScriptRoot
)

$ErrorActionPreference = 'Stop'
$Placeholder = '{bundle}'
$Bundle = (Resolve-Path -LiteralPath $Bundle).ProviderPath
$manifest = Get-Content -LiteralPath (Join-Path $Bundle 'gui_forms_test_bundle.json') -Raw -Encoding UTF8 |
    ConvertFrom-Json

# A manifest value as an array of strings (a missing value is empty).
function ConvertTo-List($value) {
    if ($null -eq $value) { return ,@() }
    $items = @()
    foreach ($item in @($value)) { $items += [string]$item }
    return ,$items
}

# `text` with the bundle's directory for the placeholder; a text that is one
# bundle path comes out in Windows separators.
function Expand-BundleText([string]$text) {
    if (-not $text.Contains($Placeholder)) { return $text }
    $replaced = $text.Replace($Placeholder, $Bundle)
    if ($text.StartsWith($Placeholder + '/') -and $text -notmatch '[;|= ]') {
        $replaced = $replaced.Replace('/', '\')
    }
    return $replaced
}

# One argument quoted by the rules the C runtime's parser undoes.
function ConvertTo-CommandArgument([string]$argument) {
    if ($argument.Length -gt 0 -and $argument -notmatch '[\s"]') { return $argument }
    $builder = New-Object System.Text.StringBuilder
    [void]$builder.Append('"')
    $backslashes = 0
    foreach ($character in $argument.ToCharArray()) {
        if ($character -eq '\') { $backslashes += 1; continue }
        if ($character -eq '"') {
            [void]$builder.Append('\' * (2 * $backslashes + 1))
        } elseif ($backslashes -gt 0) {
            [void]$builder.Append('\' * $backslashes)
        }
        $backslashes = 0
        [void]$builder.Append($character)
    }
    [void]$builder.Append('\' * (2 * $backslashes))
    [void]$builder.Append('"')
    return $builder.ToString()
}

# An exit code as the 32-bit hexadecimal Windows reports (0xC0000409).
function Format-ExitCode([int]$code) {
    $unsigned = [BitConverter]::ToUInt32([BitConverter]::GetBytes([int32]$code), 0)
    return ('0x{0:X8}' -f $unsigned)
}

# Whether the filters select `test`.
function Test-Selected($test) {
    $labels = ConvertTo-List $test.labels
    if ($Include -and $test.name -notmatch $Include) { return $false }
    if ($Exclude -and $test.name -match $Exclude) { return $false }
    foreach ($pattern in $Label) {
        if (-not ($labels | Where-Object { $_ -match $pattern })) { return $false }
    }
    foreach ($pattern in $ExcludeLabel) {
        if ($labels | Where-Object { $_ -match $pattern }) { return $false }
    }
    return $true
}

# Applies one ENVIRONMENT_MODIFICATION entry (NAME=operation:value) to the
# table `environment` (name to value; $null removes).
function Set-EnvironmentModification([hashtable]$environment, [string]$modification) {
    $equals = $modification.IndexOf('=')
    if ($equals -lt 0) { return }
    $name = $modification.Substring(0, $equals)
    $rest = $modification.Substring($equals + 1)
    $colon = $rest.IndexOf(':')
    if ($colon -lt 0) { $operation = $rest; $value = '' }
    else { $operation = $rest.Substring(0, $colon); $value = $rest.Substring($colon + 1) }
    if ($environment.ContainsKey($name)) { $current = $environment[$name] }
    else { $current = [Environment]::GetEnvironmentVariable($name, 'Process') }
    switch ($operation) {
        'reset' { $environment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
        'set' { $environment[$name] = $value }
        'unset' { $environment[$name] = $null }
        'string_append' { $environment[$name] = "$current$value" }
        'string_prepend' { $environment[$name] = "$value$current" }
        'path_list_append' { if ($current) { $environment[$name] = "$current;$value" } else { $environment[$name] = $value } }
        'path_list_prepend' { if ($current) { $environment[$name] = "$value;$current" } else { $environment[$name] = $value } }
        'cmake_list_append' { if ($current) { $environment[$name] = "$current;$value" } else { $environment[$name] = $value } }
        'cmake_list_prepend' { if ($current) { $environment[$name] = "$value;$current" } else { $environment[$name] = $value } }
        default { Write-Warning "unknown environment operation '$operation' in '$modification'" }
    }
}

# Ends process `id` and everything it started.
function Stop-ProcessTree([int]$id) {
    & taskkill.exe /PID $id /T /F 2>&1 | Out-Null
}

# Runs `test`; returns its status (PASS, FAIL, TIMEOUT, SKIP, NOT RUN), exit
# code text, seconds and output.
function Invoke-BundleTest($test) {
    $command = @()
    foreach ($word in (ConvertTo-List $test.command)) { $command += Expand-BundleText $word }
    if ($command.Count -eq 0) { return @('NOT RUN', '', 0.0, 'no command') }
    $program = $command[0]
    if (-not $test.in_bundle) {
        $name = Split-Path -Leaf $program
        if (-not $HostCommands) { return @('NOT RUN', '', 0.0, "host command $name (pass -HostCommands)") }
        $found = Get-Command $name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($null -eq $found) { return @('NOT RUN', '', 0.0, "$name is not on PATH") }
        $program = $found.Source
    }
    $environment = @{ 'GUI_FORMS_TEST_ROOT' = $Bundle }
    foreach ($assignment in (ConvertTo-List $test.environment)) {
        $expanded = Expand-BundleText $assignment
        $equals = $expanded.IndexOf('=')
        if ($equals -gt 0) { $environment[$expanded.Substring(0, $equals)] = $expanded.Substring($equals + 1) }
    }
    foreach ($modification in (ConvertTo-List $test.environment_modification)) {
        Set-EnvironmentModification $environment (Expand-BundleText $modification)
    }
    $workingText = $test.working_directory
    if (-not $workingText) { $workingText = "$Placeholder/bin" }
    $working = Expand-BundleText ([string]$workingText)
    New-Item -ItemType Directory -Force -Path $working | Out-Null

    $limit = 0.0
    if ($test.timeout) { $limit = [double]$test.timeout }
    if ($TimeoutCap -gt 0 -and ($limit -le 0 -or $limit -gt $TimeoutCap)) { $limit = $TimeoutCap }

    $information = New-Object System.Diagnostics.ProcessStartInfo
    $information.FileName = $program
    $arguments = @()
    for ($index = 1; $index -lt $command.Count; $index++) { $arguments += ConvertTo-CommandArgument $command[$index] }
    $information.Arguments = [string]::Join(' ', $arguments)
    $information.WorkingDirectory = $working
    $information.UseShellExecute = $false
    $information.RedirectStandardOutput = $true
    $information.RedirectStandardError = $true
    $information.CreateNoWindow = $true
    foreach ($key in $environment.Keys) {
        if ($null -eq $environment[$key]) { [void]$information.EnvironmentVariables.Remove($key) }
        else { $information.EnvironmentVariables[$key] = $environment[$key] }
    }
    $process = New-Object System.Diagnostics.Process
    $process.StartInfo = $information
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    try {
        [void]$process.Start()
    } catch {
        return @('FAIL', '', 0.0, "cannot start ${program}: $($_.Exception.Message)")
    }
    # Both streams read at once, so a full pipe never stalls the test.
    $standardOutput = $process.StandardOutput.ReadToEndAsync()
    $standardError = $process.StandardError.ReadToEndAsync()
    if ($limit -gt 0) { $finished = $process.WaitForExit([int]($limit * 1000)) }
    else { $process.WaitForExit(); $finished = $true }
    if (-not $finished) {
        Stop-ProcessTree $process.Id
        [void]$process.WaitForExit(10000)
    } else {
        $process.WaitForExit()
    }
    $seconds = $clock.Elapsed.TotalSeconds
    [void]$standardOutput.Wait(10000)
    [void]$standardError.Wait(10000)
    $output = ''
    if ($standardOutput.IsCompleted) { $output += $standardOutput.Result }
    if ($standardError.IsCompleted) { $output += $standardError.Result }
    if (-not $finished) { return @('TIMEOUT', '', $seconds, $output) }
    $code = $process.ExitCode
    $codeText = Format-ExitCode $code
    $process.Dispose()

    $skipCode = $test.skip_return_code
    if ($null -ne $skipCode -and "$skipCode" -ne '' -and $code -eq [int]$skipCode) { return @('SKIP', $codeText, $seconds, $output) }
    foreach ($pattern in (ConvertTo-List $test.skip_regular_expression)) {
        if ($output -match $pattern) { return @('SKIP', $codeText, $seconds, $output) }
    }
    $passes = ConvertTo-List $test.pass_regular_expression
    if ($passes.Count -gt 0) {
        $passed = $false
        foreach ($pattern in $passes) { if ($output -match $pattern) { $passed = $true } }
    } else {
        $passed = ($code -eq 0)
    }
    foreach ($pattern in (ConvertTo-List $test.fail_regular_expression)) {
        if ($output -match $pattern) { $passed = $false }
    }
    if (@($true, 'ON', 'TRUE', '1', 1) -contains $test.will_fail) { $passed = -not $passed }
    if ($passed) { $status = 'PASS' } else { $status = 'FAIL' }
    return @($status, $codeText, $seconds, $output)
}

# The WER report folders now present (machine and user report stores).
function Get-WerFolders {
    $roots = @()
    foreach ($base in @($env:ProgramData, $env:LOCALAPPDATA)) {
        if (-not $base) { continue }
        foreach ($store in @('ReportArchive', 'ReportQueue')) {
            $roots += Join-Path $base "Microsoft\Windows\WER\$store"
        }
    }
    $folders = @()
    foreach ($root in $roots) {
        if (Test-Path -LiteralPath $root) {
            $folders += Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue |
                ForEach-Object { $_.FullName }
        }
    }
    return ,$folders
}

$tests = @($manifest.tests | Where-Object { -not $_.disabled -and (Test-Selected $_) })
if ($List) {
    foreach ($test in $tests) {
        $labels = [string]::Join(',', (ConvertTo-List $test.labels))
        $note = ''
        if (-not $test.in_bundle) { $note = '  (host command)' }
        Write-Output "$($test.name)  [$labels]$note"
    }
    exit 0
}

$werBefore = Get-WerFolders
$started = Get-Date
$rows = New-Object System.Collections.Generic.List[object]
$counts = @{}
$failures = New-Object System.Collections.Generic.List[string]
foreach ($test in $tests) {
    $outcome = Invoke-BundleTest $test
    $status = $outcome[0]; $codeText = $outcome[1]; $seconds = [double]$outcome[2]; $output = [string]$outcome[3]
    if ($counts.ContainsKey($status)) { $counts[$status] += 1 } else { $counts[$status] = 1 }
    $line = '{0,-8} {1,10} {2,7:N2}s  {3}' -f $status, $codeText, $seconds, $test.name
    Write-Output $line
    $tail = ''
    if ($status -eq 'FAIL' -or $status -eq 'TIMEOUT') {
        $lines = @($output.Trim() -split "`r?`n")
        if ($lines.Count -gt 20) { $lines = $lines[($lines.Count - 20)..($lines.Count - 1)] }
        $tail = ($lines | ForEach-Object { "         $_" }) -join "`n"
        if ($tail) { Write-Output $tail }
        $failures.Add("-- $line`n$tail")
    } elseif ($status -eq 'NOT RUN') {
        Write-Output "         $output"
    }
    $rows.Add([pscustomobject]@{
        test = $test.name; status = $status; exit = $codeText; seconds = ('{0:N2}' -f $seconds)
        labels = [string]::Join(',', (ConvertTo-List $test.labels))
    })
}
$finished = Get-Date
$werAfter = Get-WerFolders
$newWer = @($werAfter | Where-Object { $werBefore -notcontains $_ })
$werFaults = @(Get-Process -Name WerFault -ErrorAction SilentlyContinue).Count

$rows | Export-Csv -LiteralPath $Results -NoTypeInformation -Encoding UTF8
$totals = 'Totals: ' + ((@($counts.Keys) | Sort-Object | ForEach-Object { "$($_.ToLower())=$($counts[$_])" }) -join ', ') +
    " (of $($tests.Count))"
$werLine = "WerFault processes at end: $werFaults; new WER report folders: $($newWer.Count)"
$sessionId = [System.Diagnostics.Process]::GetCurrentProcess().SessionId
$report = New-Object System.Collections.Generic.List[string]
$report.Add("Test bundle run in $Bundle on $env:COMPUTERNAME")
$report.Add("Started $($started.ToString('s')), finished $($finished.ToString('s')); serial; per-test cap $TimeoutCap s; session id $sessionId")
$report.Add($totals)
$report.Add($werLine)
foreach ($folder in $newWer) { $report.Add("  new WER folder: $folder") }
if ($failures.Count -gt 0) {
    $report.Add('')
    $report.Add('== Failures')
    foreach ($failure in $failures) { $report.Add($failure) }
}
$report | Set-Content -LiteralPath $Summary -Encoding UTF8
Write-Output $totals
Write-Output $werLine
Write-Output "Results: $Results; summary: $Summary"
if ($counts.ContainsKey('FAIL') -or $counts.ContainsKey('TIMEOUT')) { exit 1 }
exit 0
