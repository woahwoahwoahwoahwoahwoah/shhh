# shhh 0.7.0

A compact window, sustain modes, velocity curve presets and Visual Viewer floaters.

Everything that changed since the last version on GitHub (0.6.5). The same list is in shhh under Help › About shhh › What's New.

## New Features

- Compact window: a small shhh in a window of its own, with five tabs: Play, Library, Config, Transcribe and Settings. Switch from the top bar, the Control Panel, the tray, the command palette or Ctrl+Shift+M, and back again without stopping what's playing
- Play, in the compact window, has Import MIDI and the Viewer and Session floaters on top, then a sheet picker, the sheet and its notes, the playback controls, the mode and speed. A Playback box has Sustain, No Doubles, 88 Keys, Transpose, Octave and Smart Transpose, and a MIDI box has the tracks, the velocity modes and the devices with the MIDI to QWERTY bridge
- Library, in the compact window, is the whole Sheet Library: search, favorites, genres, sorting and MIDI only. Click a sheet to load it and go to Play
- Config, in the compact window, is Note Configuration for the mode you play in: it shows the Automatic, Manual or Natural settings by itself, with Configuration (Configured or Original) and the profile on top and a box for each group of settings
- Transcribe, in the compact window, reads a recording and writes the sheet in front of you while it listens. When it's done, listen to the notes, press Load to play the sheet, or save it as a sheet or a MIDI file
- Settings, in the compact window, has the playback hotkeys, System-wide, the target window and Auto Resume
- Exported themes take their glass with them, background picture included, and importing one brings it back
- The Sheet Library is ready when shhh opens: the first start reads the community's boards, with the progress on the splash, and later starts use what was saved. Without a connection shhh opens anyway
- Sustain modes in Session › Sound › Sustain: Pedal presses your game's pedal key with the music, Hold keeps the notes down until the pedal lifts, and Always holds the pedal key for the whole sheet
- The pedal key is Space by default and can be any key your sheets don't use; Inverted holds it while the pedal is up, for games that sustain unless the key is down
- Velocity curve presets: Linear, Log, Exp and S-curve, as a starting point you can still drag, in the curve editor and in Note Configuration
- Smooth for the velocity curve softens sudden jumps between points, in the picture and in what plays
- The Visual Viewer is a floater like the others: open as many as you like from the Control Panel, each with its own layout, place and size, and close them one by one or all together
- Glass belongs to each theme: changing it in the Theme Editor is part of the theme, kept with Save, dropped with Discard and shown across shhh with Live in app
- The window resizes freely, down to 520 × 400

## Improvements

- Sustain lifts the pedal for a moment at each chord so chords don't blur, and lets go after the cutoff of silence
- Nothing is left held: the pedal key and held notes come up when playing pauses, stops, ends, fails or another sheet loads
- Sustain works in Automatic and Manual Mode, for written sheets and imported MIDI alike; Always applies in Natural Mode too
- With a MIDI output connected, the sustain modes play on the output and no key is pressed
- The sustain mode, Inverted and the pedal key are saved with presets and configurations, and Session › Sound tells you when the pedal key can't work
- Visual Viewer floaters show the sheet's name in their title bar, and their ⋯ menu has the layouts, Lock position, Let clicks pass through and Open the full Visual Viewer
- Your floating viewer settings move to the new Visual Viewer floaters on their own
- Muted text is easier to read in every built-in theme, and the Theme Editor warns when a theme's muted text is hard to read and can fix it
- A Visual Viewer floater opens at the size of its layout, so an Expanded one shows its notes right away
- Pressing Start in the compact window gives the focus back to the window under it, so playing begins in your game right away, and the player's buttons never take the focus from it
- Original plays the sheet exactly as it's written, with none of your Note Configuration settings, so the difference between Configured and Original is easy to hear
- The compact window's height is yours: drag its bottom edge, or double-click it for the usual height
- The compact window is pinned on top each time you open it, and the full window keeps its own pin setting
- In the compact window, notices show as desktop notifications only, once each
- The compact window's tabs use the same settings, sheets, readings and MIDI devices as the full window, so a change in one shows in the other, and switching tabs never stops playback, a reading or a MIDI device

## UI/UX Changes

- In a narrow window the sidebar slides over the page, with no border and a short fade, and closes when you pick a page or click beside it
- In narrow windows, buttons, tabs and dropdowns wrap or shorten, side by side sections stack, and the search box shrinks to an icon
- The Dashboard shows the loaded sheet, and its quick actions no longer repeat the sidebar
- Statistics is one card, with three large figures and a short list
- Note Configuration's tabs are no longer cut off, and one notice shows at a time
- The Sheet Library and the MIDI Importer have their own icons, and fewer icons sit in boxes
- Sustain moved from Session › MIDI to Session › Sound, since it works with keys too
- The Session box is redesigned: each section is a quiet box with a heading, each feature has a short description under its name, with a faint line between them, and each tab has its own tooltip
- Sustain in the Session box has its mode beside the switch, then the pedal key, Inverted and Cutoff on their own lines, shown while it's on
- Partial, Full, Float and Focus sit at the right of the Autoplayer's box, with Automatic, Manual and Natural at the left, all on one line in a narrow window too
- Start has no play icon, and the keys beside it are plain, flat boxes
- Humanization comes first in Note Configuration's Automatic and Manual tabs, and in Config
- Settings › Visual Viewer floater replaces Piano sheet viewer: opacity, always on top and where it opens are in each floater's ⋯ menu, like the other floaters
- The command palette's glass command is Edit glass, and opens the Theme Editor's Glass section
- The compact window has rounded corners and a title bar like a floater's, with the shhh logo, Keep on top, Full window, Minimize and Close
- The compact window shows your theme's background picture whole, fitted to its size, and its notes are plain and centered
- The compact window has simpler sliders, lists and buttons, a short description under each setting, and a scroll bar that lies over the page and never narrows it
- Menus have a fixed width: a long item is shortened with … and shows in full when you point at it
- The Recorder floater has a new look in your theme's accent color, with no red: a filled button and a dot while recording, an outline and two bars when paused, and a larger timer
- Save sheet in the Recorder floater is a filled button in the same style, beside the recording's name
- New users see About shhh the first time, in place of the Get Started tour

## Bug Fixes

- Two messages that showed garbled characters read properly again
- The MIDI Importer's list of imports no longer runs off the side of a narrow window
- Glass no longer saves the moment you touch it, so trying a look out can't change your theme by accident

## Performance and Stability

- Switching between the compact and full window keeps the session, the sheet, the position and every setting as they were
- Visual Viewer floaters come back where you left them when Restore session is on, like the other floaters
