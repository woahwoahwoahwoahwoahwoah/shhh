<div align="center">
<img width="196" alt="image" src="https://github.com/user-attachments/assets/8ebaeec9-f777-49d5-9de1-7e5e65ef445b" />

# SHHH

**A virtual piano autoplayer for Windows that plays sheets in your piano game, automatically, or yourself with shhh following along. Includes everything you need.**


![Version](https://img.shields.io/badge/version-0.5.0-informational)
![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-blue)
![Built with](https://img.shields.io/badge/built%20with-C%2B%2B20%20%C2%B7%20Qt%206-41cd52)
![License](https://img.shields.io/badge/license-MIT-green)
> **No injection.** shhh doesn't inject code into, modify, or read the memory of any app or game. It plays by sending ordinary keyboard input, the same way you'd type it.

[Main Features](#main-features) · [Documentation](https://github.com/woahwoahwoahwoahwoahwoah/shhh/blob/main/DOCUMENTATOIN.md) · [Getting started](#getting-started) · [Building](#building-from-source) · [License](#license)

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
>  **shhh is still in early development:** Expect performance issues while we still plan on adding more features. Everything works, but you may run into bugs, settings may change between versions, and some behavior can differ from game to game. Back up your sheets folder before updating (your sheets are plain files you can copy). If something doesn't work as expected, please [open an issue](../../issues) and say what you did, what you expected and what you were playing.
### Autoplayer
- **Automatic (the default)** — press the Start button then shhh plays the whole sheet in your target-window or system, with an optional countdown to switch windows, you can pause and resume (with \), and jumping to any note.
- **Manual** — every press of the trigger key plays the next note or chord.
- **Natural** — you play the sheet yourself on your keyboard and shhh follows along, marking each note right, wrong, assisted or skipped.

### Note Configuration (humanizing)
- Allows you to modify profiles including: adding humanization, delays, variation, chord spread, run spacing and line pauses, so playback sounds played rather than mechanical.
- **Original timing** plays a sheet's own timing exactly.
- **Playback profiles** (Normal, Slow, Fast or your own) how long keys are held and how often each note is struck.

This can be confusing for some, see more at [Note Configuration](github.com/woahwoahwoahwoahwoahwoah/shhh/blob/main/DOCUMENTATION.md#Humanizer)

### Natural playing help
- **Note Assist** puts wrong keys right. The game gets the sheet's note in place of yours, never both.
- **Force correct case (lowercase = uppercase)**, **Both cases in a chord** (`[oO]`), **Ignore wrong notes** and **Either case counts**.
- **Playback History** and **Statistics** for every session.

### Sheets and library
- Your own **Sheets**, plus a ready-made **Sheet Library** of sheeet's sourced from trellos.
- Import a `.mid` file and turn them into sheets.
- **Editing in three views**: visual (drag notes on a time line), plain text, and interactive text.

### Transcribe
- **MIDI Importer** turns `.mid` files into sheets, with automatic chord grouping (and range folding.
- **PDF Transcriber** reads printed piano music (digital or scanned) into MIDI and a sheet. You can review and correct the result against the page.
- **Audio Reader** turns a recording or a video's soundtrack into notes and lets you check them against the audio.

### Viewers and floaters
- **Visual Viewer**: a piano-roll of the sheet with sections designed to help you make improvements.
- **Piano Visualizer**: falling / rising notes on a 61-key piano.
- **Floaters**: small always-on-top windows over your screen, such as Next note, Current sheet, Piano, Recorder, and Transpose & octave + more. Discoverable in the control panel or search bar.

### Record
- Records your keyboard inputs and what shhh plays and the keys you play yourself, then trim it, listen, and save it as a sheet.
- The Recorder floater opens when recording starts, and a recording is never lost if a window closes.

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
MIT License

Copyright (c) 2026 shhh contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### Third-party components

The MIT License covers shhh's own code. The release bundles other projects that keep their own licenses. Their license files ship next to them in the release folder:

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

