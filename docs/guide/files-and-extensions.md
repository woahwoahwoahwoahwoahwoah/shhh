# Files and extensions

## Where your data is

Everything you make is in `%LOCALAPPDATA%\shhh`. The Control Panel opens this folder for you.

| File or folder | What it holds |
| --- | --- |
| `settings.ini` | Your settings, keys and playback profiles |
| `sheets\` | One `.json` file for each sheet, with earlier versions and pictures in subfolders |
| `collections.json` | Your collections |
| `history.json` | Playback History |
| `themes.json`, `backgrounds\` | Your themes and their pictures |
| `humanizer.json`, `delays.json` | Note Configuration profiles and the settings of single notes |
| `sheetstate.json` | Bookmarks, loops, labels and the last position of each sheet |
| `presets.json`, `workspace.json` | Presets, layouts and the last session |
| `recordings\` | What the recorder kept |
| `transcriptions\`, `audio-transcriptions\`, `video-transcriptions\` | What was read from PDFs, recordings and videos |
| `youtube\` | The sound of YouTube videos you read, for as long as you keep the reading. Also a newer yt-dlp if you got one, and the messages of the last download |
| `sheet-library\`, `score-lists\` | The Sheet Library and the lists of scores, so both work offline |
| `scores\` | Verified original MIDI files produced by the LibreScore CLI for MuseScore links |
| `backups\`, `recovery\` | Backups, and unsaved text after a crash |
| `extensions\` | Extensions |
| `listening.json` | How the last 20 takes of the Listening floater went, for finding out why notes are missing. No sound and no notes are in it |
| `updates\` | GitHub's last answer about new versions |

You can keep your sheets in another folder. Choose it in Settings › Application › Sheets folder. shhh offers to move them there, checks the copies and only then removes the old ones.

## Extensions

An extension is a folder in `extensions\` with a file called `extension.json`. It can add themes, commands for the command palette, and sheets. It can't run any code. shhh only accepts a fixed list of actions, such as opening a page or loading a sheet.

Extensions are off until you turn them on in Settings › Application and allow what they ask for. If a new version of an extension asks for more, it is turned off again until you agree.

```json
{
  "id": "night-pack",
  "name": "Night pack",
  "version": "1.0",
  "author": "You",
  "permissions": ["themes", "commands"],
  "contributes": {
    "themes": [
      { "name": "Ink", "dark": true, "colors": { "sheet": "#101114", "accent": "#E8E8EA" } }
    ],
    "commands": [
      { "title": "Go to statistics", "action": "navigate", "argument": "statistics" }
    ]
  }
}
```

The permissions are `themes`, `commands`, `sheets.read`, `sheets.add` and `playback`.

## Starting shhh from a command line

| Option | What it does |
| --- | --- |
| `--no-splash` | Skips the start screen |

Only one shhh runs at a time. Starting it again brings the open window to the front.
