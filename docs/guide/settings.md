# Settings

Settings apply at once and are saved by themselves. The list on the left has eleven categories. The search in the command palette (`Ctrl+K`) finds single settings too.

## Application

| Setting | Default | What it does |
| --- | --- | --- |
| Start with Windows | Off | Starts shhh when you sign in |
| Keep running in the tray | On | Closing the window hides shhh instead of ending it |
| Confirm before exiting | On | Asks before Exit shhh closes everything |
| Confirm before switching sheets | On | Asks before another sheet stops the one that plays |
| Check the Sheet Library's boards daily | On | Looks for new sheets once a day when you open the library |
| Recording your own keys | In your game | Whether the recorder also keeps the keys you play yourself |
| Desktop notifications | On | Messages in the corner of the screen while shhh isn't in front |
| Show in screen capture and streams | On | Whether recordings and streams see these messages |
| Check for updates | On | Asks GitHub for a newer version |
| Install updates by itself | On | Downloads updates in the background and installs them at the next start |
| YouTube links | | Shows which yt-dlp shhh uses for [YouTube links](transcription.md#youtube-links), and gets a newer one |

**Backups**, **Extensions** and the way to your data folder are here too.

## History

Whether your sessions are recorded in Playback History, and for how long they are kept.

## Workspace

| Setting | Default | What it does |
| --- | --- | --- |
| Open on | Dashboard | The page shhh starts with |
| Reopen the last sheet | On | Loads the sheet you used last |
| Restore the previous session | On | Opens windows, panels and floaters as you left them |
| Keep shhh on top | Off | The same as the pin in the top bar |

The MIDI devices and your saved layouts are here as well.

## Configurations

A **preset** holds a mode, speed, pitch, profiles, loop and start delay. Sort your presets into folders and apply one from the Autoplayer.

**Remember settings for each sheet** (off by default) keeps these settings with every sheet. When you load a sheet again, they come back. You can also choose what new sheets start with.

## Keyboard Shortcuts

All keys and shortcuts, see [Keyboard shortcuts](keyboard-shortcuts.md).

## Themes & Appearance

Themes, note colors and motion, see [Themes](themes.md).

## Playback

| Setting | Default | What it does |
| --- | --- | --- |
| Playback profile | Normal | How long keys are held and how often each is struck |
| Loop the whole sheet | Off | Starts again after the last note |
| Countdown | 3 s | Time before Automatic starts |
| Start delay | None | A longer wait before every Automatic start |
| Start Automatic playback with the pause key | Off | The first note plays when you press `\` in your game |
| Keep transposed notes in range | On | Moves notes back onto the keyboard by octaves |
| Holding a trigger key holds the note | On | Manual: the note lasts as long as you hold the key |
| Never shorter than the note's own length | Off | A quick tap still plays the full length |
| Keep each chord key's own length | On | Chords from MIDI files let each key go in its own time |
| Play with any keys | Off | Manual: any keys can stand in for the trigger |

## Key Repeater

What holding a key does in Manual. Off by default.

## Note Configuration

How many settings are shown (Basic, Advanced, Expert) and whether the original timing is played.

## Visual Viewer

Note colors, density, the waveform, the piano beside the notes, and everything about [floaters](floaters.md). The look of the falling notes is on the Piano Visualizer page, under [Look](visual-viewer.md#look).

## Sheet Editing

**Auto-save sheet edits** is on by default.

## Backups

A backup is one file with what you made and set up in shhh:

- Your sheets with their details, bookmarks, loops, labels and the settings of single notes
- Collections, and the favorites in the Sheet Library
- Note Configuration profiles, humanization configs, presets and layouts
- Themes, Playback History and all settings

Earlier versions of sheets, recordings, transcriptions, extensions and background pictures aren't in it. They are in your [data folder](files-and-extensions.md#where-your-data-is).

shhh makes one every week by itself. You can change that to every day or turn it off, and **Back up now** makes one at once. The newest 10 automatic backups are kept, and the ones you made are never deleted. You find all of this in Settings › Application.

Restoring replaces what you have now. shhh checks the file first, saves the current state as a backup and restarts.

To move to another PC, press **Back up now**, copy the file over and choose **Restore from file…** there.

Backups made before shhh 0.9.2 don't have the Note Configuration profiles, presets, layouts and settings of single sheets and notes. When you restore one, those stay as they are.

**Reset configuration** brings back the default keys, target, pitch and playback settings. Your sheets stay.
