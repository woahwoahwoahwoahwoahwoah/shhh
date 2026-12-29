# shhh 0.8.3

Three looks for the Piano Visualizer, a Listening floater that hears more, and a calmer Autoplayer page.

Everything that changed since the last version on GitHub (0.8.0). The same list is in shhh under Help › About shhh › What's New.

**You have 0.8.0?** Press **Update** at the top of shhh's window. It downloads this version, checks it and installs it when shhh restarts.

**Coming from 0.7.2 or earlier?** Download the zip below, unpack it and use the new folder once. Your sheets, settings and themes are kept, since they live outside the program's folder.

## New Features

- The Piano Visualizer comes in three styles. Matching Colors lights up every key in the color of its note, Night has dark keys, glowing notes and a few sparks, and Letters on Notes writes the key to press on every note, so you can read ahead
- Look, at the top right of the Piano Visualizer, has everything about a style in one box: the notes, the letters, the lights and the keys. Each style keeps its own settings, and Reset to Defaults only resets the one you're on
- Pause in the Piano Visualizer stops only the picture while your game keeps playing. When nothing is playing, Play plays the sheet just on this piano, and Sound beside it lets you hear it
- Every Piano floater can have a style of its own, in its ⋯ menu
- Piano Check, in the Listening floater, decides if only piano notes are written. Switch it off to write other instruments too. You can change it at any time, and it also applies to the notes already heard
- Load in Autoplayer, in the Listening floater, opens the notes right away without saving them. Save to library is beside it, and you can use both
- Sustain has a third mode, Toggle, for games where one press of the pedal key turns sustain on and the next press turns it off
- Large note, in the Autoplayer's Partial view, shows the next note big above the others

## Improvements

- The Listening floater writes more of the notes: fast and repeated ones, quiet ones, and those at both ends of the keyboard. It also hears music that is turned down low
- The Shhh Audio Engine now follows along while the music plays and puts its more exact notes in place. After Stop only the last seconds are left to check, not the whole piece. A processor with AVX2 is needed for that
- The Audio Reader needs about 40 percent less time with the Shhh Audio Engine, and misses fewer notes than before
- Keys pressed together in a recording become one chord, even if the fingers weren't down at exactly the same moment. Each key still plays at its own time
- Detection in the Audio Reader, set higher, also adds notes the Shhh Audio Engine wasn't sure of, and marks them for you to check
- Reading and listening keep their full speed on battery, also when shhh is in the background
- Long recordings fit into one sheet more easily. The file of a sheet may be 4 MB now instead of 1 MB
- When you press early in Manual mode, the notes in the Piano Visualizer glide to their place instead of jumping

## UI/UX Changes

- The Autoplayer's page is calmer. The name of the sheet and what shhh is doing are at the top, the sheet is in the middle, and the timeline and the buttons stay at the bottom. Most of the boxes around them are gone
- Partial shows its notes in one centered row, and Full fills the page until you drag it to a height of your own. Each view remembers its own layout, side by side or standard
- The Piano Visualizer gives its whole page to the piano, with Play, Look and Floater at the top right and only Start and the tempo below
- Falling notes fade in at the top, and the keys light up in the color of their notes instead of blue
- The note panel in the Visual Viewer slides open and closed, and its settings have no boxes around them
- The piano beside the notes has all its settings together in Settings › Visual Viewer › Visual Viewer piano
- The search field at the top no longer shows Ctrl K. The shortcut still opens it

## Bug Fixes

- The Listening floater took fast and repeated piano notes for something else and left them out, sometimes whole passages
- When Windows handed over the sound a little late, the Listening floater could put a short silence into it
- A long sheet name in Sheets shows its beginning, not its end

## Performance and Stability

- The Piano Visualizer and the Piano floaters draw about a third faster than before, and a paused picture takes no work at all
- The Shhh Audio Engine rests in between while it listens along, so your PC stays responsive
- How the last 20 takes of the Listening floater went is kept in listening.json in shhh's data folder, to find out why notes are missing. It holds no sound and no notes
