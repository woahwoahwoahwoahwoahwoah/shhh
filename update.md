# shhh 0.8.0

Updates that install themselves, a Listening floater, MuseScore scores, and a cleaner look.

Everything that changed since the last version on GitHub (0.7.2). The same list is in shhh under Help › About shhh › What's New.

**Coming from 0.7.2 or earlier?** Download the zip below, unpack it and use the new folder once. Your sheets, settings and themes are kept, since they live outside the program's folder. From 0.8.0 on, shhh updates itself.

## New Features

- shhh updates itself. When a new release is out, an Update button shows at the top of the window. One click downloads it, checks it against the checksum GitHub gives for it and unpacks it. It's installed when shhh restarts, and shhh opens again as you left it
- An update can always be taken back. The files of the version you had are kept until the new one has opened. If it doesn't start, or the PC goes off in the middle, shhh puts them back by itself
- Install updates by itself, in Settings › Updates and off by default, gets a new release in the background and installs it the next time shhh starts
- The Listening floater hears the piano music this PC plays and writes it down as a sheet while it plays, about a second behind. Use it over a video, a player or a game. Speech, singing, drums and other instruments are left out, and the sound never leaves your PC
- After you stop listening, the Shhh Audio Engine goes over the same sound once more and puts its more exact notes in place. You can wait for it, skip it or save right away
- Listen to this PC, in the Audio Reader, starts, pauses and saves the Listening floater from the page
- LibreScore, a new page under Transcribe, turns MuseScore files (.mscz and .mscx, from MuseScore 2, 3 and 4) and MusicXML into sheets. See the notes and hear them before you save, choose the instruments, and have repeats written out in the order they're played. Ornaments, swing, arpeggios, dynamics and tempo changes play as they do in MuseScore
- Import a MuseScore link: paste it into LibreScore, and shhh reads the score for you. It asks before it opens a browser, then shows the notes in the same preview as your own files, and nothing is saved until you choose to. A score you already saved is found again without a new download
- MuseScore scores, a new tab in the Sheet Library, searches more than 3,000 openly licensed scores by title, composer or work, also without a connection. Click one to look at it, listen to it and make a sheet of it without leaving the page
- Search musescore.com opens your search there in your own browser. When you save a score, shhh notices it in your Downloads folder and offers to convert it
- The Autoplayer's Full view can be made taller or shorter. Drag its lower edge, or double-click the edge for the usual height. The height is kept, and layouts keep it too

## Improvements

- The compact window never takes the keyboard from your game. Change a setting, open a menu or switch tabs, and the next key you press still goes to the game
- Start and Resume give the focus back to the window you were in last, even with other windows in between
- Sustain really holds your game's pedal key down for as long as the music needs it, and presses it again when you come back to the game after switching windows
- Sustain has two modes, Pedal and Always. Hold is gone, since Pedal now does its job better, and settings that used it use Pedal
- The pedal key in Session › Sound is a small key you click to change, and it lights up while it's held
- Settings has a group for updates, and the tray menu and the command palette show when one is waiting
- The folder you download has only shhh.exe and a folder named app in it, with everything shhh needs inside. Keep the two together

## UI/UX Changes

- Onyx is the default theme. A theme you chose stays as it is
- Pages, cards and lists have a clearer look: title strips on boxes, crisper corners on what holds things and softer ones on what you press, and notes drawn like the keys they are
- The Visual Viewer is one workspace now, with the tools and search on top, the whole sheet as a waveform, the notes below it and playback at the bottom. Notes to come are solid, played ones are outlines and selected ones are blue
- The Visual Viewer floater has its earlier design back
- Note Configuration has icons that show what each setting does
- Right-click menus and the tray menu are smaller, with less empty space
- Tooltips are smaller
- The Autoplayer shows how long a sheet takes, without counting its notes and keys
- All of shhh's texts were gone over and read more plainly

## Bug Fixes

- Tooltips show beside what they belong to. Some used to open far away from it, near the middle of the window, most of all long ones and those of floaters
- A tooltip goes away at once when its window moves
- The pedal key works when it's an arrow key, Right Ctrl or another key from the extended part of the keyboard
- Restarting after restoring a backup no longer finds shhh still running

## Performance and Stability

- shhh asks GitHub for a new release at most every six hours, and GitHub only answers in full when something changed
- An interrupted download goes on where it stopped, also after shhh was closed
- Nothing that was downloaded is opened before its size and checksum match what GitHub gives for it, and every file in it is checked again before it's put in place
- Only files that changed are replaced during an update. Files of your own in shhh's folder are never touched
