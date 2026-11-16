# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Run an AUTOPILOT=1 cartridge in LoopyMSE (it plays arcade mode's Classic
# by itself) and, given -ObsCtl, record it with an OBS instance that
# captures LoopyMSE's own window and sound (a control script taking
# "launch", "setup EXE", "start" and "stop"). The emulator runs with
# --verbose, its log the run's record: the cartridge's trace marks each
# stage's start (0x40 + stage) and the run's end (0xE5, the name entry
# left), which this script watches; the recording stops -TailSeconds after
# the end. No keys reach the game and the window is never focused or
# raised; -ShotEverySeconds posts the emulator's own F10 to its window (its
# raw picture to a PNG, moved into -ShotDir) to follow a run without OBS.
#
# LoopyMSE and OBS are not part of this repository (scripts/capture.ps1
# says where LoopyMSE is looked for). Take the shared LoopyMSE lock first.
#
# The sound OBS takes from LoopyMSE has come out some 35 dB quiet (peaks
# near -37 dB: the music is all there). Raise it afterwards without
# touching the picture, e.g.
#   ffmpeg -i run.mkv -map 0 -c:v copy -c:a aac -b:a 192k -af volume=34dB out.mkv
# after checking the peak with -af volumedetect.
#
#   ./scripts/record_run.ps1 -Rom LoopyShanghai.bin -Log build\run.log -ObsCtl ..\notes\obsctl.py
param(
    [Parameter(Mandatory = $true)][string]$Rom,
    [Parameter(Mandatory = $true)][string]$Log,
    [string]$ObsCtl = "",
    [string]$LoopyMSEPath = $env:LOOPYMSE_PATH,
    [int]$MaxSeconds = 7200,
    [int]$TailSeconds = 8,
    [int]$ShotEverySeconds = 0,
    [string]$ShotDir = ""
)

$sig = @'
[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, UIntPtr wParam, IntPtr lParam);
[DllImport("user32.dll")] public static extern uint MapVirtualKey(uint uCode, uint uMapType);
'@
if (-not ("Win32Run" -as [type])) { Add-Type -MemberDefinition $sig -Name Win32Run -Namespace "" }

$romFull = (Resolve-Path -LiteralPath $Rom -ErrorAction Stop).Path
$romDir = Split-Path -Parent $romFull
$logFull = if ([System.IO.Path]::IsPathRooted($Log)) { $Log } else { Join-Path (Get-Location).Path $Log }
if (-not $LoopyMSEPath) { $LoopyMSEPath = Join-Path $PSScriptRoot "..\..\emu" }
$exe = Join-Path $LoopyMSEPath "LoopyMSE.exe"
$ctl = if ($ObsCtl) { (Resolve-Path -LiteralPath $ObsCtl -ErrorAction Stop).Path } else { $null }
if ($ShotEverySeconds -gt 0 -and -not $ShotDir) { $ShotDir = Split-Path -Parent $logFull }

# The trace's lines: "BM0_BUFFER_CTRL: 00E5" and the like (the register's
# low byte; lp_platform.h's LP_TRACE).
function Markers {
    if (-not (Test-Path -LiteralPath $logFull)) { return @() }
    Select-String -LiteralPath $logFull -Pattern 'BM0_BUFFER_CTRL: ([0-9A-Fa-f]+)' |
        ForEach-Object { [Convert]::ToInt32($_.Matches[0].Groups[1].Value, 16) -band 0xFF }
}

function Shot([IntPtr]$h, [string]$name) {
    $before = Get-Date
    $scan = [Win32Run]::MapVirtualKey(0x79, 0)
    [Win32Run]::PostMessage($h, 0x104, [UIntPtr]0x79, [IntPtr]([int64](1 -bor ($scan -shl 16)))) | Out-Null
    Start-Sleep -Milliseconds 60
    [Win32Run]::PostMessage($h, 0x105, [UIntPtr]0x79, [IntPtr]([int64](1 -bor ($scan -shl 16) -bor 0xC0000000))) | Out-Null
    for ($t = 0; $t -lt 20; $t++) {
        Start-Sleep -Milliseconds 100
        $got = Get-ChildItem -Path $romDir -Filter "loopymse_*.png" -ErrorAction SilentlyContinue |
            Where-Object { $_.LastWriteTime -ge $before.AddSeconds(-1) } |
            Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($got) { Move-Item -Force $got.FullName (Join-Path $ShotDir $name); return }
    }
}

if ($ctl) {
    python $ctl launch
    if ($LASTEXITCODE -ne 0) { throw "OBS did not start: nothing run" }
    python $ctl nodevices
}
$p = Start-Process -FilePath $exe -WorkingDirectory $LoopyMSEPath `
    -ArgumentList "--verbose", "--cart", "`"$romFull`"" `
    -RedirectStandardOutput $logFull -RedirectStandardError "$logFull.err" `
    -PassThru -NoNewWindow
$recording = $false
try {
    Start-Sleep -Seconds 2
    $p.Refresh()
    $h = $p.MainWindowHandle
    if ($ctl) {
        python $ctl setup LoopyMSE.exe
        python $ctl start
        if ($LASTEXITCODE -ne 0) { throw "OBS did not start recording" }
        $recording = $true
    }
    $t0 = Get-Date
    $end = $null
    $seen = 0
    $nextShot = $ShotEverySeconds
    $parts = @('Original: Classic, tile set 1', 'Original: Classic, tile set 2', 'Original: Classic, tile set 3',
        'Original: Great Wall, tile set 1', 'Original: Great Wall, tile set 2', 'Original: Great Wall, tile set 3',
        'Original: Beijing, tile set 1', 'Original: Beijing, tile set 2', 'Original: Beijing, tile set 3',
        'Arcade: Classic', 'Arcade: Great Wall', 'Arcade: Beijing')
    while (((Get-Date) - $t0).TotalSeconds -lt $MaxSeconds) {
        Start-Sleep -Seconds 5
        if ($p.HasExited) { Write-Output "the emulator exited"; break }
        $el = [int]((Get-Date) - $t0).TotalSeconds
        if ($ShotEverySeconds -gt 0 -and $el -ge $nextShot) {
            Shot $h ("run_{0:D5}.png" -f $el)
            $nextShot += $ShotEverySeconds
        }
        # every marker not reported yet: a stage, a part of the run, the end
        $m = @(Markers)
        for (; $seen -lt $m.Count; $seen++) {
            $v = $m[$seen]
            if ($v -ge 0x40 -and $v -lt 0x40 + 30) {
                Write-Output ("{0,5} s: stage {1}" -f $el, ($v - 0x40 + 1))
            } elseif ($v -ge 0x70 -and $v -lt 0x70 + $parts.Count) {
                Write-Output ("{0,5} s: {1}" -f $el, $parts[$v - 0x70])
            } elseif ($v -eq 0xE5 -and -not $end) {
                $end = Get-Date
                Write-Output ("{0,5} s: the run ended" -f $el)
            }
        }
        if ($end -and ((Get-Date) - $end).TotalSeconds -ge $TailSeconds) { break }
    }
    if ($recording) { python $ctl stop; $recording = $false }
    Write-Output ("run " + $(if ($end) { "ended" } else { "did not end" }) + " after " + [int]((Get-Date) - $t0).TotalSeconds + " s")
} finally {
    if ($recording) { python $ctl stop }
    if (-not $p.HasExited) { $p.Kill(); $p.WaitForExit(5000) | Out-Null }
}
