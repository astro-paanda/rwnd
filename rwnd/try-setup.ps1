# Installs silently, checks that the installed copy starts, then removes it.
param([string] $Setup)
$ErrorActionPreference = 'Stop'
$dir = "$env:LOCALAPPDATA\Programs\Rwnd"
Start-Process (Resolve-Path $Setup).Path -ArgumentList '/S' -Wait
$exe = "$dir\bin\64bit\Rwnd.exe"
if (!(Test-Path $exe)) { throw 'Nothing was installed' }
$p = Start-Process $exe -WorkingDirectory (Split-Path $exe) -ArgumentList '--multi' -PassThru
Start-Sleep 12
if ($p.HasExited) { throw "The installed copy closed by itself with code $($p.ExitCode)" }
Stop-Process $p -Force
Start-Sleep 2
Start-Process "$dir\Uninstall.exe" -ArgumentList '/S', "_?=$dir" -Wait
if (Test-Path $exe) { throw 'Uninstalling left the app behind' }
'Installs, starts and uninstalls'
