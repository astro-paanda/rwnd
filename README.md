# Rwnd

Record, stream and clip your games on Windows. Rwnd is [OBS Studio](https://obsproject.com) 33 with a different window: a cleaner layout, Twitch, YouTube and Kick chat in one panel, and a list of your recordings and saved replays.

Everything OBS does is still there: its scenes, sources, filters, encoders, browser sources, plugins and settings.

## Install

Download `Rwnd-Setup.exe` from [Releases](https://github.com/astro-paanda/rwnd/releases) and open it. It doesn't need administrator rights. Windows may warn that it doesn't recognise the app, because the installer isn't signed: choose **More info**, then **Run anyway**.

The first time it opens, Rwnd offers to copy your scenes and settings from OBS Studio. It keeps its own copy in `%APPDATA%\Rwnd`, so OBS Studio stays as it was.

## What's different from OBS Studio

- **Chat**: Twitch, YouTube and Kick messages in one list. Reading needs only your channel names. Sending to Twitch needs a sign-in; YouTube and Kick open their own chat pages for that.
- **Clean recording**: stream with alerts, overlays and sound effects while the recording and replays get a clean picture of their own, at its own size and quality, with each sound on its own track. Each source can show on the stream, in the recording, or both.
- **Rewind**: the last 20 minutes (or up to 2 hours) stay on disk. Save the last 30 seconds to 10 minutes with a button or key, or look back, find the moment and cut the exact clip. Nothing is encoded twice.
- **Go live in several places** at once, with the same picture or a vertical one.
- **Extra files**: your camera or any other source in a file of its own, and a 1080 × 1920 version for Shorts and Reels, both next to the recording.
- **Sound for each app**: the game, voice chat, music and your mic with their own volume and track. One button sets it up for squad games.
- **Starts by itself** when a game opens, sorts files by game and date, beeps when something is saved or goes wrong, warns about a silent mic, and can show viewers another scene when you leave the game.
- **Marks**: a key marks a moment, and loud moments are marked for you. They show in Rewind and in a file that Premiere Pro can open, with the extra files lined up.
- **Moments**: recordings and saved clips with pictures, search, rename and delete. After a session you can go through what you recorded and move what you keep to your editing folder.
- Records your main monitor at its own size and 60 fps from the start, using NVIDIA HEVC when the card has it.
- Updates come from this page's releases.
- It doesn't send logs or crash reports to the OBS Project.

YouTube and Kick don't offer a public way to read chat without an app key, so Rwnd reads the same feeds their own chat pages use. If either site changes those, that chat stops until Rwnd is updated.

## Build

The window is in `frontend/`, and most of what Rwnd adds is in `frontend/rwnd/`. `.github/workflows/windows.yml` builds `Rwnd.exe` and puts it together with the OBS Project's own signed files of the same version. To build all of it yourself, follow the [OBS build instructions](https://github.com/obsproject/obs-studio/wiki/Building-OBS-Studio).

## License and credits

Rwnd is a changed version of OBS Studio 33.0.3, by the OBS Project and its [contributors](AUTHORS). It's free software under the [GNU General Public License, version 2 or later](COPYING), and comes with no warranty. The OBS Project didn't make Rwnd, doesn't endorse it and can't help with it: please report problems [here](https://github.com/astro-paanda/rwnd/issues). OBS's own readme is in [docs](docs/OBS-README.rst).

The font is [Inter](https://rsms.me/inter), under the SIL Open Font License.
