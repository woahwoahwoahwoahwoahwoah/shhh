# Note Configuration

**Note Configuration** sets how a sheet is played: the pauses between notes, how a chord spreads, how much varies from note to note, and what happens when a passage gets hard.

There is a tab for each mode. **Automatic** decides when every note starts. **Manual** shapes what happens after your key press. **Natural** holds the rules for playing along.

Your settings only count while playback is set to **Configured** (Session › Playing). With **Original**, the sheet plays exactly as written.

![The Note Configuration page with its tabs for Manual, Automatic and Natural](../screenshots/note-configuration.webp)

## Profiles

A profile holds all settings of a mode. The built-in ones are starting points. What you change in one of them stays there until you choose **Reset to its defaults** in the ⋯ menu, and the word *Changed* beside its name tells you so.

**Save as new profile**, beside the ⋯ menu, keeps your settings as a profile of their own. The built-in one goes back to how it was. Changes to your own profiles are saved in them as you make them.

| Mode | Built-in profiles |
| --- | --- |
| Automatic | Default Automatic, Precision Timing, Custom Delays, Randomized Timing, Experimental |
| Manual | Default Manual, Custom Brackets, Precision Manual, Advanced Sequence |

The ⋯ menu also renames, exports, imports and deletes profiles.

**Basic**, **Advanced** and **Expert** at the top of the page show more or fewer settings. What is hidden keeps working, and Basic tells you how many hidden settings are in effect.

Every setting has a slider for a feel of it and a field for an exact number. A double-click on the slider goes back to the default. The ⓘ beside a name says what lower and higher values do.

## Automatic

| Panel | What you set there |
| --- | --- |
| **Humanization** | Slips on purpose, see [below](#humanization) |
| **Pace** | The time between notes of a text sheet, the speed, and whether MIDI sheets follow their own rhythm |
| **Rests in the sheet** | How long a dash, a line break or a bar line pauses |
| **Note length** | As written, a fixed length, the playback profile's hold, or until the next note |
| **Timing variation** | Random differences between gaps, and how much of them is used |
| **Limits** | The shortest and longest gap allowed |
| **Chords, runs and sequences** | How chords and runs spread, and extra time before them |
| **Timing curve** | A speed that changes through the sheet, such as slowing down towards the end |
| **Rules** | Changes that apply only where a condition is met |
| **Sections** | Another profile for a part of the sheet, for example a calmer intro |
| **Repeated phrases** | The same timing each time a phrase comes back |
| **Velocity** | How hard notes play on a MIDI output, see [MIDI](midi.md#velocity) |

Beside the settings you see the first notes as written and as they will play, with the total time of the sheet.

## Manual

You set the pace yourself, so Manual is about what happens inside one press: a delay after the press, the spread of a chord, the spacing of a run, and how long a note is held.

## Natural

| Setting | What it does |
| --- | --- |
| **Keys pressed together** | How close together keys must be to count as one chord (60 ms) |
| **Wrong notes** | Wait for the right note, or mark it and move on |
| **Either case counts** | `e` and `E` count as the same note |
| **Force correct case** | A key in the wrong case is held back, and the sheet's own key plays |
| **Both cases in a chord** | In a chord such as `[oO]`, pressing one plays both |
| **Ignore wrong notes** | A wrong key never reaches the game and doesn't count |
| **Keep up when you play ahead** | Playing one of the next notes moves your place there |

**Note Assist** puts wrong keys right. **Always play the right note** is on by default and replaces every wrong key, however far off. Turn it off to decide yourself how close an attempt must be (**Strength**, **Tolerance**), whether single notes, chords or both are helped, and how much of a missing chord is added (**Intensity**).

A key that will be put right is held back until your attempt is judged. The game gets the right key once and never your wrong one as well.

## Humanization

Humanization makes mistakes on purpose. It is off by default, and Automatic and Manual have their own settings.

- A note is **missed** now and then, or a key next to it is hit.
- A **hesitation** comes before a note.
- The **tempo drifts** slowly (Automatic only).
- A key is **struck twice** by accident.
- **Harder passages miss more** raises the chance where many notes come quickly.

The same variation always gives the same slips, so a preview shows you what you get. The Visual Viewer marks each slip on its note.

## Delay patterns

Wherever a delay can vary, you can type a pattern of milliseconds instead of one number. Separate the values with a semicolon.

| Pattern | Means |
| --- | --- |
| `80` | Always 80 |
| `40;60;80` | 40, then 60, then 80, then 40 again |
| `30-50` | A value between 30 and 50 each time |
| `100*2;50` | 100, 100, 50, and again |

A mistake is shown with its place, and nothing changes until the pattern is right.

In Manual (Expert), the **bracket configuration** writes three patterns in one line that looks like a sheet: `<press delay> [chord spread] {run spacing}`, for example `<0-12> [6;10] {90;110}`.

## Rules

A rule has a condition and a change.

- **When** the note is a chord, a run or a single note, comes after a bar line or a dash, starts a line, repeats the note before, is every third or fourth note, lies above or below a pitch, or is the first one.
- **Then** add to, scale or set its gap, its press delay or its spread.

Rules apply from top to bottom.

## Settings of a single note

You can also time notes one by one. Select them in the [Visual Viewer](visual-viewer.md) and give them a delay, a length, a speed, a velocity or a number of strikes. A note's own settings come after the profile's, and they never change the profile.
