# shhh 0.9.25
## New Features

- Smart Humanization, a new page under Play, makes a sheet sound as if a person played it. An AI pianist presses the pedal and decides how loud each note is, and small random changes loosen the timing. Each part has its own switch. Everything happens on your PC, and nothing has to be installed
- The page shows the notes, the velocity and the pedal of the original, of the humanized sheet, or both on top of each other. Click a note to read what changed
- Basic shows the few settings that matter most, Advanced and Expert show the rest. Switching between them never changes a setting
- The original stays inside the sheet. Back to the original brings it back exactly, and starting again always begins from it
- Humanize every sheet, a switch beside Start Humanization, in the Session box and in the compact window, does it by itself as soon as you load a sheet. Pieces a person really played stay as they are, and so does a sheet you set back to its original
- Humanization, in the Session box under Playing, shows what the loaded sheet has and starts it from there
- The Audio Reader and the Synthesia Video Reader take YouTube links. Paste one, and shhh downloads the sound of the video, or the video itself, and reads it like a file. No browser opens, and nothing has to be installed
- Humanization configs keep all settings of Smart Humanization under a name. Save as many as you like, load one from the list, or share one as a file
- The compact window has Smart Humanization under Play, with the basic settings and your saved configs, and it takes YouTube links under Transcribe

## Improvements

- Sustain follows the pedal in the sheet. The pedal in MIDI, MuseScore and MusicXML files and in recordings is kept when you import them, and Pedal mode plays it on your pedal key or on the MIDI output. A sheet without a pedal still gets one from shhh. Import older sheets again to get their pedal
- Toggle, the sustain mode for games where one press of the pedal key turns sustain on and the next press turns it off, now follows the music just like Pedal. shhh presses the key once each time the pedal goes down or comes up
- Note Configuration only makes a new profile when you press Save as new profile, beside the ⋯ menu. What you change in a built-in profile stays there until you reset it
- Export as MIDI writes the pedal and the velocity of every key
- Install updates by itself is on from the start in a new shhh. You can turn it off in Settings › Application › Updates

## UI/UX Changes

- The Session floater is easier to read. The dark bars and most of the lines are gone, the name of the sheet is in its title bar, and a wide one puts its settings into two columns
- Fewer boxes. The profile in Note Configuration has none, and neither does the progress of a download or a reading in the Audio Reader, the Synthesia Video Reader and the PDF Transcriber
- Note Configuration only says which playback its settings are for when you play in another mode

## Bug Fixes

- Backups include your Note Configuration profiles, presets, layouts, the bookmarks and note settings of each sheet, and the favorites in the Sheet Library. Before, they were missing after restoring. Make a new backup to have them in it
- Restoring a backup on another PC could look for the sheets in a folder that only the old PC had
- Export as MIDI wrote one velocity for all keys of a chord

## Performance and Stability

- shhh only listens for the keys you set for it, while it waits and while it plays. Before, it watched the whole keyboard all the time. It still does that in Natural playback, with Play with any keys, while it records and with Keep hotkeys from the game turned off, because it needs every key there
- The AI pianist runs inside shhh itself and needs about a second for most sheets. Its files are in the humanization folder inside app
- YouTube links use yt-dlp and FFmpeg, which come with shhh in the youtube folder inside app. When YouTube changes something, shhh can get a newer yt-dlp, from the settings or right where a download failed
- shhh credits Machine Pianist by ArthurlotLi and MIDI Humanizer by vincerubinetti, whose work this is built on, in About
