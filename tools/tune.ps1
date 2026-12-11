# Tunes or asks a running puck without a reflash: sends console lines, and with
# -Keymap the key map as LizardKing/mode_lizardking.cpp has it now, then
# restarts the Guide if one was running. Changes last until the puck
# reboots; the Guide's title says "dev overrides" meanwhile. `make keymap`
# and `make tune SET="LK_GYRO_SENS 10"` call it, and `make linklog`.
param(
	[string[]]$Lines = @(),
	[switch]$Keymap,
	# the replies to print: the puck also logs on its own (each haptic it
	# sends is a "# TX" line), which a dump would otherwise pick up
	[string]$Reply = '# ',
	# TinyUSB's hid.h, for the HID_KEY_* codes the key map names
	[string]$HidHeader
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'puck-port.ps1')
. (Join-Path $PSScriptRoot 'keymap-lines.ps1')

if ($Keymap) {
	$Lines = @(Get-KeymapLines $HidHeader) + $Lines
}
# the Guide that holds the port, from wherever it runs (installed, the
# guide drive, the build), to start again afterwards
$guide = Get-CimInstance Win32_Process |
	Where-Object { $_.Name -in 'LizardKing Guide.exe', 'LizardKingGuide.exe' } |
	Select-Object -First 1 -ExpandProperty ExecutablePath
$port = Open-PuckPort
try {
	foreach ($line in $Lines) {
		$port.Write("$line`n")
		Start-Sleep -Milliseconds 20
	}
	# the puck's replies, until 300 ms pass without one
	$port.ReadTimeout = 50
	$quiet = [Diagnostics.Stopwatch]::StartNew()
	while ($quiet.ElapsedMilliseconds -lt 300) {
		try {
			$line = $port.ReadLine()
		} catch [TimeoutException] {
			continue
		}
		if ($line.StartsWith($Reply)) {
			$line.TrimEnd()
			$quiet.Restart()
		}
	}
	if ($Keymap) {
		Write-Host "Key map pushed ($((@(Get-KeymapLines $HidHeader)).Count) pages)."
	}
} finally {
	$port.Close()
}
if ($guide) {
	Start-Process $guide
}
