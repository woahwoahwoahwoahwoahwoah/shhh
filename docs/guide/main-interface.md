# Main interface

The window has three parts: the sidebar with all pages on the left, the top bar, and the page you are on.

![shhh's window with the Dashboard open: the pages on the left, the search field in the top bar, and recent sheets and favorites on the page](../screenshots/dashboard.webp)

## The sidebar

| Group | Pages |
| --- | --- |
| | **Dashboard**: recent sheets, favorites and quick actions |
| Play | **Autoplayer**, **Visual Viewer**, **Piano Visualizer**, **Note Configuration**, **Smart Humanization** |
| Library | **Sheet Library**, **Sheets**, **Collections** |
| Transcribe | **MIDI Importer**, **LibreScore**, **PDF Transcriber**, **Audio Reader**, **Synthesia Video Reader** |
| Insights | **Playback History**, **Statistics** |
| | **Settings**, and **Exit shhh** in red at the very bottom |

`Ctrl+1` to `Ctrl+9` open the Dashboard, the Autoplayer, the Visual Viewer, Note Configuration, the Sheet Library, Sheets, Collections, Playback History and Statistics. `Ctrl+0` opens Settings, and `Ctrl+B` hides the sidebar. The window can be as small as 520 × 400. In a narrow window the sidebar shows only icons, and when you open it, it slides over the page until you pick one.

## The top bar

From left to right you find the search field, the **Update** button when a new version is out, recent sheets, saved layouts, the pin that keeps shhh above other windows, the button for the compact window, help, settings and the Control Panel.

## Command palette

`Ctrl+K`, or a click on the search field, opens a list of everything shhh can do: pages, sheets, collections, settings, themes and actions. Type a few letters of what you want and press Enter. The letters don't have to be next to each other, so `nwsh` finds *Create new sheet*. With nothing typed, the commands you used last come first.

![The command palette over the Dashboard, with a list of pages and their shortcuts](../screenshots/command-palette.webp)

## The Autoplayer

The name of the sheet is at the top, with what the Autoplayer is doing and its keys below it. The sheet is on the left, and it has two views. The timeline, your place in the sheet, its playing time, Start, Pause and the loop stay at the bottom of the page.

- **Partial** shows the notes around the one you are on in a single row. Tick **Large note** to see the next note large above it.
- **Full** shows the whole sheet. Notes that were played fade out. It fills the page. Drag the lower edge to make it taller or shorter. Double-click the edge to fill the page again.

A click on any note makes it the next one to play. The click itself plays nothing.

![The Autoplayer in the Partial view while it plays: the notes around the current one, the timeline, and the Session box on the right](../screenshots/autoplayer-partial.webp)

On the right is the **Session** box with five tabs:

| Tab | Holds |
| --- | --- |
| **Playing** | Hold to play, Play with any keys, 88 Keys, No Doubles, key presses, Configured or Original, Humanization, the playback profile |
| **Sound** | Speed, tempo, transpose, octave, Smart Transpose, sustain |
| **MIDI** | Devices, the bridge to QWERTY, velocity, the tracks of a MIDI sheet |
| **Sheet** | The loaded sheet, the queue and presets |
| **Target** | Where the notes go, and Auto Resume |

**Side by side** and **Standard** at the top right put the Session box beside the player or below it. Partial starts with Standard and Full with Side by side, and each view remembers its own. **Focus** (`F11`) hides everything but the sheet and the player.

## Control Panel

The round button at the top right opens a second way around shhh: what is playing, recording, the floaters, a row of pages and quick actions such as Focus Mode, the sheets folder and backups.

## Layouts

A layout remembers how the window is arranged: its size and place, the sidebar, the floating viewer, the height of the Full view and the panels of the Visual Viewer. Save one from the layout button in the top bar and switch between them there. Rename or delete them in Settings › Workspace.

shhh also reopens as you left it. Turn that off with **Restore the previous session** in Settings › Workspace.

## Tray icon

Closing the window hides shhh beside the clock, and your keys keep working. Click the icon to bring the window back. Its menu has playback, the mode, the floating viewer, the compact window and **Exit shhh**.

If you would rather have the X end shhh, turn off **Keep running in the tray** in Settings › Application.

## Notifications

While shhh's window is in front, messages show inside it. When it is behind your game or in the tray, they come as small notifications in the corner of the screen. They never take the keyboard, and a click closes them. Settings › Application turns them off or hides them from recordings and streams.

## Keyboard and screen readers

Tab moves through every control, and the one you are on has a clear ring. Screen readers such as Narrator read each control's name and value, and they can change it.
