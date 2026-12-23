# Starts Rwnd with fresh settings, records a few seconds and checks the recording.
param([string] $App)
$ErrorActionPreference = 'Stop'
New-Item test -ItemType Directory -Force | Out-Null
$exe = (Resolve-Path "$App/bin/64bit/Rwnd.exe").Path

function Shot($name) {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $i = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    [System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
    $i.Save("$pwd\test\$name.png")
}

function Record($name) {
    $p = Start-Process $exe -WorkingDirectory (Split-Path $exe) -ArgumentList '--multi', '--startrecording' -PassThru
    Start-Sleep 30
    Shot "$name-running"
    $alive = !$p.HasExited
    if ($alive) {
        $null = $p.CloseMainWindow()
        Start-Sleep 3
        Shot "$name-closing"
        # closing asks first while it records; Enter says yes
        $shell = New-Object -ComObject WScript.Shell
        $null = $shell.AppActivate($p.Id)
        $shell.SendKeys('{TAB}{ENTER}')
        if (!$p.WaitForExit(20000)) { Shot "$name-stuck"; Stop-Process $p -Force }
    }
    Copy-Item "$env:APPDATA\Rwnd\logs\*" test -ErrorAction SilentlyContinue
    Copy-Item "$env:APPDATA\Rwnd\crashes\*" test -ErrorAction SilentlyContinue
    $log = Get-ChildItem "$env:APPDATA\Rwnd\logs\*.txt" | Sort-Object Name | Select-Object -Last 1
    $text = Get-Content $log -Raw -ErrorAction SilentlyContinue
    Write-Host $text
    if (!$alive) { throw "Rwnd closed by itself with code $($p.ExitCode)" }
    $video = Get-ChildItem "$env:USERPROFILE\Videos\*.mp4" -ErrorAction SilentlyContinue | Select-Object -Last 1
    if (!$video) { throw "No recording was made ($name)" }
    Write-Host "Recorded $($video.Length) bytes ($name)"
    if ($video.Length -lt 50000) { throw "The recording is too small ($name)" }
    Move-Item $video.FullName "test/$name.mp4" -Force
    return $text
}

$null = Record 'plain'
# the same again with a separate, clean picture for the recording
Add-Content "$env:APPDATA\Rwnd\basic\profiles\Untitled\basic.ini" "`n[RwndClean]`nEnabled=true`nWidth=1280`nHeight=720"
$text = Record 'clean'
if (($text -join '') -notmatch 'Recording the clean picture at 1280x720') { throw 'The clean picture was not used' }
