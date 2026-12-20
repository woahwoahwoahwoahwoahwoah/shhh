# shhh 0.6.5

Sliders, clear buttons, the Sheet Library floater and smooth dense sheets.

Everything that changed since the last version on GitHub (0.6.0). The same list is in shhh under Help › About shhh › What's New.

## New Features

- The Sheet Library as a floater over your game: search it, star sheets and click one to play it
- MIDI Only, at the top of the Sheet Library and My sheets floaters, lists only the sheets that come from a MIDI file
- Click a MIDI sheet in the Sheet Library floater and it is imported and loaded into the Autoplayer right there, without opening shhh's window
- The Sheet Library's preview shows a MIDI sheet's notes, to scroll and zoom, before you import it
- Speed, the sustain cutoff and the velocity settings have a slider beside their number
- Don't ask again when shhh asks before it stops one sheet to load another; Settings › General › Confirm before switching sheets turns the question back on
- Clear for Recently imported in Collections, Recently loaded in the Sheet Library and Imported here in the MIDI Importer: the list empties, the sheets stay
- Clear for the PDF Transcriber's transcriptions, the Audio Reader's recordings read and the Synthesia Video Reader's videos read, asked first

## Improvements

- The pause key (\ by default) pauses and resumes with a MIDI output connected, whatever window is in front
- The Control Panel's Go to has every page in one row that scrolls sideways, in the sidebar's order, and lights the one that's open
- The PDF Transcriber takes as long as a page needs, and says why when a page can't be read
- Keep playing when it isn't in front is gone: with Target window, playback pauses while your game isn't in front, and Auto Resume goes on when it's back

## UI/UX Changes

- Session › Playing: 88 Keys is here now, and Key presses is the last of the Keys, shown in Manual Mode, where it applies
- Collections: the list of collections and the sheets beside it keep one height and scroll, so a long list no longer stretches the page
- The Autoplayer: the Start / Stop and Pause / Trigger keys beside the Playing / Stopped mark; Edit sheet, favorite and Copy at the far right
- The Sheet Library's formats are Any format, QWERTY and MIDI
- The Sheet Library's preview no longer has Open picture and Read with PDF Transcriber

## Bug Fixes

- The scheduling timer stays beside its checkbox
- Float and Focus stay on their line in Natural Mode
- The PDF Transcriber no longer gives up on a page that takes more than two minutes to read (“No music could be read from these pages”)

## Performance and Stability

- Long, dense and fast sheets play without lag: the Piano Visualizer, the Visual Viewer and the sheet views keep up, and the sheet's length no longer matters
- The MIDI output keeps its timing on complex sheets, and connecting a device while a sheet plays doesn't hold it up
