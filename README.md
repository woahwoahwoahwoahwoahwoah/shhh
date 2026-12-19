<div align="center">
<img width="196" alt="image" src="https://github.com/user-attachments/assets/8ebaeec9-f777-49d5-9de1-7e5e65ef445b" />

# SHHH

**An open-source premium C++ virtual piano autoplayer for Windows and Roblox that plays sheets in your piano game, automatically, or you play yourself with note-assistance.**


![Version](https://img.shields.io/badge/version-0.6.0-informational)
![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-blue)
[![Download](https://img.shields.io/badge/download-Windows%2010%20%7C%2011-brightgreen)](https://github.com/woahwoahwoahwoahwoahwoah/shhh/releases/latest)
![Built with](https://img.shields.io/badge/built%20with-C%2B%2B20%20%C2%B7%20Qt%206-41cd52)
![License](https://img.shields.io/badge/license-GNU-green)
> **No injection.** shhh doesn't inject code into, modify, or read the memory of any app or game. It plays by sending ordinary keyboard input, the same way you'd type it.

[Main Features](#main-features) · [Documentation](https://github.com/woahwoahwoahwoahwoahwoah/shhh/blob/main/DOCUMENTATOIN.md) · [Website](https://woahwoahwoahwoahwoahwoah.github.io/shhh) · [Getting started](#getting-started) · [Building](#building-from-source) · [License](#license)

</div>

---

<p align="center">
<img width="900" alt="image" src="https://github.com/user-attachments/assets/6a8caec1-a60b-4489-aac3-a0bd6b40d873" />
  <br><em>The Dashboard: recent sheets, favorites and quick actions</em>
</p>

| | |
|:---:|:---:|
| <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/db8eb07d-3841-4c09-b2e5-1f76ddea543f" /><br><em>The Autoplayer</em> | <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/e59a84bc-b892-4738-99fe-27a7c80e6350" /><br><em>The Visual Viewer: every note on a time line</em> |
| <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/6ebfa92f-46bc-493c-b3c0-1ddd81b173c7" /><br><em>The Piano Visualizer, 61 keys</em> | <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/0c6fc041-5606-4577-804a-927292cf65aa" /> <br><em>Note Configuration: how every note is played</em> |
| <img width="1077" height="537" alt="image" src="https://github.com/user-attachments/assets/10d855b9-dee2-418b-91cf-ba50b40dc149" /><br><em>The Audio Reader: a recording into a sheet</em> |<img width="1074" height="604" alt="image" src="https://github.com/user-attachments/assets/60e2ef0c-cf3a-49fc-90df-be74d13bb54f" /><br><em>The Music Sheet Reader: convert any PDF into playable notes</em> |
<p align="center">
<img width="900" alt="image" src="https://github.com/user-attachments/assets/d4e74a13-c44d-4417-a0f4-e5669cc8ac47" />  <br>
</p>

---
## Main Features
>  **shhh is still in early development:** Expect performance issues. Everything works, but you may run into bugs and settings may change between versions. Back up your sheets folder before updating (your sheets are plain files you can copy). If something doesn't work as expected, please [open an issue](../../issues) and say what you did, what you expected and what you were playing.

<table>
<tr>
<td width="50%" valign="top">

### Autoplayer

- **Automatic** (the default): press Start and shhh plays the whole sheet, to one window or system-wide. Optional countdown, pause and resume with `\`, and jump to any note.
- **Manual**: each press of the trigger key plays the next note or chord.
- **Natural**: you play on your own keyboard and shhh follows along, marking each note right, wrong, assisted or skipped.
- **Precise timing**: notes run on their own high-priority thread with a high-resolution timer.

</td>
<td width="50%" valign="top">

### Note Configuration (humanizing)

- **Profiles** for delays, variation, chord spread, run spacing and line pauses, so playback sounds played rather than mechanical.
- **Original timing** plays a sheet's own timing exactly.
- **Playback profiles** (Normal, Slow, Fast or your own) set how long keys are held and how often each note is struck.

<em>New to this? See <a href="DOCUMENTATION.md#humanizer">Note Configuration</a>.</em>

</td>
</tr>
<tr>
<td width="50%" valign="top">

### Natural playing help

- **Note Assist** puts wrong keys right: the game gets the sheet's note in place of yours, never both.
- **Matching rules**: Force correct case, Both cases in a chord (`[oO]`), Ignore wrong notes and Either case counts.
- **Playback History** and **Statistics** for every session.

</td>
<td width="50%" valign="top">

### Sheets and library

- **Sheets**: your own collection, with `.mid` files imported as sheets.
- **Sheet Library**: sheets from the virtual piano community's public Trello boards, with search, categories, favorites and one click to play.
- **Three editing views**: visual (drag notes on a timeline), plain text and interactive text.

</td>
</tr>
<tr>
<td width="50%" valign="top">

### Transcribe

- **MIDI Importer** turns `.mid` files into sheets, with automatic chord grouping and range folding.
- **PDF Transcriber** reads printed piano music, digital or scanned, into MIDI and a sheet you can check against the page.
- **Audio Reader** turns a recording or a video's soundtrack into notes, using shhh's own AI engine (more accurate) or the older Basic Pitch engine (faster).
- **Video Reader** reads Synthesia-style videos by watching the keys light up, and can listen to the sound as well for better accuracy.

</td>
<td width="50%" valign="top">

### Viewers and floaters

- **Visual Viewer**: a piano roll of the sheet, with sections to help you improve it.
- **Piano Visualizer**: falling or rising notes on a 61-key piano.
- **Floaters**: small always-on-top windows such as Next note, Current sheet, Piano, Recorder, and Transpose & octave. Open them from the Control Panel or the search bar.

</td>
</tr>
</table>

---

## Getting started

1. Build / download the latest release zip and extract it anywhere. No installer is needed.
2. Run shhh.
3. Import a sheet or MIDI file from the Sheets tab then press "Load in autoplayer".
4. Press **Start** in the Autoplayer and depending on your mode:

| Key | Automatic | Manual | Natural |
| --- | --- | --- | --- |
| `=` `-` | stop | play the next note | skip the note |
| `\` | pause / resume | pause / resume | pause / resume |
| `]` | previous note | previous note | back one note |
| `'` | restart | restart | restart |

All hot-keys can be changed in Settings > Keyboard Shortcuts.

---

## Building from source

**Requirements:** Windows 10/11, Qt 6 (MinGW 64-bit), CMake and Ninja.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=C:\Qt\6.12.1\mingw_64
cmake --build build
```

The release folder and zip is in  `build\dist\`.

---

## License
```text
GNU GENERAL PUBLIC LICENSE
Version 3, 29 June 2007

Copyright (C) 2007 Free Software Foundation, Inc. <https://fsf.org/>
Everyone is permitted to copy and distribute verbatim copies
of this license document, but changing it is not allowed.

Preamble

The GNU General Public License is a free, copyleft license for
software and other kinds of works.

The licenses for most software and other practical works are designed
to take away your freedom to share and change the works.  By contrast,
the GNU General Public License is intended to guarantee your freedom to
share and change all versions of a program--to make sure it remains free
software for all its users.  We, the Free Software Foundation, use the
GNU General Public License for most of our software; it applies also to
any other work released this way by its authors.  You can apply it to
your programs, too.
```

### Third-party components

The GNU License covers our own code. The release bundles other projects that keep their own licenses. Their license files ship next to them in the release folder:

| Component | Used for | License |
| --- | --- | --- |
| [Qt 6](https://www.qt.io/) | the interface | LGPL-3.0 (linked dynamically) |
| [Audiveris](https://github.com/Audiveris/audiveris) | PDF Transcriber's music recognition, run as a separate program | AGPL-3.0 |
| [Basic Pitch](https://github.com/spotify/basic-pitch) | Audio Reader's note model | Apache-2.0 |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | running the note model | MIT |

---

<div align="center">
<sub>shhh is an independent project and isn't associated with any game or piano app.</sub>
</div>

