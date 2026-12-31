#include "HelpContent.h"
#include "core/update/Updater.h"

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
         QStringLiteral("<p>The sidebar has every page, with the <b>Dashboard</b> on top. The <b>Autoplayer</b>, <b>Visual Viewer</b>, "
                        "<b>Piano Visualizer</b> and <b>Note Configuration</b> are for playing. Your sheets are in the <b>Sheet Library</b>, "
                        "<b>Sheets</b> and <b>Collections</b>. The five <b>Transcribe</b> tools make sheets from other things. <b>Playback "
                        "History</b>, <b>Statistics</b> and <b>Settings</b> are at the end.</p><p><b>Ctrl+K</b> opens the command palette, which finds and runs anything. Ctrl+1 … Ctrl+9 "
                        "open the pages in order, Ctrl+0 Settings.</p><p>The window can be as small as 520 × 400. In a narrow window the "
                        "sidebar shows icons, and when you open it, it slides over the page until you pick a page or click beside it.</p>")},
        {start, QStringLiteral("The Autoplayer and its tabs"),
         QStringLiteral("<p>The <b>Autoplayer</b> is where sheets are played. The name of the sheet is at the top, with what shhh is doing below it. "
                        "Then come the mode (Automatic, Manual, Natural) and the sheet in a <b>Partial</b> or <b>Full</b> view. The timeline, Start, Pause "
                        "and Stop stay at the bottom. Beside the sheet or below it is the <b>Session</b> box, in five tabs: <b>Playing</b> (how keys are pressed, timing, the playback "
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
                        "sheet's own timing). With your game chosen in <b>Session › Target</b>, playback pauses when another window comes in "
                        "front, and with <b>Auto Resume</b> it plays on once the game is back. Pause, restart, the note before and jumping to any note "
                        "all work while it plays.</p>")},
        {play, QStringLiteral("Understanding the Autoplayer"),
         QStringLiteral("<p>The <b>timeline</b> shows where you are: click or drag it (or ←, →, Home, End) to move to a note. Clicking a "
                        "note in the Partial or Full view makes it the next one played, without playing it. <b>Loop section</b> "
                        "repeats part of the sheet: Set start and Set end, or drag the loop's ends on the timeline. The key box shows "
                        "the key that plays (Manual) or pauses (Automatic). Its Edit opens it in Settings.</p>")},
        {play, QStringLiteral("Starting, pausing and stopping"),
         QStringLiteral("<p><b>Start</b> begins a session (Automatic counts down first, while Scheduling is on). <b>Pause</b>, or "
                        "<b>\\</b> in your game, stops without losing your place. Press it again to go on. <b>Restart</b> goes back to "
                        "the top. <b>Stop</b> ends the session and lets every key go. <b>Resume at note …</b> carries on where your "
                        "last session of the sheet stopped.</p><p><b>F1</b> starts the Autoplayer from any window, even with shhh "
                        "behind your game, exactly as Start does, and pressed again, stops it, as Stop does. It never starts a "
                        "second session. The Autoplayer shows it as <b>Start / Stop</b>, beside Playing / Stopped. Change it in <b>Settings › "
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
         QStringLiteral("<p><b>Speed</b> (25 to 400%) scales all of the timing at once, even while playing. <b>Tempo</b> is the same "
                        "speed as beats per minute. <b>Transpose</b> and <b>Octave</b> move every note. Notes pushed off the keyboard "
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
         QStringLiteral("<p>Beside the player in the Autoplayer, in five tabs. Each setting has a short "
                        "description under it. Point at a name to read more:</p><ul>"
                        "<li><b>Playing</b>: Hold \\ to play, Play with any keys, 88 Keys, No Doubles and, in Manual Mode, Key presses, then Note "
                        "Configuration (configured, or original: the sheet as written) and the playback profile</li>"
                        "<li><b>Sound</b>: speed (a slider), tempo, then Pitch: transpose, octave and Smart Transpose, then Sustain</li>"
                        "<li><b>MIDI</b>: MIDI devices (with Bridge MIDI to QWERTY), MIDI playback (Keep MIDI Playing, "
                        "velocity) and MIDI tracks</li>"
                        "<li><b>Sheet</b>: the sheet, the queue and presets</li>"
                        "<li><b>Target</b>: where the notes go, and Auto Resume</li></ul>"
                        "<p>The same Session box also opens as a floater over your game: <b>Session</b> under Settings › Visual "
                        "Viewer › Floaters, or <i>Open floater</i> in the command palette. Both show the same settings: a change in one "
                        "is in the other at once, and opening or closing it never stops playback.</p>")},
        {session, QStringLiteral("Note Configuration"),
         QStringLiteral("<p><b>Configured</b> times the notes with the Note Configuration of the mode you play in (delays, chords, runs, "
                        "variation, rules). <b>Original</b> plays the sheet exactly as it's written, without them. Only the playback "
                        "profile's key hold still applies. Your settings are kept and come back with Configured. It switches at once, even while "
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
                        "Chords press every key together. A note-off (or a note-on at velocity 0) releases, and stopping, disconnecting "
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
                        "keys, chords and releases included. Notes outside C2 to C7 aren't pressed.</li></ul>")},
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
                        "<b>Curve</b>: your own curve, drawn with as many points as you like or started from a preset (Linear, Log, Exp, "
                        "S-curve), with <b>Smooth</b> to soften sudden jumps · <b>From the sheet</b>: a MIDI sheet's "
                        "own velocities, key by key (the default, and notes without one play at the velocity you set) · <b>Playing "
                        "speed</b>: faster playing plays harder, slower plays softer, between a softest and a hardest.</p><p>A note's "
                        "own velocity, set in the Visual Viewer, comes before everything. Keys pressed in a game have no velocity: it's "
                        "only ever MIDI. <b>Note Configuration › Velocity</b> (Advanced) holds each mode's finer settings.</p><p>The switch beside "
                        "the mode turns velocity <b>off</b> (it's on by default): every note then plays equally hard, at 100, a note's own "
                        "velocity included. Your settings come back when you turn it on again.</p>")},
        {session, QStringLiteral("Playing speed velocity"),
         QStringLiteral("<p>Measures the time between notes as they're played and turns it into velocity: quicker notes are louder. "
                        "<b>Softest</b> and <b>Hardest</b> set the range. In Note Configuration › Velocity: <b>Sensitivity</b> (how much a change of "
                        "speed counts), <b>Response speed</b> (how fast the velocity follows), <b>Smoothing</b> (how many notes the "
                        "speed is measured over) and <b>Reset to defaults</b>. A chord's keys share one velocity, and it follows a "
                        "change of speed as quickly as Response speed says.</p>")},
        {play, QStringLiteral("Smart Humanization"),
         QStringLiteral("<p>Makes the loaded sheet sound as if a person played it. Press <b>Start Humanization</b> on its page, or <b>Start</b> in "
                        "Session › Playing › Humanization. Playing stops, shhh works for a moment, and the sheet is replaced by the humanized one. "
                        "Its notes stay the same, only how they're played changes.</p><ul>"
                        "<li><b>Pedal</b>: an AI pianist presses and lifts the pedal. To hear it, turn on Sustain in Session › Sound and leave it on Pedal.</li>"
                        "<li><b>Velocity</b>: the same AI decides how loud each note is. Velocity is only heard on a MIDI output, because key presses are always equally loud.</li>"
                        "<li><b>MIDI Randomization</b>: <b>Drift</b> lets the music slowly run ahead and fall behind, <b>Starts</b> plays each note a little early or late, "
                        "<b>Durations</b> makes notes a little shorter or longer.</li></ul>"
                        "<p>Each part has its own switch, and a part that is off leaves the sheet as it is. <b>Basic</b>, <b>Advanced</b> and <b>Expert</b> only "
                        "decide how many settings you see. The picture shows the notes, the velocity and the pedal of the original, of the humanized sheet, or both on top "
                        "of each other. Click a note to read what changed.</p>"
                        "<p>The original is kept inside the sheet. <b>Back to the original</b> brings it back exactly, and starting again always begins from it, so nothing "
                        "is humanized twice. The same settings give the same result. The round arrow beside MIDI Randomization gives you other random values.</p>"
                        "<p><b>Humanize every sheet</b>, off by default, humanizes each sheet as soon as you load it. Press Start in the Autoplayer meanwhile and it begins "
                        "when the sheet is ready. A piece a person really played stays as it is. A sheet you set back to its original stays that way until you press Start Humanization. "
                        "After you change a setting, press Start Humanization to use it for the sheet that is loaded.</p>"
                        "<p>A <b>config</b> keeps all settings of the page under a name. <b>Save</b> makes one, the list loads it again, and its ⋯ menu renames, deletes, exports and "
                        "imports configs. You also find them in the Session box and in the compact window.</p>")},
        {session, QStringLiteral("Simulate Sustain"),
         QStringLiteral("<p>Session › Sound › <b>Sustain</b> makes notes ring on after their keys come up, like a held piano pedal. "
                        "Choose how in the list beside the switch:</p><p><b>Pedal</b> (the default) follows the pedal in the sheet, on your game's pedal key, Space "
                        "unless you choose another. Sheets from MIDI files, MuseScore, MusicXML and recordings have one if the file did, and Smart Humanization "
                        "can add one. For a sheet without a pedal, shhh holds the key while the music rings and lifts it for a moment at each chord so chords "
                        "don't blur. After the <b>cutoff</b> of silence the pedal comes up. <b>Always</b> holds the pedal key from the first note to the end. "
                        "<b>Toggle</b> is for games where one press of the pedal key turns sustain on and the next one turns it off. It follows the same pedal "
                        "as Pedal does, and shhh presses the key once each time the pedal goes down or comes up. Have sustain off in the game when you start.</p><p>"
                        "<b>Inverted</b>, beside the "
                        "pedal key, holds the key while the pedal is up instead, for games that sustain unless it's down.</p><p>The key "
                        "is really held down in your game, and pressed again when you come back to the game after switching windows. "
                        "Pausing, stopping, the sheet ending or another sheet loading lets it go. With a MIDI output connected, notes "
                        "ring on there instead and no key is pressed. In Natural Mode you play the notes, so only Always applies.</p>")},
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
                        "Importer) and in the Visual Viewer. The Piano Visualizer widens its keyboard to show those notes where they "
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
                        "Imported here (MIDI Importer): the sheets stay. When a sheet is playing and you load another, shhh asks first. "
                        "<b>Don't ask again</b> stops the question, and Settings › General brings it back.</p>")},
        {sheets, QStringLiteral("The Sheet Library"),
         QStringLiteral("<p>The <b>Sheet Library</b> gathers the sheets on the virtual piano community's public Trello boards, and "
                        "any board you add. The first time shhh starts, it reads every board before its window opens (a few minutes, with "
                        "the progress on the splash). After that it only reads boards that changed (once a day when you open the page, or "
                        "when you press <b>Refresh</b>), and everything works offline. What it has kept is loaded while shhh starts, with "
                        "nothing downloaded again.</p>"
                        "<p>The tabs across the top (<b>All sheets</b>, <b>Favorites</b>, <b>Recently loaded</b>, <b>In my Sheets</b> "
                        "and <b>Sources</b>) switch what's listed. The category tabs below narrow it, each with how many sheets it "
                        "has. Search looks at titles, boards, arrangers and lists. <b>QWERTY</b> (sheets written in keys) "
                        "and <b>MIDI</b> (cards with a MIDI file) narrow it by format. The same sheet posted on several boards is shown once.</p>"
                        "<p>A sheet's preview lists, as square buttons in a row you can scroll, the other boards it's on and other "
                        "versions with its title. The one shown now is outlined. Click one to preview it.</p>"
                        "<p><b>Play</b> copies a sheet into your Sheets and loads it into the Autoplayer: it becomes the current sheet "
                        "everywhere: the Autoplayer, Sheets, floaters. A card's transpose is the game's: set it there, since shhh "
                        "plays the keys as written.</p>")},
        {sheets, QStringLiteral("MuseScore scores in the Sheet Library"),
         QStringLiteral("<p>The <b>MuseScore scores</b> tab searches more than 3,000 openly licensed scores: piano pieces, songs and "
                        "quartets from five collections. shhh keeps their lists on this PC, so searching works offline. Click a score "
                        "and shhh gets its file and turns it into a sheet right there, to look at, listen to and save.</p>"
                        "<p>musescore.com doesn't allow programs to search it or to download from it. <b>Search musescore.com</b> opens your "
                        "search in your own browser. When you save a score there, shhh notices it in your Downloads folder and "
                        "offers to convert it.</p>")},
        {sheets, QStringLiteral("Adding a source to the Sheet Library"),
         QStringLiteral("<p><b>Add source…</b> (Sheet Library, beside Refresh) takes the link of a public Trello board: "
                        "<i>trello.com/b/…</i>. shhh checks the link first: a card's link, another site, or a board that's private, "
                        "closed or doesn't exist is turned down with the reason, and a board already there isn't added twice. Then "
                        "it reads the board like the others. A board you added can be removed from <b>Sources</b> (its trash "
                        "button). The boards shhh comes with stay.</p>")},
        {sheets, QStringLiteral("Library sheets with mistakes"),
         QStringLiteral("<p>A sheet whose brackets don't close, or that has other mistakes, has a <b>Fix</b> button in place of Play. Its preview "
                        "underlines each mistake in red. Hover one to see what's wrong. <b>Fix in Sheets</b> copies it into your "
                        "Sheets once, with the arranger as its author and the card's link in its description, and opens it to "
                        "correct. The card on Trello and the library's copy never change, and nothing is added to the notes: you "
                        "fix it yourself.</p>")},
        {sheets, QStringLiteral("MIDI files in the Sheet Library"),
         QStringLiteral("<p>A card with a MIDI file attached has a <b>MIDI</b> tag and <b>Import MIDI</b>. shhh gets the file (and keeps "
                        "it, so it isn't downloaded twice) and opens it in the MIDI Importer, named after the card, with its tracks, "
                        "key count and settings to choose. The sheet it makes keeps the arranger and the card's link. Importing the "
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
         QStringLiteral("<p>Keys one after another play one after another. <b>[qet]</b> is a chord (pressed together), <b>{qet}</b> a "
                        "quick run. Spaces, bar lines and dashes can add pauses (Note Configuration decides how long). "
                        "<b>Help › Notation guide</b> has it all.</p>")},
        {sheets, QStringLiteral("Importing MIDI files"),
         QStringLiteral("<p>A <b>.mid</b> file becomes a sheet with its own timing, every key's length and velocity kept. Choose its "
                        "tracks, leave out drums, and how many keys to import: <b>49, 61, 76 or 88</b>. A game has 61 keys, so notes "
                        "beyond them move by octaves onto the keyboard, and are kept where they were written, for <b>88 Keys</b> on a "
                        "MIDI output.</p>")},
        {sheets, QStringLiteral("MIDI tracks"),
         QStringLiteral("<p>For a sheet imported from a MIDI file with more than one track, <b>Session › MIDI</b> lists the tracks, "
                        "each with a checkbox: uncheck one and its notes are left out of playing and of every view. Check it and "
                        "they're back as they were. Nothing is imported again, and nothing of the sheet is lost.</p>")},
        {sheets, QStringLiteral("Saving, versions and recovery"),
         QStringLiteral("<p>Every saved change keeps a version of the sheet to go back to. Unsaved edits left by a run that didn't "
                        "close normally are offered back the next time. <b>Settings › Backups</b> saves your sheets, settings and profiles in one file and restores them, also on another PC. Recordings and transcriptions "
                        "aren't in it.</p>")},

        {transcribe, QStringLiteral("The five tools"),
         QStringLiteral("<ul><li><b>MIDI Importer</b>: MIDI files into sheets</li><li><b>LibreScore</b>: MuseScore and MusicXML "
                        "scores into sheets</li><li><b>PDF Transcriber</b>: printed music, digital "
                        "or scanned</li><li><b>Audio Reader</b>: recordings and the sound of videos</li><li><b>Synthesia Video "
                        "Reader</b>: videos of a keyboard lighting up</li></ul><p>Everything is read on this PC. None of your files "
                        "are sent anywhere.</p>")},
        {transcribe, QStringLiteral("LibreScore"),
         QStringLiteral("<p>Paste a MuseScore score link and select <b>Import</b>. The LibreScore CLI and its runtime ship with shhh. "
                        "shhh asks before it opens a browser to read the score. Without your permission nothing is read. "
                        "The notes then open in the preview, where you choose the settings and save the sheet. "
                        "If the score is unavailable, you can open a local score file. "
                        "A score you already saved is found again without a new download.</p>"
                        "<p>For local files, open a MuseScore file (<b>.mscz</b>, <b>.mscx</b>) or MusicXML to make a sheet with the score's "
                        "own timing, chords, rests, tempo changes, ornaments and dynamics. <b>Play the repeats</b> writes repeats, "
                        "endings, D.C. and D.S. out in the order they are played. The preview shows the notes by hand or the "
                        "finished sheet and plays it. <b>Save to library</b> keeps the sheet, <b>Save and play</b> loads it too.</p>"
                        "<p>No score at hand? Find one in the Sheet Library under <b>MuseScore scores</b>.</p>")},
        {transcribe, QStringLiteral("Audio Reader"),
         QStringLiteral("<p>Hears a recording note by note (MP3, WAV, FLAC, M4A, OGG and more, or the sound of a video) with the "
                        "<b>Shhh Audio Engine</b> (slower, much more accurate) or the <b>Legacy</b> one (a song in seconds). The notes "
                        "are drawn over the waveform to check against the recording: play both together, correct what's off, then "
                        "<b>Load</b>.</p><p>No file? <b>Listen to this PC</b>, on the same page, writes down the piano music your PC "
                        "is playing. It is the Listening floater, started from here.</p>")},
        {transcribe, QStringLiteral("YouTube links"),
         QStringLiteral("<p>Paste the link of a YouTube video into the <b>Audio Reader</b> to read its sound, or into the <b>Synthesia Video "
                        "Reader</b> to read the keys it shows. shhh downloads what it needs and goes on as with a file. No browser opens. "
                        "Use it for videos you are allowed to download: your own, ones with an open license, or ones whose owner agreed.</p>"
                        "<p>The sound stays with the reading until you delete that. A video takes more room, so it goes when you close the "
                        "reading, and <b>Get the video again</b> brings it back.</p>"
                        "<p>shhh doesn't sign in to YouTube. Private videos, videos for members and videos that ask for your age can't be "
                        "read. If YouTube refuses a download, try again a little later. <b>Show details</b> has the messages of the download. "
                        "A newer yt-dlp, the part that gets the videos, may help too: <b>Settings › Application › Updates</b> looks for one.</p>")},
        {transcribe, QStringLiteral("PDF Transcriber"),
         QStringLiteral("<p>Reads printed piano music from a PDF, digital or scanned, with Audiveris (open-source music recognition, "
                        "run on this PC). The page is shown beside what was read, unsure notes marked. Correct them, then "
                        "<b>Load</b>.</p>")},
        {transcribe, QStringLiteral("Synthesia Video Reader"),
         QStringLiteral("<p>Reads a video of a keyboard lighting up. Its keyboard is found by itself (or set by hand), every key is "
                        "followed from lit to dark, and its sound can be listened to as well. Check the notes beside the video, then "
                        "<b>Load</b>.</p><p>Drop a video on the page, or paste a YouTube link.</p>")},
        {transcribe, QStringLiteral("Checking and loading"),
         QStringLiteral("<p>What was read is shown beside the source (the page, the recording, the video) with the notes it's "
                        "unsure of marked. Correct, add or delete notes, then <b>Load</b> makes it a shhh sheet, through the same "
                        "MIDI import as a .mid file. Loading again updates that sheet. <b>Export</b> saves the MIDI.</p>")},
        {transcribe, QStringLiteral("How many keys to import"),
         QStringLiteral("<p>Each tool asks how many keys to import: <b>49</b> (C2 to C6), <b>61</b> (C2 to C7, a game's), <b>76</b> (E1 to G7) "
                        "or <b>88</b> (A0 to C8, a whole piano). Notes outside them move by octaves or are left out, as you choose. "
                        "Notes beyond the game's 61 move onto its keyboard and keep their own pitch for <b>88 Keys</b>.</p>")},
        {transcribe, QStringLiteral("Auto-check"),
         QStringLiteral("<p><b>Check notes</b> takes a second look at what was read, by other evidence, and suggests changes with how "
                        "sure it is. Nothing changes until you apply a suggestion, and Undo takes any of it back.</p>")},

        {views, QStringLiteral("Visual Viewer"),
         QStringLiteral("<p>The sheet as notes on a timeline, following playback. The waveform on top shows the whole sheet, and the part you "
                        "are looking at opens into the notes below it. Notes to come are solid, played ones are outlines and selected "
                        "ones are blue. The lane under the notes shows how long each one waits.</p><p>Select notes to give them settings "
                        "of their own (delay, length, speed, how many times struck, MIDI velocity, a velocity curve across them), mark "
                        "loops and sections, and see why each note plays when it does. The button at the top right hides the note "
                        "panel to leave all the room to the notes.</p>")},
        {views, QStringLiteral("Piano Visualizer"),
         QStringLiteral("<p>Notes falling onto a piano keyboard as they play, each key lit as it sounds. When a sheet has notes that "
                        "sound beyond the game's 61 keys, the keyboard widens to show them where they sound. The Visual Viewer keeps "
                        "its own range.</p><p><b>Look</b> at the top right has three styles: <b>Matching Colors</b>, where each key lights up "
                        "in the color of its note, <b>Night</b>, with dark keys and glowing notes, and <b>Letters on Notes</b>, where every note "
                        "shows the key to press. Each one keeps its own settings, and <b>Reset to Defaults</b> resets only the one you're on. "
                        "Piano floaters look the same, unless you choose another style in their ⋯ menu.</p><p><b>Play</b> plays the sheet only "
                        "on this piano, and <b>Sound</b> beside it lets you hear it. While shhh plays in your game, <b>Pause</b> only stops "
                        "the picture and your game keeps playing.</p>")},
        {views, QStringLiteral("Partial and Full views"),
         QStringLiteral("<p>The Autoplayer shows the sheet in a <b>Partial</b> view (the notes around the one you're on, in one row) or a <b>Full</b> "
                        "view (the whole sheet, notes already played faded). Click any note to make it the next one played.</p><p>Tick <b>Large note</b> "
                        "in the Partial view to see the next note big above the others. Full fills the page. Drag its lower edge to make it taller or "
                        "shorter, and double-click the edge to fill the page again.</p><p>Each view remembers its own layout, with the Session box "
                        "beside the sheet or below it.</p>")},
        {views, QStringLiteral("Visual Viewer floater"),
         QStringLiteral("<p><b>Float</b> (Autoplayer) or <b>Viewer</b> in the Control Panel opens a Visual Viewer floater over your game "
                        "that never takes the keyboard from it: a playback bar, a mini sheet or the expanded note view, with the controls and "
                        "a mini timeline. Open as many as you like, each with its own layout, place and size. Its ⋯ menu has the layouts, "
                        "Lock position, Let clicks pass through, opacity and always on top.</p>")},
        {views, QStringLiteral("Listening floater"),
         QStringLiteral("<p>Hears the piano music this PC plays and writes it down as a sheet while it plays. Open <b>Listening</b> under "
                        "Settings › Visual Viewer › Floaters, or use <b>Listen to this PC</b> in the Audio Reader. Start the music in a video, a player or a game, and press <b>Start "
                        "listening</b>. The notes appear within a second after they sound, and more exact ones take their place a little later. <b>Pause</b> leaves "
                        "out what plays until you resume.</p><p>After <b>Stop</b>, the last seconds are gone over once more. Then you can choose <b>Save to library</b>, "
                        "which makes a sheet with the timing and lengths of the notes, or <b>Load in Autoplayer</b>, which opens the notes there without "
                        "saving them, or both.</p><p>With <b>Piano Check</b> on, only piano notes are written: speech, singing, organ, strings, winds and drums are left out. Switch it off to write other instruments too, at any time and also afterwards. A guitar, a harp "
                        "or a music box sounds close to a piano, so their notes can come through. The sound never leaves this PC.</p>")},
        {views, QStringLiteral("Compact window"),
         QStringLiteral("<p>The <b>compact</b> button in the top bar, Compact window in the Control Panel or the tray, or Ctrl+Shift+M "
                        "swaps shhh's window for a small one of its own with five tabs. <b>Play</b> has Import MIDI, the Viewer and Session floaters, "
                        "a sheet picker, the sheet and its notes, the playback controls, the mode and speed, then sustain, No Doubles, 88 Keys, "
                        "transpose, octave, Smart Transpose, Smart Humanization, the MIDI tracks, velocity and MIDI devices. <b>Library</b> is the whole "
                        "Sheet Library. <b>Config</b> is Note Configuration for the mode you play in. <b>Transcribe</b> reads a recording or a YouTube link and writes the sheet in front of you as it listens. <b>Load</b> plays it. <b>Settings</b> has the hotkeys, "
                        "System-wide, the target window and Auto Resume.</p>"
                        "<p>It's the same shhh: a change in one window shows in the other, and switching tabs never stops anything. "
                        "It stays on top of other windows (the pin turns that off) but always under your floaters. It never takes the keyboard "
                        "from your game: change Transpose or any other setting, and the next key you press still goes to the game. "
                        "Start gives the focus back to the window you were in last, so playing begins there. Its notices show as desktop notifications. Drag its title "
                        "bar to move it and its bottom edge to change its height (double-click that edge for the usual one). The expand "
                        "button brings the full window back where it was. Switching never stops or changes what's "
                        "playing.</p>")},
        {views, QStringLiteral("Floaters"),
         QStringLiteral("<p>Small windows of their own, as many as you like: <b>Next note</b>, <b>Current sheet</b>, <b>Session</b> "
                        "(the Session box), <b>Sheet Library</b>, <b>My sheets</b>, <b>Collections</b>, <b>Listening</b> and more (Settings › Visual Viewer › Floaters, or <i>Open floater</i> in the command "
                        "palette). The <b>Recorder</b> floater records a whole session.</p><p>In the Sheet Library and My sheets floaters, "
                        "<b>MIDI Only</b>, beside the ⋯ at the top, lists only the sheets that come from a MIDI file.</p>")},
        {views, QStringLiteral("Customizing floating windows"),
         QStringLiteral("<p>Each floater's ⋯ menu has its opacity, always on top and <b>Hide from screen capture</b>. Settings › Visual "
                        "Viewer › <b>Floating viewers</b> holds what they share: the Visual Viewer floater's layout, note size, lock position and "
                        "click-through, <b>Hide from screen recordings</b>, and <b>Hide all / Show all</b> with its shortcut.</p>")},

        {advanced, QStringLiteral("Note Configuration in depth"),
         QStringLiteral("<p>Each mode has its own profiles: delays and patterns (<b>40;60;80</b>, <b>30-50</b>), chord spread, run "
                        "spacing, variation and its intensity, rules, a timing curve, sections with profiles of their own, and "
                        "humanization (now and then a missed note, a hesitation). Basic, Advanced and Expert show more or fewer of "
                        "them. What's hidden keeps working.</p><p>What you change in a built-in profile stays there until you choose <b>Reset to its defaults</b> in the ⋯ menu. "
                        "<b>Save as new profile</b>, beside that menu, keeps your settings as a profile of their own.</p>")},
        {advanced, QStringLiteral("MIDI input and output"),
         QStringLiteral("<p>One set of MIDI devices for all of shhh (Session › MIDI, Settings › Session). The output hears every note "
                        "shhh plays (held as long as its key, struck again with a restrike, with its velocity, sustained), and every "
                        "note is let go when playing stops or the device goes. With Bridge MIDI to QWERTY, the input presses QWERTY "
                        "keys. A virtual output lets another app on this PC hear shhh.</p>")},
        {advanced, QStringLiteral("Note velocity"),
         QStringLiteral("<p>Select notes in the Visual Viewer (or a sheet's notes in Sheets) and set their <b>Velocity</b> in the note "
                        "settings, 1 to 127: it comes before the Session box's velocity mode and the sheet's own. <b>Default</b> lets the "
                        "Session box decide again. While Velocity is off there, it isn't used. With several selected, <b>Velocity curve…</b> goes from one velocity to another "
                        "across them, or follows a curve you draw. Each note keeps its velocity through later edits.</p><p><b>Note "
                        "Configuration</b> (Advanced) has every velocity setting in full, with the curve drawn in place.</p>")},
        {advanced, QStringLiteral("Sustain simulation"),
         QStringLiteral("<p>Sustain plays a pedal along with the music, on the <b>pedal key</b> you choose in Session › Sound › Sustain or on "
                        "the MIDI output. A pedal key that's also one of your shortcuts is pointed out there. "
                        "Nothing stays down after playing stops, and the mode, Inverted and the pedal key are saved with presets and "
                        "configurations.</p>")},
        {advanced, QStringLiteral("Advanced playback behavior"),
         QStringLiteral("<p><b>Instant</b> key presses tap every key in Manual Mode. <b>No Doubles</b> never strikes a key still down. <b>Holding the "
                        "note</b> keeps a note's keys down while you hold the trigger. The <b>Key Repeater</b> repeats a held key. "
                        "<b>Keep MIDI Playing</b> plays on to a MIDI output whatever window is in front. Point at any of them to see "
                        "what it does.</p>")},
        {advanced, QStringLiteral("Recording and history"),
         QStringLiteral("<p>The <b>Recorder</b> (a floater, the Control Panel or the command palette) records a whole session (every "
                        "note shhh plays and the keys you play yourself) to keep, or to make into a sheet. <b>Playback History</b> "
                        "keeps every session (what played, how long, how well) and <b>Statistics</b> sums it up.</p>")},
        {advanced, QStringLiteral("Themes, glass and layouts"),
         QStringLiteral("<p><b>Settings › Themes &amp; Appearance</b>: built-in themes (shhh starts with Onyx) and your own. Glass and a background picture are "
                        "in the <b>Theme Editor</b>'s Glass section, and they're part of the theme: like its colors, they're kept when you save it, "
                        "and <b>Live in app</b> shows them on shhh while you edit. Each theme has its own glass, shown as soon as you switch to it, with no restart. <b>Layouts</b> keep how the window and its panels are arranged, to switch between at once.</p>")},
        {advanced, QStringLiteral("Extensions and the Control Panel"),
         QStringLiteral("<p><b>Extensions</b> add to shhh (Settings › Application). The <b>Control Panel</b>, from the round button "
                        "at the top right, is a second way around shhh: what's playing, recording, the floaters, and <b>Go to</b> with "
                        "every page in a row that scrolls sideways.</p>")},
        {advanced, QStringLiteral("Updates"),
         Updater::installs() ? QStringLiteral("<p>shhh asks GitHub for a newer release when it starts, and again every few hours while it runs. When there is "
                                               "one, an <b>Update</b> button shows at the top of the window. It opens the release's notes, and <b>Update now</b> "
                                               "downloads it. You can go on using shhh meanwhile, and a download that is cut off goes on where it stopped.</p>"
                                               "<p>The download comes from shhh's own page on GitHub and is checked against the checksum GitHub gives for it. "
                                               "<b>Restart and install</b> puts it in place and opens shhh again. You can also leave it for the next time shhh "
                                               "starts. Your sheets, settings and themes aren't part of the update and stay as they are.</p><p>If the new version "
                                               "doesn't open, the one you had is put back by itself.</p><p><b>Settings › Application › Updates</b> has a check at any time, "
                                               "and two switches. With <b>Install updates by itself</b>, shhh gets a new version in the background and puts it in place the next time it starts. "
                                               "<b>Check for updates</b> turns the asking off. <b>Skip this version</b> stops the offer until the next release.</p>")
                             : QStringLiteral("<p>shhh asks GitHub for a newer release when it starts, and again every few hours while it runs. When there is "
                                               "one, an <b>Update</b> button shows at the top of the window. It opens the release's notes, and <b>Open the download page</b> "
                                               "shows the release in your browser.</p>"
                                               "<p>Download the zip and unpack it into a new folder. Close shhh and start shhh.exe there. Your sheets, settings and themes are stored in "
                                               "another place, so you have them right away. When everything works, delete the old folder. If shhh starts with Windows, "
                                               "turn <b>Start with Windows</b> off and on once, so that the new one starts.</p>"
                                               "<p>shhh doesn't install new versions by itself at the moment. Antivirus programs distrust programs that replace themselves, "
                                               "and shhh isn't signed yet.</p>"
                                               "<p><b>Settings › Application › Updates</b> has a check at any time, and <b>Check for updates</b> turns the asking off. "
                                               "<b>Skip this version</b> stops the offer until the next release.</p>")},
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
        {QStringLiteral("0.9.3"), QStringLiteral("New versions are downloaded by hand again, so antivirus programs have less reason to distrust shhh"),
         {},
         {QStringLiteral("Update opens the page of the new version in your browser, and you download the zip there. Since 0.8.0 shhh replaced itself, and antivirus programs distrust that in a program that isn't signed yet"),
          QStringLiteral("shhh asks GitHub for a new version every time it starts. Before, up to six hours could pass until it asked again")},
         {QStringLiteral("Install updates by itself is gone from Settings › Application › Updates, because shhh doesn't install new versions anymore")},
         {},
         {QStringLiteral("shhh starts yt-dlp, FFmpeg and the music recognizer of the PDF Transcriber in a simpler way")}},
        {QStringLiteral("0.9.2"), QStringLiteral("Smart Humanization makes a sheet sound as if a person played it, both readers take YouTube links, and the pedal in your files is played"),
         {QStringLiteral("Smart Humanization, a new page under Play, makes a sheet sound as if a person played it. An AI pianist presses the pedal and decides how loud each note is, and small random changes loosen the timing. Each part has its own switch. Everything happens on your PC, and nothing has to be installed"),
          QStringLiteral("The page shows the notes, the velocity and the pedal of the original, of the humanized sheet, or both on top of each other. Click a note to read what changed"),
          QStringLiteral("Basic shows the few settings that matter most, Advanced and Expert show the rest. Switching between them never changes a setting"),
          QStringLiteral("The original stays inside the sheet. Back to the original brings it back exactly, and starting again always begins from it"),
          QStringLiteral("Humanize every sheet, a switch beside Start Humanization, in the Session box and in the compact window, does it by itself as soon as you load a sheet. Pieces a person really played stay as they are, and so does a sheet you set back to its original"),
          QStringLiteral("Humanization, in the Session box under Playing, shows what the loaded sheet has and starts it from there"),
          QStringLiteral("The Audio Reader and the Synthesia Video Reader take YouTube links. Paste one, and shhh downloads the sound of the video, or the video itself, and reads it like a file. No browser opens, and nothing has to be installed"),
          QStringLiteral("Humanization configs keep all settings of Smart Humanization under a name. Save as many as you like, load one from the list, or share one as a file"),
          QStringLiteral("The compact window has Smart Humanization under Play, with the basic settings and your saved configs, and it takes YouTube links under Transcribe")},
         {QStringLiteral("Sustain follows the pedal in the sheet. The pedal in MIDI, MuseScore and MusicXML files and in recordings is kept when you import them, and Pedal mode plays it on your pedal key or on the MIDI output. A sheet without a pedal still gets one from shhh. Import older sheets again to get their pedal"),
          QStringLiteral("Toggle, the sustain mode for games where one press of the pedal key turns sustain on and the next press turns it off, now follows the music just like Pedal. shhh presses the key once each time the pedal goes down or comes up"),
          QStringLiteral("Note Configuration only makes a new profile when you press Save as new profile, beside the ⋯ menu. What you change in a built-in profile stays there until you reset it"),
          QStringLiteral("Export as MIDI writes the pedal and the velocity of every key"),
          QStringLiteral("Install updates by itself is on from the start in a new shhh. You can turn it off in Settings › Application › Updates")},
         {QStringLiteral("The Session floater is easier to read. The dark bars and most of the lines are gone, the name of the sheet is in its title bar, and a wide one puts its settings into two columns"),
          QStringLiteral("Fewer boxes. The profile in Note Configuration has none, and neither does the progress of a download or a reading in the Audio Reader, the Synthesia Video Reader and the PDF Transcriber"),
          QStringLiteral("Note Configuration only says which playback its settings are for when you play in another mode")},
         {QStringLiteral("Backups include your Note Configuration profiles, presets, layouts, the bookmarks and note settings of each sheet, and the favorites in the Sheet Library. Before, they were missing after restoring. Make a new backup to have them in it"),
          QStringLiteral("Restoring a backup on another PC could look for the sheets in a folder that only the old PC had"),
          QStringLiteral("Export as MIDI wrote one velocity for all keys of a chord")},
         {QStringLiteral("The AI pianist runs inside shhh itself and needs about a second for most sheets. Its files are in the humanization folder inside app"),
          QStringLiteral("YouTube links use yt-dlp and FFmpeg, which come with shhh in the youtube folder inside app. When YouTube changes something, shhh can get a newer yt-dlp, from the settings or right where a download failed"),
          QStringLiteral("shhh credits Machine Pianist by ArthurlotLi and MIDI Humanizer by vincerubinetti, whose work this is built on, in About")}},
        {QStringLiteral("0.8.3"), QStringLiteral("Three looks for the Piano Visualizer, a Listening floater that hears more, and a calmer Autoplayer page"),
         {QStringLiteral("The Piano Visualizer comes in three styles. Matching Colors lights up every key in the color of its note, Night has dark keys, glowing notes and a few sparks, and Letters on Notes writes the key to press on every note, so you can read ahead"),
          QStringLiteral("Look, at the top right of the Piano Visualizer, has everything about a style in one box: the notes, the letters, the lights and the keys. Each style keeps its own settings, and Reset to Defaults only resets the one you're on"),
          QStringLiteral("Pause in the Piano Visualizer stops only the picture while your game keeps playing. When nothing is playing, Play plays the sheet just on this piano, and Sound beside it lets you hear it"),
          QStringLiteral("Every Piano floater can have a style of its own, in its ⋯ menu"),
          QStringLiteral("Piano Check, in the Listening floater, decides if only piano notes are written. Switch it off to write other instruments too. You can change it at any time, and it also applies to the notes already heard"),
          QStringLiteral("Load in Autoplayer, in the Listening floater, opens the notes right away without saving them. Save to library is beside it, and you can use both"),
          QStringLiteral("Sustain has a third mode, Toggle, for games where one press of the pedal key turns sustain on and the next press turns it off"),
          QStringLiteral("Large note, in the Autoplayer's Partial view, shows the next note big above the others")},
         {QStringLiteral("The Listening floater writes more of the notes: fast and repeated ones, quiet ones, and those at both ends of the keyboard. It also hears music that is turned down low"),
          QStringLiteral("The Shhh Audio Engine now follows along while the music plays and puts its more exact notes in place. After Stop only the last seconds are left to check, not the whole piece. A processor with AVX2 is needed for that"),
          QStringLiteral("The Audio Reader needs about 40 percent less time with the Shhh Audio Engine, and misses fewer notes than before"),
          QStringLiteral("Keys pressed together in a recording become one chord, even if the fingers weren't down at exactly the same moment. Each key still plays at its own time"),
          QStringLiteral("Detection in the Audio Reader, set higher, also adds notes the Shhh Audio Engine wasn't sure of, and marks them for you to check"),
          QStringLiteral("Reading and listening keep their full speed on battery, also when shhh is in the background"),
          QStringLiteral("Long recordings fit into one sheet more easily. The file of a sheet may be 4 MB now instead of 1 MB"),
          QStringLiteral("When you press early in Manual mode, the notes in the Piano Visualizer glide to their place instead of jumping")},
         {QStringLiteral("The Autoplayer's page is calmer. The name of the sheet and what shhh is doing are at the top, the sheet is in the middle, and the timeline and the buttons stay at the bottom. Most of the boxes around them are gone"),
          QStringLiteral("Partial shows its notes in one centered row, and Full fills the page until you drag it to a height of your own. Each view remembers its own layout, side by side or standard"),
          QStringLiteral("The Piano Visualizer gives its whole page to the piano, with Play, Look and Floater at the top right and only Start and the tempo below"),
          QStringLiteral("Falling notes fade in at the top, and the keys light up in the color of their notes instead of blue"),
          QStringLiteral("The note panel in the Visual Viewer slides open and closed, and its settings have no boxes around them"),
          QStringLiteral("The piano beside the notes has all its settings together in Settings › Visual Viewer › Visual Viewer piano"),
          QStringLiteral("The search field at the top no longer shows Ctrl K. The shortcut still opens it")},
         {QStringLiteral("The Listening floater took fast and repeated piano notes for something else and left them out, sometimes whole passages"),
          QStringLiteral("When Windows handed over the sound a little late, the Listening floater could put a short silence into it"),
          QStringLiteral("A long sheet name in Sheets shows its beginning, not its end")},
         {QStringLiteral("The Piano Visualizer and the Piano floaters draw about a third faster than before, and a paused picture takes no work at all"),
          QStringLiteral("The Shhh Audio Engine rests in between while it listens along, so your PC stays responsive"),
          QStringLiteral("How the last 20 takes of the Listening floater went is kept in listening.json in shhh's data folder, to find out why notes are missing. It holds no sound and no notes")}},
        {QStringLiteral("0.8.0"), QStringLiteral("Updates that install themselves, a Listening floater, MuseScore scores, and a cleaner look"),
         {QStringLiteral("shhh updates itself. When a new release is out, an Update button shows at the top of the window. One click downloads it, checks it against the checksum GitHub gives for it and unpacks it. It's installed when shhh restarts, and shhh opens again as you left it"),
          QStringLiteral("An update can always be taken back. The files of the version you had are kept until the new one has opened. If it doesn't start, or the PC goes off in the middle, shhh puts them back by itself"),
          QStringLiteral("Install updates by itself, in Settings › Updates and off by default, gets a new release in the background and installs it the next time shhh starts"),
          QStringLiteral("The Listening floater hears the piano music this PC plays and writes it down as a sheet while it plays, about a second behind. Use it over a video, a player or a game. Speech, singing, drums and other instruments are left out, and the sound never leaves your PC"),
          QStringLiteral("After you stop listening, the Shhh Audio Engine goes over the same sound once more and puts its more exact notes in place. You can wait for it, skip it or save right away"),
          QStringLiteral("Listen to this PC, in the Audio Reader, starts, pauses and saves the Listening floater from the page"),
          QStringLiteral("LibreScore, a new page under Transcribe, turns MuseScore files (.mscz and .mscx, from MuseScore 2, 3 and 4) and MusicXML into sheets. See the notes and hear them before you save, choose the instruments, and have repeats written out in the order they're played. Ornaments, swing, arpeggios, dynamics and tempo changes play as they do in MuseScore"),
          QStringLiteral("Import a MuseScore link: paste it into LibreScore, and shhh reads the score for you. It asks before it opens a browser, then shows the notes in the same preview as your own files, and nothing is saved until you choose to. A score you already saved is found again without a new download"),
          QStringLiteral("MuseScore scores, a new tab in the Sheet Library, searches more than 3,000 openly licensed scores by title, composer or work, also without a connection. Click one to look at it, listen to it and make a sheet of it without leaving the page"),
          QStringLiteral("Search musescore.com opens your search there in your own browser. When you save a score, shhh notices it in your Downloads folder and offers to convert it"),
          QStringLiteral("The Autoplayer's Full view can be made taller or shorter. Drag its lower edge, or double-click the edge for the usual height. The height is kept, and layouts keep it too")},
         {QStringLiteral("The compact window never takes the keyboard from your game. Change a setting, open a menu or switch tabs, and the next key you press still goes to the game"),
          QStringLiteral("Start and Resume give the focus back to the window you were in last, even with other windows in between"),
          QStringLiteral("Sustain really holds your game's pedal key down for as long as the music needs it, and presses it again when you come back to the game after switching windows"),
          QStringLiteral("Sustain has two modes, Pedal and Always. Hold is gone, since Pedal now does its job better, and settings that used it use Pedal"),
          QStringLiteral("The pedal key in Session › Sound is a small key you click to change, and it lights up while it's held"),
          QStringLiteral("Settings has a group for updates, and the tray menu and the command palette show when one is waiting"),
          QStringLiteral("The folder you download has only shhh.exe and a folder named app in it, with everything shhh needs inside. Keep the two together")},
         {QStringLiteral("Onyx is the default theme. A theme you chose stays as it is"),
          QStringLiteral("Pages, cards and lists have a clearer look: title strips on boxes, crisper corners on what holds things and softer ones on what you press, and notes drawn like the keys they are"),
          QStringLiteral("The Visual Viewer is one workspace now, with the tools and search on top, the whole sheet as a waveform, the notes below it and playback at the bottom. Notes to come are solid, played ones are outlines and selected ones are blue"),
          QStringLiteral("The Visual Viewer floater has its earlier design back"),
          QStringLiteral("Note Configuration has icons that show what each setting does"),
          QStringLiteral("Right-click menus and the tray menu are smaller, with less empty space"),
          QStringLiteral("Tooltips are smaller"),
          QStringLiteral("The Autoplayer shows how long a sheet takes, without counting its notes and keys"),
          QStringLiteral("All of shhh's texts were gone over and read more plainly")},
         {QStringLiteral("Tooltips show beside what they belong to. Some used to open far away from it, near the middle of the window, most of all long ones and those of floaters"),
          QStringLiteral("A tooltip goes away at once when its window moves"),
          QStringLiteral("The pedal key works when it's an arrow key, Right Ctrl or another key from the extended part of the keyboard"),
          QStringLiteral("Restarting after restoring a backup no longer finds shhh still running")},
         {QStringLiteral("shhh asks GitHub for a new release at most every six hours, and GitHub only answers in full when something changed"),
          QStringLiteral("An interrupted download goes on where it stopped, also after shhh was closed"),
          QStringLiteral("Nothing that was downloaded is opened before its size and checksum match what GitHub gives for it, and every file in it is checked again before it's put in place"),
          QStringLiteral("Only files that changed are replaced during an update. Files of your own in shhh's folder are never touched")}},
        {QStringLiteral("0.7.2"), QStringLiteral("A switch for velocity, floaters that open smoothly, and controls that are easier to see and use"),
         {QStringLiteral("Velocity has a switch, in the Session box and in Note Configuration, on by default. Off, every note plays equally hard, and your velocity settings are kept for when you turn it back on"),
          QStringLiteral("Floaters open smoothly: each one fades in and rises into place. Reduce motion, in Settings › Themes & Appearance, turns this off"),
          QStringLiteral("Screen readers can read and use shhh's own controls: switches, tabs, sliders, dropdowns and buttons say their name, their value and whether they're on")},
         {QStringLiteral("The compact window always stays under your floaters, whatever you click, pin or open last"),
          QStringLiteral("Moving through shhh with Tab shows a clear ring around the control you're on, in every theme"),
          QStringLiteral("The Theme Editor's readability check covers buttons and the success, warning, error and info colors too, and can fix them"),
          QStringLiteral("The compact window shows Off beside Velocity while it's turned off")},
         {QStringLiteral("The Session box has its icons back beside each heading"),
          QStringLiteral("Float and Focus in the Autoplayer always show their names, in a narrow window too"),
          QStringLiteral("Buttons, dropdowns, menus, switches, checkboxes, text boxes and cards have cleaner edges and spacing, in the same dark look"),
          QStringLiteral("The Start button is flat like the other buttons, with no shading or shine, unless your theme uses glass"),
          QStringLiteral("Ranges read as words, like 25 to 400%")},
         {QStringLiteral("Success, warning and error text in the White theme is no longer too pale to read"),
          QStringLiteral("Switches that are off no longer fade into the background in the White theme")},
         {QStringLiteral("A floater closed or moved while it's still opening keeps its right place and opacity the next time")}},
        {QStringLiteral("0.7.0"), QStringLiteral("A compact window, sustain modes, velocity curve presets and Visual Viewer floaters"),
         {QStringLiteral("Compact window: a small shhh in a window of its own, with five tabs: Play, Library, Config, Transcribe and Settings. Switch from the top bar, the Control Panel, the tray, the command palette or Ctrl+Shift+M, and back again without stopping what's playing"),
          QStringLiteral("Play, in the compact window, has Import MIDI and the Viewer and Session floaters on top, then a sheet picker, the sheet and its notes, the playback controls, the mode and speed. A Playback box has Sustain, No Doubles, 88 Keys, Transpose, Octave and Smart Transpose, and a MIDI box has the tracks, the velocity modes and the devices with the MIDI to QWERTY bridge"),
          QStringLiteral("Library, in the compact window, is the whole Sheet Library: search, favorites, genres, sorting and MIDI only. Click a sheet to load it and go to Play"),
          QStringLiteral("Config, in the compact window, is Note Configuration for the mode you play in: it shows the Automatic, Manual or Natural settings by itself, with Configuration (Configured or Original) and the profile on top and a box for each group of settings"),
          QStringLiteral("Transcribe, in the compact window, reads a recording and writes the sheet in front of you while it listens. When it's done, listen to the notes, press Load to play the sheet, or save it as a sheet or a MIDI file"),
          QStringLiteral("Settings, in the compact window, has the playback hotkeys, System-wide, the target window and Auto Resume"),
          QStringLiteral("Exported themes take their glass with them, background picture included, and importing one brings it back"),
          QStringLiteral("The Sheet Library is ready when shhh opens: the first start reads the community's boards, with the progress on the splash, and later starts use what was saved. Without a connection shhh opens anyway"),
          QStringLiteral("Sustain modes in Session › Sound › Sustain: Pedal presses your game's pedal key with the music, Hold keeps the notes down until the pedal lifts, and Always holds the pedal key for the whole sheet"),
          QStringLiteral("The pedal key is Space by default and can be any key your sheets don't use. Inverted holds it while the pedal is up, for games that sustain unless the key is down"),
          QStringLiteral("Velocity curve presets: Linear, Log, Exp and S-curve, as a starting point you can still drag, in the curve editor and in Note Configuration"),
          QStringLiteral("Smooth for the velocity curve softens sudden jumps between points, in the picture and in what plays"),
          QStringLiteral("The Visual Viewer is a floater like the others: open as many as you like from the Control Panel, each with its own layout, place and size, and close them one by one or all together"),
          QStringLiteral("Glass belongs to each theme: changing it in the Theme Editor is part of the theme, kept with Save, dropped with Discard and shown across shhh with Live in app"),
          QStringLiteral("The window resizes freely, down to 520 × 400")},
         {QStringLiteral("Sustain lifts the pedal for a moment at each chord so chords don't blur, and lets go after the cutoff of silence"),
          QStringLiteral("Nothing is left held: the pedal key and held notes come up when playing pauses, stops, ends, fails or another sheet loads"),
          QStringLiteral("Sustain works in Automatic and Manual Mode, for written sheets and imported MIDI alike. Always applies in Natural Mode too"),
          QStringLiteral("With a MIDI output connected, the sustain modes play on the output and no key is pressed"),
          QStringLiteral("The sustain mode, Inverted and the pedal key are saved with presets and configurations, and Session › Sound tells you when the pedal key can't work"),
          QStringLiteral("Visual Viewer floaters show the sheet's name in their title bar, and their ⋯ menu has the layouts, Lock position, Let clicks pass through and Open the full Visual Viewer"),
          QStringLiteral("Your floating viewer settings move to the new Visual Viewer floaters on their own"),
          QStringLiteral("Muted text is easier to read in every built-in theme, and the Theme Editor warns when a theme's muted text is hard to read and can fix it"),
          QStringLiteral("A Visual Viewer floater opens at the size of its layout, so an Expanded one shows its notes right away"),
          QStringLiteral("Pressing Start in the compact window gives the focus back to the window under it, so playing begins in your game right away, and the player's buttons never take the focus from it"),
          QStringLiteral("Original plays the sheet exactly as it's written, with none of your Note Configuration settings, so the difference between Configured and Original is easy to hear"),
          QStringLiteral("The compact window's height is yours: drag its bottom edge, or double-click it for the usual height"),
          QStringLiteral("The compact window is pinned on top each time you open it, and the full window keeps its own pin setting"),
          QStringLiteral("In the compact window, notices show as desktop notifications only, once each"),
          QStringLiteral("The compact window's tabs use the same settings, sheets, readings and MIDI devices as the full window, so a change in one shows in the other, and switching tabs never stops playback, a reading or a MIDI device")},
         {QStringLiteral("In a narrow window the sidebar slides over the page, with no border and a short fade, and closes when you pick a page or click beside it"),
          QStringLiteral("In narrow windows, buttons, tabs and dropdowns wrap or shorten, side by side sections stack, and the search box shrinks to an icon"),
          QStringLiteral("The Dashboard shows the loaded sheet, and its quick actions no longer repeat the sidebar"),
          QStringLiteral("Statistics is one card, with three large figures and a short list"),
          QStringLiteral("Note Configuration's tabs are no longer cut off, and one notice shows at a time"),
          QStringLiteral("The Sheet Library and the MIDI Importer have their own icons, and fewer icons sit in boxes"),
          QStringLiteral("Sustain moved from Session › MIDI to Session › Sound, since it works with keys too"),
          QStringLiteral("The Session box is redesigned: each section is a quiet box with a heading, each feature has a short description under its name, with a faint line between them, and each tab has its own tooltip"),
          QStringLiteral("Sustain in the Session box has its mode beside the switch, then the pedal key, Inverted and Cutoff on their own lines, shown while it's on"),
          QStringLiteral("Partial, Full, Float and Focus sit at the right of the Autoplayer's box, with Automatic, Manual and Natural at the left, all on one line in a narrow window too"),
          QStringLiteral("Start has no play icon, and the keys beside it are plain, flat boxes"),
          QStringLiteral("Humanization comes first in Note Configuration's Automatic and Manual tabs, and in Config"),
          QStringLiteral("Settings › Visual Viewer floater replaces Piano sheet viewer: opacity, always on top and where it opens are in each floater's ⋯ menu, like the other floaters"),
          QStringLiteral("The command palette's glass command is Edit glass, and opens the Theme Editor's Glass section"),
          QStringLiteral("The compact window has rounded corners and a title bar like a floater's, with the shhh logo, Keep on top, Full window, Minimize and Close"),
          QStringLiteral("The compact window shows your theme's background picture whole, fitted to its size, and its notes are plain and centered"),
          QStringLiteral("The compact window has simpler sliders, lists and buttons, a short description under each setting, and a scroll bar that lies over the page and never narrows it"),
          QStringLiteral("Menus have a fixed width: a long item is shortened with … and shows in full when you point at it"),
          QStringLiteral("The Recorder floater has a new look in your theme's accent color, with no red: a filled button and a dot while recording, an outline and two bars when paused, and a larger timer"),
          QStringLiteral("Save sheet in the Recorder floater is a filled button in the same style, beside the recording's name"),
          QStringLiteral("New users see About shhh the first time, in place of the Get Started tour")},
         {QStringLiteral("Two messages that showed garbled characters read properly again"),
          QStringLiteral("The MIDI Importer's list of imports no longer runs off the side of a narrow window"),
          QStringLiteral("Glass no longer saves the moment you touch it, so trying a look out can't change your theme by accident")},
         {QStringLiteral("Switching between the compact and full window keeps the session, the sheet, the position and every setting as they were"),
          QStringLiteral("Visual Viewer floaters come back where you left them when Restore session is on, like the other floaters")}},
        {QStringLiteral("0.6.5"), QStringLiteral("Sliders, clear buttons, the Sheet Library floater and smooth dense sheets"),
         {QStringLiteral("The Sheet Library as a floater over your game: search it, star sheets and click one to play it"),
          QStringLiteral("MIDI Only, at the top of the Sheet Library and My sheets floaters, lists only the sheets that come from a MIDI file"),
          QStringLiteral("Click a MIDI sheet in the Sheet Library floater and it is imported and loaded into the Autoplayer right there, without opening shhh's window"),
          QStringLiteral("The Sheet Library's preview shows a MIDI sheet's notes, to scroll and zoom, before you import it"),
          QStringLiteral("Speed, the sustain cutoff and the velocity settings have a slider beside their number"),
          QStringLiteral("Don't ask again when shhh asks before it stops one sheet to load another. Settings › General › Confirm before switching sheets turns the question back on"),
          QStringLiteral("Clear for Recently imported in Collections, Recently loaded in the Sheet Library and Imported here in the MIDI Importer: the list empties, the sheets stay"),
          QStringLiteral("Clear for the PDF Transcriber's transcriptions, the Audio Reader's recordings read and the Synthesia Video Reader's videos read, asked first")},
         {QStringLiteral("The pause key (\\ by default) pauses and resumes with a MIDI output connected, whatever window is in front"),
          QStringLiteral("The Control Panel's Go to has every page in one row that scrolls sideways, in the sidebar's order, and lights the one that's open"),
          QStringLiteral("The PDF Transcriber takes as long as a page needs, and says why when a page can't be read"),
          QStringLiteral("Keep playing when it isn't in front is gone: with Target window, playback pauses while your game isn't in front, and Auto Resume goes on when it's back")},
         {QStringLiteral("Session › Playing: 88 Keys is here now, and Key presses is the last of the Keys, shown in Manual Mode, where it applies"),
          QStringLiteral("Collections: the list of collections and the sheets beside it keep one height and scroll, so a long list no longer stretches the page"),
          QStringLiteral("The Autoplayer: the Start / Stop and Pause / Trigger keys beside the Playing / Stopped mark, and Edit sheet, favorite and Copy at the far right"),
          QStringLiteral("The Sheet Library's formats are Any format, QWERTY and MIDI"),
          QStringLiteral("The Sheet Library's preview no longer has Open picture and Read with PDF Transcriber")},
         {QStringLiteral("The scheduling timer stays beside its checkbox"),
          QStringLiteral("Float and Focus stay on their line in Natural Mode"),
          QStringLiteral("The PDF Transcriber no longer gives up on a page that takes more than two minutes to read (“No music could be read from these pages”)")},
         {QStringLiteral("Long, dense and fast sheets play without lag: the Piano Visualizer, the Visual Viewer and the sheet views keep up, and the sheet's length no longer matters"),
          QStringLiteral("The MIDI output keeps its timing on complex sheets, and connecting a device while a sheet plays doesn't hold it up")}},
        {QStringLiteral("0.6.0"), QStringLiteral("MIDI, the Sheet Library, a Session box floater and a Help window"),
         {QStringLiteral("MIDI devices: a MIDI input and a MIDI output, chosen, connected and disconnected apart, with their status. A device that's unplugged is let go of and taken back when it returns"),
          QStringLiteral("MIDI output: while one is connected, the notes go only there and no keys are pressed, for a game or app that reads MIDI. With none connected, keys are pressed as usual"),
          QStringLiteral("Bridge MIDI to QWERTY: your MIDI keyboard presses the QWERTY keys of its notes (C2 to C7) in your game, chords and releases included, without starting the Autoplayer. Natural Mode follows it as your playing"),
          QStringLiteral("Keep MIDI Playing: with a MIDI output connected, playback goes on whatever window is in front"),
          QStringLiteral("Smart Transpose (Session › Sound › Pitch, off by default): notes past the keyboard move by whole octaves into range, in what you see and in what plays, keys and MIDI alike. The sheet itself doesn't change"),
          QStringLiteral("Octave marks: a note that sounds in another octave than its key has a small raised mark beside it, +1 or (−1), in every sheet viewer and the Visual Viewer"),
          QStringLiteral("Virtual MIDI outputs: a MIDI device of shhh's own, under your name, for other apps to choose (needs loopMIDI's driver, which you install yourself)"),
          QStringLiteral("MIDI velocity: From the sheet, Constant, Randomized, Dynamic, your own curve, and Playing speed (faster is louder)"),
          QStringLiteral("Velocity for selected notes in the Visual Viewer: one value, or a curve across them. Every velocity setting is in Note Configuration too"),
          QStringLiteral("Simulate Sustain on the MIDI output, with a cutoff, no key to hold"),
          QStringLiteral("88 Keys: MIDI sheets play at their own pitch on the MIDI output, for every sheet from the Session box, or for one sheet in Sheets › Details, saved with it"),
          QStringLiteral("How many keys to import (49, 61, 76 or 88) in the MIDI Importer, PDF Transcriber, Audio Reader and Synthesia Video Reader"),
          QStringLiteral("MIDI tracks of an imported sheet, each checked or unchecked without importing it again"),
          QStringLiteral("F1 starts and stops the Autoplayer from any window, never starting a second session (Settings › Keyboard Shortcuts changes it)"),
          QStringLiteral("No Doubles: a key still down isn't struck again"),
          QStringLiteral("The Session box as a floater over your game, kept in sync with the Autoplayer's both ways"),
          QStringLiteral("The Sheet Library reads the community's public Trello boards: thousands of sheets to search, browse by category or board, preview, star and play, kept on your PC to use offline, and checked for new ones daily"),
          QStringLiteral("Add source: add a public Trello board to the Sheet Library by its link, checked first. Boards you add can be removed"),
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
         {QStringLiteral("The Session box in bordered groups: Playing, Sound, MIDI, Sheet and Target, with presets below the queue"),
          QStringLiteral("Playing: keys first, then Note Configuration, and the playback profile at the bottom"),
          QStringLiteral("The MIDI tab has no output modes and no Advanced MIDI: devices, playback, sustain and tracks, evenly spaced"),
          QStringLiteral("The Autoplayer: Resume at note beside Set end, Partial and Full beside the mode, Edit sheet beside Copy, and a compact key box with Start / Stop and the trigger"),
          QStringLiteral("The Sheet Library: tabs across the whole width, category tabs with their counts, Add source in place of Add pack, and no more shhh Essentials or summary box"),
          QStringLiteral("The Sheet Library's preview: other boards and versions as small square buttons in a row that scrolls sideways, the one shown outlined. The preview stays within the screen and scrolls as one"),
          QStringLiteral("The MIDI Importer: tracks and preview side by side, options compact below, sized to fit the screen"),
          QStringLiteral("Octave marks are raised beside their notes, with no box around them"),
          QStringLiteral("Glass and the background picture are set in the Theme Editor"),
          QStringLiteral("The Session box's Timing is called Note Configuration, like the page it belongs to"),
          QStringLiteral("Transcribe is called Load in the Audio Reader, the PDF Transcriber and the Synthesia Video Reader")},
         {QStringLiteral("Glass no longer stays on after switching to another theme. Switching back turns it on again, with no restart"),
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
