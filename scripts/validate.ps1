Push-Location (Join-Path $PSScriptRoot '../bin')
$previousSync = $env:VK_LAYER_VALIDATE_SYNC
try {
    $env:VK_LAYER_VALIDATE_SYNC = '1'
    $start = [DateTime]::UtcNow
    $p = Start-Process -FilePath '.\main.exe' -PassThru -RedirectStandardOutput out.txt -RedirectStandardError err.txt -ErrorAction Stop
    Start-Sleep -Seconds 10
    $closed = $p.CloseMainWindow()
    if (-not $p.WaitForExit(15000)) { $p.Kill(); throw 'DID-NOT-EXIT' }

    $log = Get-Item ../logs/engine.log -ErrorAction Stop
    if (!$log.Length -or $log.LastWriteTimeUtc -lt $start) { throw 'Missing current engine log' }
    $issues = Select-String -Path $log.FullName, out.txt, err.txt -ErrorAction Stop -Pattern 'validation layer|validation (warning|error)|hazard detected|SYNC-HAZARD|VUID|\[ERROR\]|Debug messenger not available|assertion failed|Some allocations were not freed'
    if ($issues) { $issues | Select-Object -First 10 }
    if (!$closed -or $p.ExitCode -ne 0 -or $issues) { throw "Validation failed (exit=$($p.ExitCode))" }
    'CLEAN-EXIT code=0'
} finally {
    $env:VK_LAYER_VALIDATE_SYNC = $previousSync
    Pop-Location
}
