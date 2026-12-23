# Rwnd

<img src="win/icon.png" width="96" align="right">

A recording and streaming studio for Windows. It saves up to 8 separate audio tracks and keeps the last moments ready to clip.

## Install

1. Download `Rwnd.exe` from the [latest release](../../releases/latest) and put it somewhere permanent, such as Documents. If Windows shows "Windows protected your PC", choose **More info → Run anyway** (the app isn't code-signed).
2. If FFmpeg isn't installed, Rwnd offers to install it with `winget install Gyan.FFmpeg`.

Rwnd looks for new versions when it opens and every 4 hours. You can turn that off in **Settings → App**.

## Releasing a new version

1. Change the number in `VERSION` and write what changed in `RELEASE_NOTES.md`.
2. Push to `main`. GitHub builds `Rwnd.exe` and makes the release.

`./build.sh` makes `dist/Rwnd.exe` on Linux. `page/` is the app's interface, `win/` is the Windows program around it. Inter and JetBrains Mono are bundled under the SIL Open Font License (see `fonts/`).
