# Compare the two paths in the same build. Only generated MIDI goes to the new test directory.
param(
    [Parameter(Mandatory=$true)][string]$Audio,
    [string]$Engine = (Join-Path $PSScriptRoot '..\ShhhAudioEngine.exe'),
    [ValidateRange(1,256)][int]$Threads = 2,
    [ValidateRange(1,20)][int]$Runs = 1
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath $Engine).Path
$inputPath = (Resolve-Path -LiteralPath $Audio).Path
$outputDir = Join-Path ([IO.Path]::GetTempPath()) ('ShhhAudioEngine-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $outputDir | Out-Null
Write-Host "Comparison files in $outputDir"
$expected = $null
for ($i=0; $i -lt $Runs; ++$i) {
    $order = @('reference', 'optimized')
    if ($i % 2) { [array]::Reverse($order) }
    foreach ($mode in $order) {
        $midi = Join-Path $outputDir "$i-$mode.mid"
        $arguments = @(('"'+$inputPath+'"'), ('"'+$midi+'"'), '--threads', $Threads)
        if ($mode -eq 'reference') { $arguments += '--reference' }
        $timer = [Diagnostics.Stopwatch]::StartNew()
        $proc = Start-Process -FilePath $exe -ArgumentList $arguments -WindowStyle Hidden -PassThru -RedirectStandardError "$midi.log"
        $peak = 0L
        while (-not $proc.HasExited) {
            $proc.Refresh()
            $peak = [Math]::Max($peak, $proc.PeakWorkingSet64)
            Start-Sleep -Milliseconds 100
        }
        $timer.Stop()
        if ($proc.ExitCode -ne 0) { throw "Transcription failed. See $midi.log" }
        $hash = (Get-FileHash -LiteralPath $midi -Algorithm SHA256).Hash
        if ($null -eq $expected) { $expected = $hash }
        [pscustomobject]@{
            Run = $i + 1
            Mode = $mode
            Seconds = [Math]::Round($timer.Elapsed.TotalSeconds, 2)
            PeakMiB = [Math]::Round($peak/1MB, 1)
            IdenticalMidi = $hash -eq $expected
        }
        if ($hash -ne $expected) { throw "MIDI mismatch. Compare the files in $outputDir" }
    }
}
