#include "HelpContent.h"

#include <QRegularExpression>

namespace Guide {

QStringList categories() {
    return {QStringLiteral("Getting Started"), QStringLiteral("Playback"), QStringLiteral("Session Configuration"),
            QStringLiteral("Sheet Management"), QStringLiteral("Transcription"), QStringLiteral("Floaters and Visualizers"),
            QStringLiteral("Advanced Features")};
}

QVector<Topic> topics() {
    const QString start = QStringLiteral("Getting Started"), play = QStringLiteral("Playback"), session = QStringLiteral("Session Configuration"),
                  sheets = QStringLiteral("Sheet Management"), transcribe = QStringLiteral("Transcription"),
                  views = QStringLiteral("Floaters and Visualizers"), advanced = QStringLiteral("Advanced Features");
    return {
        {start, QStringLiteral("What shhh does"),
         QStringLiteral("<p>shhh plays piano sheets in piano games for you: Roblox pianos and others that play a note for each key "
                        "of your keyboard. It presses the keys, in time, as if you played them. It can also follow along while you "
                        "play yourself, and send everything it plays to MIDI devices.</p>"
                        "<p>Sheets are written in the 61-key notation these games use: <b>1</b> to <b>m</b> from C2 to C7, Shift "
                        "for the black keys (<b>!</b> is C♯2, <b>Q</b> is the black key above <b>q</b>).</p>")},
        {start, QStringLiteral("Your first song"),
         QStringLiteral("<ul><li>Pick a sheet on the <b>Dashboard</b>, in <b>Sheets</b> or the <b>Sheet Library</b>, or paste one with "
                        "<b>Edit sheet</b> in the Autoplayer.</li>"
                        "<li>In the <b>Autoplayer</b>, choose a mode: <b>Automatic</b> plays the whole sheet, <b>Manual</b> plays a note "
                        "each time you press the trigger key (<b>=</b> or <b>-</b>), <b>Natural</b> follows you as you play.</li>"
                        "<li>Press <b>Start</b> and switch to your game. Automatic counts down first (3 s), so there's time.</li>"
                        "<li><b>\\</b> pauses and resumes, <b>'</b> goes back to the first note, <b>Stop</b> ends the session.</li></ul>")},
        {start, QStringLiteral("Getting around"),
         QStringLiteral("<p>The sidebar has every page: <b>Dashboard</b>; to play, the <b>Autoplayer</b>, <b>Visual Viewer</b>, "
                        "<b>Piano Visualizer</b> and <b>Note Configuration</b>; your sheets in the <b>Sheet Library</b>, <b>Sheets</b> "
                        "and <b>Collections</b>; the four <b>Transcribe</b> tools; <b>Playback History</b> and <b>Statistics</b>; then "
                        "<b>Settings</b>.</p><p><b>Ctrl+K</b> opens the command palette, which finds and runs anything. Ctrl+1 … Ctrl+9 "
                        "open the pages in order, Ctrl+0 Settings.</p>")},
        {start, QStringLiteral("The Autoplayer and its tabs"),
         QStringLiteral("<p>The <b>Autoplayer</b> is where sheets are played. On the left, the player: the mode (Automatic, Manual, "
                        "Natural), Start, Pause and Stop, the timeline, and the sheet in a <b>Partial</b> or <b>Full</b> view. On the "
                        "right, the <b>Session</b> box, in five tabs: <b>Playing</b> (how keys are pressed, timing, the playback "
                        "profile), <b>Sound</b> (speed and pitch), <b>MIDI</b> (devices, MIDI playback, velocity, sustain, tracks), "
                        "<b>Sheet</b> (the sheet, the queue, presets) and <b>Target</b> (where the notes go). ← and → move between the "
                        "tabs.</p>")},
        {start, QStringLiteral("Keys that control playback"),
         QStringLiteral("<ul><li><b>=</b> or <b>-</b>: Manual, the next note · Automatic, stop · Natural, skip the note you're on</li>"
                        "<li><b>[</b>: strike the last note again (Manual)</li><li><b>]</b>: back one note</li>"
                        "<li><b>\\</b>: pause and resume</li><li><b>'</b>: back to the first note</li>"
                        "<li><b>F1</b>: start and stop the Autoplayer, from any window</li></ul>"
                        "<p>Each can be changed, up to three keys each, in <b>Settings › Keyboard Shortcuts</b>.</p>")},

        {play, QStringLiteral("Automatic"),
         QStringLiteral("<p>Press Start and shhh plays the whole sheet by itself, timed by the <b>Automatic Configuration</b> (or the "
                        "sheet's own timing). If the game loses focus, playback pauses rather than send notes elsewhere, and with "
                        "<b>Auto Resume</b> it plays on once the game is back. Pause, restart, the note before and jumping to any note "
                        "all work while it plays.</p>")},
        {play, QStringLiteral("Understanding the Autoplayer"),
         QStringLiteral("<p>The <b>timeline</b> shows where you are: click or drag it (or ←, →, Home, End) to move to a note. Clicking a "
                        "note in the Partial or Full view makes it the next one played, without playing it. <b>Loop section</b> "
                        "repeats part of the sheet: Set start and Set end, or drag the loop's ends on the timeline. The key box shows "
                        "the key that plays (Manual) or pauses (Automatic); its Edit opens it in Settings.</p>")},
        {play, QStringLiteral("Starting, pausing and stopping"),
         QStringLiteral("<p><b>Start</b> begins a session (Automatic counts down first, while Scheduling is on). <b>Pause</b>, or "
                        "<b>\</b> in your game, stops without losing your place; press it again to go on. <b>Restart</b> goes back to "
                        "the top. <b>Stop</b> ends the session and lets every key go. <b>Resume at note …</b> carries on where your "
                        "last session of the sheet stopped.</p><p><b>F1</b> starts the Autoplayer from any window, even with shhh "
                        "behind your game, exactly as Start does, and pressed again, stops it, as Stop does. It never starts a "
                        "second session. The Autoplayer shows it as <b>Start / Stop</b>, beside Playing / Stopped; change it in <b>Settings › "
                        "Keyboard Shortcuts</b>.</p>")},
        {play, QStringLiteral("Manual"),
         QStringLiteral("<p>Each press of the trigger key plays the next note: a key, a chord or a run. The <b>Manual "
                        "Configuration</b> shapes what happens inside a press. Holding the trigger holds the note. With <b>Hold \\ to "
                        "play</b> on, holding the pause key plays on through the notes in their own time until you let go.</p>")},
        {play, QStringLiteral("Natural"),
         QStringLiteral("<p>You play the sheet on your own keyboard (or a MIDI keyboard) and shhh follows: each note is marked "
                        "right, wrong, assisted or skipped, and your place moves on. <b>Note Assist</b> can put a wrong key right "
                        "before it reaches the game. Its settings are in <b>Note Configuration › Natural</b>.</p>")},
        {play, QStringLiteral("Speed, tempo and pitch"),
         QStringLiteral("<p><b>Speed</b> (25–400%) scales all of the timing at once, even while playing; <b>Tempo</b> is the same "
                        "speed as beats per minute. <b>Transpose</b> and <b>Octave</b> move every note; notes pushed off the keyboard "
                        "move back by octaves (or are left out, if you turn that off). The sheet itself never changes.</p>")},
        {play, QStringLiteral("Queue, loops and scheduled starts"),
         QStringLiteral("<p>The <b>queue</b> plays sheets one after another. A <b>loop</b> repeats part of a sheet (set it in the Visual "
                        "Viewer) or the whole sheet. In Automatic, <b>Schedule</b> starts playback by itself after a delay.</p>")},
        {play, QStringLiteral("Configuring playback behavior"),
         QStringLiteral("<p>The <b>playback profile</b> (Session › Playing, <b>Choose…</b>) sets how long keys are held and how many "
                        "times each is struck. <b>Settings › Playback</b> has the countdown and start delay, holding the trigger to "
                        "hold a note, the <b>Key Repeater</b> (holding a key repeats), and <b>Play with any keys</b> (Manual: any keys "
                        "stand in for the trigger).</p>")},
        {play, QStringLiteral("Where the notes go"),
         QStringLiteral("<p><b>Session › Target</b>: <b>System-wide</b> sends keys to whatever app is in front (never shhh itself). "
                        "<b>Target window</b> sends them only to the program you choose, and playback pauses while it isn't in front. With "
                        "<b>Auto Resume</b>, it goes on once your game is back in front.</p>")},

        {session, QStringLiteral("The Session box"),
         QStringLiteral("<p>Beside the player in the Autoplayer, in five tabs, each in groups:</p><ul>"
                        "<li><b>Playing</b>: Hold \\ to play, Play with any keys, 88 Keys, No Doubles and, in Manual Mode, Key presses; then Note "
                        "Configuration (configured, or the original timing: the sheet as written); the playback profile last</li>"
                        "<li><b>Sound</b>: speed (a slider), tempo, then Pitch: transpose, octave and Smart Transpose</li>"
                        "<li><b>MIDI</b>: MIDI devices (with Bridge MIDI to QWERTY), MIDI playback (Keep MIDI Playing, "
                        "velocity), MIDI Sustain and MIDI tracks</li>"
                        "<li><b>Sheet</b>: the sheet, the queue and presets</li>"
                        "<li><b>Target</b>: where the notes go, and Auto Resume</li></ul>"
                        "<p>The same Session box also opens as a floater over your game: <b>Session</b> under Settings › Visual "
                        "Viewer › Floaters, or <i>Open floater</i> in the command palette. Both show the same settings: a change in one "
                        "is in the other at once, and opening or closing it never stops playback.</p>")},
        {session, QStringLiteral("Note Configuration"),
         QStringLiteral("<p><b>Configured</b> times the notes with the Note Configuration of the mode you play in (delays, chords, runs, "
                        "variation, rules). <b>Original</b> plays the sheet's own timing without it. It switches at once, even while "
                        "playing. The Note Configuration page edits each mode's.</p>")},
        {session, QStringLiteral("The Sound tab"),
         QStringLiteral("<p><b>Speed</b> and, in Automatic, <b>Tempo</b>. Under <b>Pitch</b>: <b>Transpose</b> (−24 to +24 "
                        "semitones), <b>Octave</b> (−4 to +4) and <b>Smart Transpose</b>. Each applies at once, even while playing. What "
                        "only a MIDI output hears is in the <b>MIDI</b> tab.</p>")},
        {session, QStringLiteral("The MIDI tab"),
         QStringLiteral("<p>Every MIDI setting, in one place. With a MIDI output connected, the notes shhh plays go only there and "
                        "no keys are pressed, for a game or app that reads MIDI. With no output connected, keys are pressed as usual. "
                        "There is nothing to choose: the tab says which it is.</p>"
                        "<p><b>Bridge MIDI to QWERTY</b> (MIDI Devices): your MIDI keyboard presses QWERTY keys. See its own "
                        "topic.</p><p><b>Keep MIDI Playing</b> (on by default): with an output connected, playback goes on whatever "
                        "window is in front. Off, it follows the target window as keys do.</p>")},
        {session, QStringLiteral("Bridge MIDI to QWERTY"),
         QStringLiteral("<p>Check <b>Bridge MIDI to QWERTY</b> under MIDI Input (Session › MIDI, or Settings › Session) and each note "
                        "you play on your MIDI keyboard presses its QWERTY key in your game, and lets it go when you let the note go. "
                        "Chords press every key together; a note-off (or a note-on at velocity 0) releases, and stopping, disconnecting "
                        "the keyboard or unchecking the box lets every key go, so no key is left down.</p>"
                        "<p>It works on its own: the Autoplayer doesn't need to be playing, and Manual and Automatic playback aren't "
                        "started or moved on by it. In <b>Natural Mode</b>, shhh follows the bridged notes as your playing, Note Assist "
                        "included.</p><p>Only notes from C2 to C7 (the 61 QWERTY keys) are pressed. A note outside them isn't moved "
                        "to another octave: it isn't pressed, and the MIDI tab says which note it was.</p>")},
        {session, QStringLiteral("Key presses and No Doubles"),
         QStringLiteral("<p>Key presses is for Manual Mode. <b>Hold</b>: each note's keys stay down for their length · <b>Instant</b>: every key is pressed and let go "
                        "at once.</p><p><b>No Doubles</b>: a key that's still down isn't struck again (nor its MIDI note): it stays "
                        "down as long as the longer of the two. A key that has come up plays again as usual, so repeated notes still "
                        "repeat.</p>")},
        {session, QStringLiteral("MIDI devices"),
         QStringLiteral("<p><b>Session › MIDI</b> (and <b>Settings › Session</b>, which is the same): choose a MIDI <b>input</b> and "
                        "a MIDI <b>output</b>, each connected and disconnected on its own. A device that's unplugged is let go of, "
                        "every note it had sounding first, and connected again when it's back. The circling arrow on the Input "
                        "line looks for devices again (shhh also looks every 2 seconds).</p>"
                        "<ul><li>The <b>output</b> gets every note shhh plays, as MIDI, as long as its key is down. While it's "
                        "connected the notes go only there (no keys are pressed), for a game that reads MIDI.</li>"
                        "<li>The <b>input</b> is a MIDI keyboard: with <b>Bridge MIDI to QWERTY</b>, its notes press their QWERTY "
                        "keys, chords and releases included; notes outside C2–C7 aren't pressed.</li></ul>")},
        {session, QStringLiteral("Virtual MIDI outputs"),
         QStringLiteral("<p>The <b>+</b> on the Output line makes a MIDI device of shhh's own, under a name you choose: other apps "
                        "see it as a MIDI input and can choose it. Choose it as the output, and they get everything shhh plays: all 88 "
                        "keys, chords, velocity and sustain. shhh makes your virtual outputs again each time it starts, until you "
                        "remove them in the same window.</p><p>Windows can't make a MIDI device by itself: this needs the virtual "
                        "MIDI driver that comes with <b>loopMIDI</b> (free, by Tobias Erichsen), which you install yourself. shhh never "
                        "installs a driver, and says so when it isn't there.</p>")},
        {session, QStringLiteral("MIDI velocity"),
         QStringLiteral("<p>How hard each note plays on a MIDI output: 1 is the softest, 127 the hardest (64, mf, is in the middle). "
                        "<b>Constant</b>: every note the same · <b>Randomized</b>: between a lowest and a highest, changing only a "
                        "little from one note to the next · <b>Dynamic</b>: rising, falling, swelling or in waves through the sheet · "
                        "<b>Curve</b>: your own curve, drawn with as many points as you like · <b>From the sheet</b>: a MIDI sheet's "
                        "own velocities, key by key (the default; notes without one play at the velocity you set) · <b>Playing "
                        "speed</b>: faster playing plays harder, slower plays softer, between a softest and a hardest.</p><p>A note's "
                        "own velocity, set in the Visual Viewer, comes before everything. Keys pressed in a game have no velocity: it's "
                        "only ever MIDI. <b>Note Configuration › Velocity</b> (Advanced) holds each mode's finer settings.</p>")},
        {session, QStringLiteral("Playing speed velocity"),
         QStringLiteral("<p>Measures the time between notes as they're played and turns it into velocity: quicker notes are louder. "
                        "<b>Softest</b> and <b>Hardest</b> set the range. In Note Configuration › Velocity: <b>Sensitivity</b> (how much a change of "
                        "speed counts), <b>Response speed</b> (how fast the velocity follows), <b>Smoothing</b> (how many notes the "
                        "speed is measured over) and <b>Reset to defaults</b>. A chord's keys share one velocity, and it follows a "
                        "change of speed as quickly as Response speed says.</p>")},
        {session, QStringLiteral("Simulate Sustain"),
         QStringLiteral("<p>On the MIDI output, a note whose key comes up sounds on for the <b>cutoff</b> (a slider, 0.1 to 30 "
                        "seconds), like a held pedal, with no key to hold. It works whether the Autoplayer is playing or your MIDI keyboard is. Stopping, pausing, turning it off "
                        "or disconnecting lets every note go, so nothing is left sounding.</p>")},
        {session, QStringLiteral("88 Keys"),
         QStringLiteral("<p>A game has 61 keys, a piano 88. With <b>88 Keys</b> (Session › Playing) on, the MIDI output plays a sheet imported from a MIDI "
                        "file at its own pitch: the notes that were moved by octaves to fit the 61 keys sound where they were "
                        "written. Other sheets don't change, and the keys pressed in the game stay the same.</p><p>A sheet can also "
                        "have <b>88 Keys</b> of its own: in <b>Sheets</b>, open it, <b>Edit</b>, and check <b>88 Keys</b> in its "
                        "<b>Details</b>. It's saved with the sheet, and whenever that sheet plays, the MIDI output plays it across "
                        "88 keys even with the Session box's 88 Keys off. The MIDI Importer checks it for a sheet imported with 88 "
                        "keys. It's separate from Bridge MIDI to QWERTY, which always presses the 61 QWERTY keys.</p>")},
        {session, QStringLiteral("Smart Transpose and octave marks"),
         QStringLiteral("<p><b>Smart Transpose</b> (Session › Sound › Pitch, off by default): a note past the keyboard moves by "
                        "whole octaves to the nearest octave it can play, keeping its note name, in what you see and in what plays, "
                        "keys and MIDI alike. The range is the game's 61 keys, or a piano's 88 with 88 Keys and a MIDI output. Notes "
                        "in range keep their own pitch. Off, they keep their written octave.</p><p>A note that sounds in another "
                        "octave than its key has a small mark beside it, raised like an exponent: <b>+1</b> above, <b>(−1)</b> below. "
                        "Marks are shown in every sheet viewer (the Autoplayer, Sheets, the Sheet Library, floaters, the MIDI "
                        "Importer) and in the Visual Viewer; the Piano Visualizer widens its keyboard to show those notes where they "
                        "sound. A note Smart Transpose moves into range loses its mark. The sheet itself never changes.</p>")},
        {session, QStringLiteral("Presets and playback profiles"),
         QStringLiteral("<p>A <b>preset</b> keeps a combination of settings (mode, speed, both configurations, the playback profile, "
                        "transpose, octave, the sheet loop and the start delay) to apply at once. <b>Settings per sheet</b> and the "
                        "configuration history keep more: MIDI velocity, No Doubles, Simulate Sustain and 88 Keys too. A <b>playback "
                        "profile</b> sets how each note is performed: how long keys are held, how many times each is struck.</p>")},

        {sheets, QStringLiteral("Sheets and the Sheet Library"),
         QStringLiteral("<p><b>Sheets</b> keeps your own: create, edit, rename, tag, favorite and delete them, with every earlier "
                        "version kept. The <b>Sheet Library</b> has ready-made sheets to add to yours. <b>Collections</b> group "
                        "sheets.</p><p><b>Clear list</b> empties Recently imported (Collections), Recently loaded (Sheet Library) and "
                        "Imported here (MIDI Importer): the sheets stay. When a sheet is playing and you load another, shhh asks first; "
                        "<b>Don't ask again</b> stops the question, and Settings › General brings it back.</p>")},
        {sheets, QStringLiteral("The Sheet Library"),
         QStringLiteral("<p>The <b>Sheet Library</b> gathers the sheets on the virtual piano community's public Trello boards, and "
                        "any board you add. The first time you open it, shhh reads every board (a few minutes); after that it only "
                        "reads boards that changed (once a day, or when you press <b>Refresh</b>), and everything works offline. "
                        "What it has kept is loaded while shhh starts, with nothing downloaded again.</p>"
                        "<p>The tabs across the top (<b>All sheets</b>, <b>Favorites</b>, <b>Recently loaded</b>, <b>In my Sheets</b> "
                        "and <b>Sources</b>) switch what's listed; the category tabs below narrow it, each with how many sheets it "
                        "has. Search looks at titles, boards, arrangers and lists; <b>QWERTY</b> (sheets written in keys) "
                        "and <b>MIDI</b> (cards with a MIDI file) narrow it by format. The same sheet posted on several boards is shown once.</p>"
                        "<p>A sheet's preview lists, as square buttons in a row you can scroll, the other boards it's on and other "
                        "versions with its title; the one shown now is outlined. Click one to preview it.</p>"
                        "<p><b>Play</b> copies a sheet into your Sheets and loads it into the Autoplayer: it becomes the current sheet "
                        "everywhere: the Autoplayer, Sheets, floaters. A card's transpose is the game's: set it there, since shhh "
                        "plays the keys as written.</p>")},
        {sheets, QStringLiteral("Adding a source to the Sheet Library"),
         QStringLiteral("<p><b>Add source…</b> (Sheet Library, beside Refresh) takes the link of a public Trello board: "
                        "<i>trello.com/b/…</i>. shhh checks the link first: a card's link, another site, or a board that's private, "
                        "closed or doesn't exist is turned down with the reason, and a board already there isn't added twice. Then "
                        "it reads the board like the others. A board you added can be removed from <b>Sources</b> (its trash "
                        "button); the boards shhh comes with stay.</p>")},
        {sheets, QStringLiteral("Library sheets with mistakes"),
         QStringLiteral("<p>A sheet whose brackets don't close, or that has other mistakes, has a <b>Fix</b> button in place of Play. Its preview "
                        "underlines each mistake in red; hover one to see what's wrong. <b>Fix in Sheets</b> copies it into your "
                        "Sheets once, with the arranger as its author and the card's link in its description, and opens it to "
                        "correct. The card on Trello and the library's copy never change, and nothing is added to the notes: you "
                        "fix it yourself.</p>")},
        {sheets, QStringLiteral("MIDI files in the Sheet Library"),
         QStringLiteral("<p>A card with a MIDI file attached has a <b>MIDI</b> tag and <b>Import MIDI</b>. shhh gets the file (and keeps "
                        "it, so it isn't downloaded twice) and opens it in the MIDI Importer, named after the card, with its tracks, "
                        "key count and settings to choose. The sheet it makes keeps the arranger and the card's link; importing the "
                        "same file again opens that sheet instead of making a second one. If Trello "
                        "won't hand over the file, shhh says why.</p><p>The preview shows the MIDI file's notes: scroll to "
                        "move along them, Ctrl+scroll to zoom. In the <b>Sheet Library</b> floater, a click on a MIDI sheet "
                        "imports it with the MIDI Importer's last settings and loads it.</p><p>Cards that are only a picture, with no sheet and no MIDI file, "
                        "aren't listed.</p>")},
        {sheets, QStringLiteral("Importing sheets and their formats"),
         QStringLiteral("<p><b>Import</b> in Sheets (or drop files on it) takes <b>.txt</b> sheets in the 61-key notation, <b>.json</b> "
                        "sheets (which can bring their own settings) and <b>.mid</b> MIDI files. Printed music, recordings and "
                        "keyboard videos become sheets through the Transcribe tools. A sheet you paste with <b>Edit sheet</b> in the "
                        "Autoplayer plays at once and can be saved.</p>")},
        {sheets, QStringLiteral("Writing a sheet"),
         QStringLiteral("<p>Keys one after another play one after another; <b>[qet]</b> is a chord (pressed together), <b>{qet}</b> a "
                        "quick run. Spaces, bar lines and dashes can add pauses (Note Configuration decides how long). "
                        "<b>Help › Notation guide</b> has it all.</p>")},
        {sheets, QStringLiteral("Importing MIDI files"),
         QStringLiteral("<p>A <b>.mid</b> file becomes a sheet with its own timing, every key's length and velocity kept. Choose its "
                        "tracks, leave out drums, and how many keys to import: <b>49, 61, 76 or 88</b>. A game has 61 keys, so notes "
                        "beyond them move by octaves onto the keyboard, and are kept where they were written, for <b>88 Keys</b> on a "
                        "MIDI output.</p>")},
        {sheets, QStringLiteral("MIDI tracks"),
         QStringLiteral("<p>For a sheet imported from a MIDI file with more than one track, <b>Session › MIDI</b> lists the tracks, "
                        "each with a checkbox: uncheck one and its notes are left out of playing and of every view; check it and "
                        "they're back as they were. Nothing is imported again, and nothing of the sheet is lost.</p>")},
        {sheets, QStringLiteral("Saving, versions and recovery"),
         QStringLiteral("<p>Every saved change keeps a version of the sheet to go back to. Unsaved edits left by a run that didn't "
                        "close normally are offered back the next time. <b>Settings › Backups</b> saves and restores everything.</p>")},

        {transcribe, QStringLiteral("The four tools"),
         QStringLiteral("<ul><li><b>MIDI Importer</b>: MIDI files into sheets</li><li><b>PDF Transcriber</b>: printed music, digital "
                        "or scanned</li><li><b>Audio Reader</b>: recordings and the sound of videos</li><li><b>Synthesia Video "
                        "Reader</b>: videos of a keyboard lighting up</li></ul><p>Everything happens on this PC; nothing is sent "
                        "anywhere.</p>")},
        {transcribe, QStringLiteral("Audio Reader"),
         QStringLiteral("<p>Hears a recording note by note (MP3, WAV, FLAC, M4A, OGG and more, or the sound of a video) with the "
                        "<b>Shhh Audio Engine</b> (slower, much more accurate) or the <b>Legacy</b> one (a song in seconds). The notes "
                        "are drawn over the waveform to check against the recording: play both together, correct what's off, then "
                        "<b>Load</b>.</p>")},
        {transcribe, QStringLiteral("PDF Transcriber"),
         QStringLiteral("<p>Reads printed piano music from a PDF, digital or scanned, with Audiveris (open-source music recognition, "
                        "run on this PC). The page is shown beside what was read, unsure notes marked; correct them, then "
                        "<b>Load</b>.</p>")},
        {transcribe, QStringLiteral("Synthesia Video Reader"),
         QStringLiteral("<p>Reads a video of a keyboard lighting up. Its keyboard is found by itself (or set by hand), every key is "
                        "followed from lit to dark, and its sound can be listened to as well. Check the notes beside the video, then "
                        "<b>Load</b>.</p>")},
        {transcribe, QStringLiteral("Checking and loading"),
         QStringLiteral("<p>What was read is shown beside the source (the page, the recording, the video) with the notes it's "
                        "unsure of marked. Correct, add or delete notes, then <b>Load</b> makes it a shhh sheet, through the same "
                        "MIDI import as a .mid file; loading again updates that sheet. <b>Export</b> saves the MIDI.</p>")},
        {transcribe, QStringLiteral("How many keys to import"),
         QStringLiteral("<p>Each tool asks how many keys to import: <b>49</b> (C2–C6), <b>61</b> (C2–C7, a game's), <b>76</b> (E1–G7) "
                        "or <b>88</b> (A0–C8, a whole piano). Notes outside them move by octaves or are left out, as you choose; "
                        "notes beyond the game's 61 move onto its keyboard and keep their own pitch for <b>88 Keys</b>.</p>")},
        {transcribe, QStringLiteral("Auto-check"),
         QStringLiteral("<p><b>Check notes</b> takes a second look at what was read, by other evidence, and suggests changes with how "
                        "sure it is. Nothing changes until you apply a suggestion, and Undo takes any of it back.</p>")},

        {views, QStringLiteral("Visual Viewer"),
         QStringLiteral("<p>The sheet as notes on a timeline, following playback. Select notes to give them settings of their own ("
                        "delay, length, speed, how many times struck, MIDI velocity, a velocity curve across them), mark loops and "
                        "sections, and see why each note plays when it does.</p>")},
        {views, QStringLiteral("Piano Visualizer"),
         QStringLiteral("<p>Notes falling onto a piano keyboard as they play, each key lit as it sounds. When a sheet has notes that "
                        "sound beyond the game's 61 keys, the keyboard widens to show them where they sound; the Visual Viewer keeps "
                        "its own range.</p>")},
        {views, QStringLiteral("Partial and Full views"),
         QStringLiteral("<p>The Autoplayer shows the sheet in a <b>Partial</b> view (the notes around the one you're on) or a <b>Full</b> "
                        "view (the whole sheet, notes already played faded). Click any note to make it the next one played.</p>")},
        {views, QStringLiteral("Floating viewer"),
         QStringLiteral("<p><b>Float</b> (Autoplayer) opens a small window over your game that never takes the keyboard from it: a "
                        "playback bar, a mini sheet or the expanded note view, with the controls and a mini timeline. Drag it anywhere "
                        "(it snaps to the edges), resize it, and it remembers where it was.</p>")},
        {views, QStringLiteral("Floaters"),
         QStringLiteral("<p>Small windows of their own, as many as you like: <b>Next note</b>, <b>Current sheet</b>, <b>Session</b> "
                        "(the Session box), <b>Sheet Library</b>, <b>My sheets</b>, <b>Collections</b> and more (Settings › Visual Viewer › Floaters, or <i>Open floater</i> in the command "
                        "palette). The <b>Recorder</b> floater records a whole session.</p><p>In the Sheet Library and My sheets floaters, "
                        "<b>MIDI Only</b>, beside the ⋯ at the top, lists only the sheets that come from a MIDI file.</p>")},
        {views, QStringLiteral("Customizing floating windows"),
         QStringLiteral("<p>Settings › Visual Viewer › <b>Floating viewers</b> holds them all: opacity, note size, always on top, lock "
                        "position, click-through, where each first appears, <b>Hide from screen recordings</b>, and <b>Hide all / "
                        "Show all</b> with its shortcut.</p>")},

        {advanced, QStringLiteral("Note Configuration in depth"),
         QStringLiteral("<p>Each mode has its own profiles: delays and patterns (<b>40;60;80</b>, <b>30-50</b>), chord spread, run "
                        "spacing, variation and its intensity, rules, a timing curve, sections with profiles of their own, and "
                        "humanization (now and then a missed note, a hesitation). Basic, Advanced and Expert show more or fewer of "
                        "them; what's hidden keeps working.</p>")},
        {advanced, QStringLiteral("MIDI input and output"),
         QStringLiteral("<p>One set of MIDI devices for all of shhh (Session › MIDI, Settings › Session). The output hears every note "
                        "shhh plays (held as long as its key, struck again with a restrike, with its velocity, sustained), and every "
                        "note is let go when playing stops or the device goes. With Bridge MIDI to QWERTY, the input presses QWERTY "
                        "keys. A virtual output lets another app on this PC hear shhh.</p>")},
        {advanced, QStringLiteral("Note velocity"),
         QStringLiteral("<p>Select notes in the Visual Viewer (or a sheet's notes in Sheets) and set their <b>Velocity</b> in the note "
                        "settings, 1–127: it comes before the Session box's velocity mode and the sheet's own. <b>Default</b> lets the "
                        "Session box decide again. With several selected, <b>Velocity curve…</b> goes from one velocity to another "
                        "across them, or follows a curve you draw. Each note keeps its velocity through later edits.</p><p><b>Note "
                        "Configuration</b> (Advanced) has every velocity setting in full, with the curve drawn in place.</p>")},
        {advanced, QStringLiteral("Sustain simulation"),
         QStringLiteral("<p>With <b>Simulate Sustain</b> on (Session › MIDI), every note on the MIDI output rings on after its key comes "
                        "up, for the cutoff. Notes go on sounding only on the MIDI output, never as keys held in the game; Space and "
                        "your other keys are left to your game.</p>")},
        {advanced, QStringLiteral("Advanced playback behavior"),
         QStringLiteral("<p><b>Instant</b> key presses tap every key in Manual Mode; <b>No Doubles</b> never strikes a key still down; <b>Holding the "
                        "note</b> keeps a note's keys down while you hold the trigger; the <b>Key Repeater</b> repeats a held key; "
                        "<b>Keep MIDI Playing</b> plays on to a MIDI output whatever window is in front. Point at any of them to see "
                        "what it does.</p>")},
        {advanced, QStringLiteral("Recording and history"),
         QStringLiteral("<p>The <b>Recorder</b> (a floater, the Control Panel or the command palette) records a whole session (every "
                        "note shhh plays and the keys you play yourself) to keep, or to make into a sheet. <b>Playback History</b> "
                        "keeps every session (what played, how long, how well) and <b>Statistics</b> sums it up.</p>")},
        {advanced, QStringLiteral("Themes, glass and layouts"),
         QStringLiteral("<p><b>Settings › Themes &amp; Appearance</b>: built-in themes and your own. Glass and a background picture are "
                        "in the <b>Theme Editor</b>'s Glass section. Glass stays with the theme you turn it on in: switch to another "
                        "theme and it goes, switch back and it's there again, with no restart. <b>Layouts</b> keep how the window and its panels are arranged, to switch between at once.</p>")},
        {advanced, QStringLiteral("Extensions and the Control Panel"),
         QStringLiteral("<p><b>Extensions</b> add to shhh (Settings › Application). The <b>Control Panel</b>, from the round button "
                        "at the top right, is a second way around shhh: what's playing, recording, the floaters, and <b>Go to</b> with "
                        "every page in a row that scrolls sideways.</p>")},
        {advanced, QStringLiteral("Updates"),
         QStringLiteral("<p>When shhh starts, it asks GitHub whether a newer version has been released (Settings › Startup turns this "
                        "off). It only asks: nothing is downloaded or installed. A newer release is shown with a link to its page, "
                        "and the rest is up to you. <b>Help › About shhh</b> checks again at any time.</p>")},
    };
}

QVector<Topic> search(const QString& query) {
    const QStringList words = query.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QVector<Topic> all = topics();
    if (words.isEmpty()) return all;
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    QVector<Topic> out;
    for (const Topic& t : all) {
        QString text = t.title + QLatin1Char(' ') + t.body;
        text.remove(tags);
        text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
        bool all = true;
        for (const QString& w : words) all &= text.contains(w, Qt::CaseInsensitive);
        if (all) out << t;
    }
    return out;
}

QVector<Release> changelog() {
    return {
        {QStringLiteral("0.6.5"), QStringLiteral("Sliders, clear buttons, the Sheet Library floater and smooth dense sheets"),
         {QStringLiteral("The Sheet Library as a floater over your game: search it, star sheets and click one to play it"),
          QStringLiteral("MIDI Only, at the top of the Sheet Library and My sheets floaters, lists only the sheets that come from a MIDI file"),
          QStringLiteral("Click a MIDI sheet in the Sheet Library floater and it is imported and loaded into the Autoplayer right there, without opening shhh's window"),
          QStringLiteral("The Sheet Library's preview shows a MIDI sheet's notes, to scroll and zoom, before you import it"),
          QStringLiteral("Speed, the sustain cutoff and the velocity settings have a slider beside their number"),
          QStringLiteral("Don't ask again when shhh asks before it stops one sheet to load another; Settings › General › Confirm before switching sheets turns the question back on"),
          QStringLiteral("Clear for Recently imported in Collections, Recently loaded in the Sheet Library and Imported here in the MIDI Importer: the list empties, the sheets stay"),
          QStringLiteral("Clear for the PDF Transcriber's transcriptions, the Audio Reader's recordings read and the Synthesia Video Reader's videos read, asked first")},
         {QStringLiteral("The pause key (\\ by default) pauses and resumes with a MIDI output connected, whatever window is in front"),
          QStringLiteral("The Control Panel's Go to has every page in one row that scrolls sideways, in the sidebar's order, and lights the one that's open"),
          QStringLiteral("The PDF Transcriber takes as long as a page needs, and says why when a page can't be read"),
          QStringLiteral("Keep playing when it isn't in front is gone: with Target window, playback pauses while your game isn't in front, and Auto Resume goes on when it's back")},
         {QStringLiteral("Session › Playing: 88 Keys is here now, and Key presses is the last of the Keys, shown in Manual Mode, where it applies"),
          QStringLiteral("Collections: the list of collections and the sheets beside it keep one height and scroll, so a long list no longer stretches the page"),
          QStringLiteral("The Autoplayer: the Start / Stop and Pause / Trigger keys beside the Playing / Stopped mark; Edit sheet, favorite and Copy at the far right"),
          QStringLiteral("The Sheet Library's formats are Any format, QWERTY and MIDI"),
          QStringLiteral("The Sheet Library's preview no longer has Open picture and Read with PDF Transcriber")},
         {QStringLiteral("The scheduling timer stays beside its checkbox"),
          QStringLiteral("Float and Focus stay on their line in Natural Mode"),
          QStringLiteral("The PDF Transcriber no longer gives up on a page that takes more than two minutes to read (“No music could be read from these pages”)")},
         {QStringLiteral("Long, dense and fast sheets play without lag: the Piano Visualizer, the Visual Viewer and the sheet views keep up, and the sheet's length no longer matters"),
          QStringLiteral("The MIDI output keeps its timing on complex sheets, and connecting a device while a sheet plays doesn't hold it up")}},
        {QStringLiteral("0.6.0"), QStringLiteral("MIDI, the Sheet Library, a Session box floater and a Help window"),
         {QStringLiteral("MIDI devices: a MIDI input and a MIDI output, chosen, connected and disconnected apart, with their status; a device that's unplugged is let go of and taken back when it returns"),
          QStringLiteral("MIDI output: while one is connected, the notes go only there and no keys are pressed, for a game or app that reads MIDI; with none connected, keys are pressed as usual"),
          QStringLiteral("Bridge MIDI to QWERTY: your MIDI keyboard presses the QWERTY keys of its notes (C2–C7) in your game, chords and releases included, without starting the Autoplayer; Natural Mode follows it as your playing"),
          QStringLiteral("Keep MIDI Playing: with a MIDI output connected, playback goes on whatever window is in front"),
          QStringLiteral("Smart Transpose (Session › Sound › Pitch, off by default): notes past the keyboard move by whole octaves into range, in what you see and in what plays, keys and MIDI alike; the sheet itself doesn't change"),
          QStringLiteral("Octave marks: a note that sounds in another octave than its key has a small raised mark beside it, +1 or (−1), in every sheet viewer and the Visual Viewer"),
          QStringLiteral("Virtual MIDI outputs: a MIDI device of shhh's own, under your name, for other apps to choose (needs loopMIDI's driver, which you install yourself)"),
          QStringLiteral("MIDI velocity: From the sheet, Constant, Randomized, Dynamic, your own curve, and Playing speed (faster is louder)"),
          QStringLiteral("Velocity for selected notes in the Visual Viewer: one value, or a curve across them; every velocity setting in Note Configuration too"),
          QStringLiteral("Simulate Sustain on the MIDI output, with a cutoff, no key to hold"),
          QStringLiteral("88 Keys: MIDI sheets play at their own pitch on the MIDI output, for every sheet from the Session box, or for one sheet in Sheets › Details, saved with it"),
          QStringLiteral("How many keys to import (49, 61, 76 or 88) in the MIDI Importer, PDF Transcriber, Audio Reader and Synthesia Video Reader"),
          QStringLiteral("MIDI tracks of an imported sheet, each checked or unchecked without importing it again"),
          QStringLiteral("F1 starts and stops the Autoplayer from any window, never starting a second session (Settings › Keyboard Shortcuts changes it)"),
          QStringLiteral("No Doubles: a key still down isn't struck again"),
          QStringLiteral("The Session box as a floater over your game, kept in sync with the Autoplayer's both ways"),
          QStringLiteral("The Sheet Library reads the community's public Trello boards: thousands of sheets to search, browse by category or board, preview, star and play, kept on your PC to use offline, and checked for new ones daily"),
          QStringLiteral("Add source: add a public Trello board to the Sheet Library by its link, checked first; boards you add can be removed"),
          QStringLiteral("MIDI files attached to Sheet Library cards: Import MIDI opens them in the MIDI Importer, with the card's title and credit, and a second import opens the sheet the first one made"),
          QStringLiteral("Sheet Library sheets with mistakes: each one underlined in the preview, and Fix in Sheets copies the sheet into yours, with its credit, to correct"),
          QStringLiteral("Help › About shhh: About, a built-in guide (How to Use) and What's New, in one window"),
          QStringLiteral("Get Started: a short tour the first time shhh opens, to open again from Help"),
          QStringLiteral("A check for a newer release when shhh starts (only a check: nothing is downloaded)")},
         {QStringLiteral("Loading a sheet from the Sheet Library makes it the current sheet everywhere: the Autoplayer, Sheets and the floaters"),
          QStringLiteral("The Piano Visualizer widens its keyboard to show notes beyond the game's 61 keys where they sound"),
          QStringLiteral("The same sheet on several boards is shown once, with every board it came from"),
          QStringLiteral("The PDF Transcriber's velocities follow crescendos, diminuendos and accents, not only dynamics"),
          QStringLiteral("Glass stays with the theme it's turned on in"),
          QStringLiteral("Hold \\ to play is a toggle like shhh's others"),
          QStringLiteral("The Audio Reader reads files only: YouTube links are gone")},
         {QStringLiteral("The Session box in bordered groups: Playing, Sound, MIDI, Sheet and Target; presets below the queue"),
          QStringLiteral("Playing: keys first, then Note Configuration, and the playback profile at the bottom"),
          QStringLiteral("The MIDI tab has no output modes and no Advanced MIDI: devices, playback, sustain and tracks, evenly spaced"),
          QStringLiteral("The Autoplayer: Resume at note beside Set end; Partial and Full beside the mode; Edit sheet beside Copy; a compact key box with Start / Stop and the trigger"),
          QStringLiteral("The Sheet Library: tabs across the whole width, category tabs with their counts, Add source in place of Add pack; no shhh Essentials and no summary box"),
          QStringLiteral("The Sheet Library's preview: other boards and versions as small square buttons in a row that scrolls sideways, the one shown outlined; the preview stays within the screen and scrolls as one"),
          QStringLiteral("The MIDI Importer: tracks and preview side by side, options compact below, sized to fit the screen"),
          QStringLiteral("Octave marks are raised beside their notes, with no box around them"),
          QStringLiteral("Glass and the background picture are set in the Theme Editor"),
          QStringLiteral("The Session box's Timing is called Note Configuration, like the page it belongs to"),
          QStringLiteral("Transcribe is called Load in the Audio Reader, the PDF Transcriber and the Synthesia Video Reader")},
         {QStringLiteral("Glass no longer stays on after switching to another theme; switching back turns it on again, with no restart"),
          QStringLiteral("Partial and Full no longer overlap the Natural configuration button"),
          QStringLiteral("The MIDI tab no longer leaves gaps at its bottom and around Velocity"),
          QStringLiteral("Help › About shhh opens its window instead of a passing message")},
         {QStringLiteral("The Sheet Library loads while shhh starts, in the background, from what's kept on your PC: nothing is downloaded again, and a library that can't be read doesn't stop shhh starting"),
          QStringLiteral("A library kept by an earlier version is brought up to date from the boards already on your PC, without downloading them again"),
          QStringLiteral("Cards that are only a picture are left out of the Sheet Library, and a card's MIDI file is kept once fetched"),
          QStringLiteral("Bridged keys and MIDI notes are all let go when playing stops, the device goes or the bridge is turned off: no key is left down")}},
    };
}

}
