# Smart Humanization

**Smart Humanization** makes a sheet sound as if a person played it. An AI pianist presses the pedal and decides how loud each note is, and small random changes loosen the timing. The notes themselves stay the same.

Everything happens on your PC. There is nothing to install, and no sheet is sent anywhere.

![The Smart Humanization page: the notes, the velocity and the pedal of a sheet on the left, the settings on the right](../screenshots/smart-humanization.webp)

## Humanize a sheet

1. Load a sheet, for example on the Autoplayer page or in the Sheet Library.
2. Open **Smart Humanization** in the sidebar.
3. Press **Start Humanization**.

Playing stops when you start, and the Autoplayer waits until the sheet is ready. That takes about a second for most sheets. The bar beside the button shows what shhh is doing. **Stop** ends it, and the sheet stays as it was.

Then the sheet is replaced by the humanized one, and that is what plays from now on. The same button is in the Session box and its floater, under **Playing › Humanization**.

**Back to the original** brings the sheet back exactly as it was. The original is kept inside the sheet, so this also works days later, and pressing Start Humanization again always begins from the original. Nothing is humanized twice.

## Humanize every sheet

Turn on **Humanize every sheet**, at the right end of the row with Start Humanization, and shhh humanizes each sheet as soon as you load it. It's off by default. The same switch is in the Session box under **Playing › Humanization** and in the [compact window](compact-mode.md) under **Play**.

- If you press Start in the Autoplayer while shhh is still working on the sheet, playing begins as soon as it's ready. The [queue](playback.md#queue-schedule-and-presets) waits for it too.
- A piece that a person really played stays as it is, for example a recording or a MIDI file from a digital piano. Its timing, pedal and loudness are already human. You can still press Start Humanization for it.
- **Back to the original** still works. shhh remembers it, and that sheet stays original until you press Start Humanization again.
- A sheet that is already humanized isn't changed. After you change a setting, press **Start Humanization** to use it for the loaded sheet.
- Turning the switch off doesn't change the sheets that are already humanized.

## The three parts

Every part has its own switch. A part that is off leaves the sheet as it is.

| Part | What it does | Where you hear it |
| --- | --- | --- |
| **Pedal** | The AI presses and lifts the pedal | In your game and on a MIDI output, with **Sustain** on |
| **Velocity** | The AI decides how loud each note is | On a MIDI output |
| **MIDI Randomization** | Small random changes in the timing | Everywhere |

**The pedal needs Sustain.** It is in Session › Sound, off by default, and has to be on **Pedal** or **Toggle**. The page tells you when it's off and has a button to turn it on. [More about sustain](playback.md#holding-notes-and-sustain).

**Velocity is only heard on a [MIDI output](midi.md).** Key presses are always equally loud. The Velocity setting in Session › MIDI has to be on **From the sheet**, which it is unless you changed it. The other velocity modes still replace the velocity in the sheet, as before.

**The timing needs Original.** With Note Configuration set to Configured and *Follow MIDI timing* off, shhh uses your own pace instead. The page tells you then, too.

## Settings

**Basic**, **Advanced** and **Expert** at the top decide how many settings you see. Switching between them never changes one, and Basic tells you when hidden settings aren't at their default. A double-click on a slider goes back to its default, and **Reset to Defaults** at the end resets everything. You can undo that once.

### Configs

A config keeps all of these settings under a name.

- **Save** makes a config of what is set now. With one of your own chosen, it saves your changes in it.
- The list loads a config. **Default** is how shhh comes. After a change the list says *changed*, and choosing the config again brings its settings back.
- The ⋯ menu saves a config under a new name, renames or deletes it, and exports it as a file for someone else to import.

Your configs are also in the Session box under **Playing › Humanization** and in the [compact window](compact-mode.md) under **Play**.

### Pedal

| Setting | Level | What it does |
| --- | --- | --- |
| **Amount of pedal** | Basic | 100% is what the AI plays by itself. Less keeps the places it's most sure about, more holds the pedal longer |
| **Earlier or later** | Advanced | Moves every press and lift |
| **Shortest change** | Advanced | Leaves out presses and lifts shorter than this |
| **When it presses** | Expert | Where the AI is surer than usual in this sheet, or only where it's really sure |
| **Steadiness** | Expert | The pedal stays as it is until the AI is clearly sure of a change |

### Velocity

| Setting | Level | What it does |
| --- | --- | --- |
| **Strength** | Basic | From the velocity in the sheet (0%) to the AI's own (100%) |
| **Contrast** | Advanced | How far soft and loud notes are apart |
| **Loudness** | Advanced | Everything softer or louder |
| **Smoothness** | Advanced | Fewer jumps between notes that follow each other |
| **Even chords** | Advanced | All keys of a chord equally loud |
| **Softest note**, **Loudest note** | Expert | The range the notes stay in, from 1 to 127 |

### MIDI Randomization

| Setting | Level | What it does |
| --- | --- | --- |
| **Drift** | Basic | The music slowly runs ahead and falls behind |
| **Starts** | Basic | Every note starts a little early or late |
| **Durations** | Basic | Every note lasts a little shorter or longer |
| **Time between turns** | Advanced | How quickly the drift changes its direction |
| **Earlier or later**, **Shorter or longer**, **Length** | Advanced | The same change for every note |
| **Seed** | Expert | Another number gives other random values |
| **Spread** | Expert | Whether large changes are common or rare |
| **Gap to the next note**, **Legato**, **Same key only** | Expert | How close a note comes to the one after it |

The round arrow beside the title gives you other random values the next time you press Start Humanization.

**AI pianist**, at the end of Expert, has three versions of the AI. Model 6 is the usual one. Model 7 is larger and takes three to four times as long.

## See what changed

The picture shows the notes, the velocity and the pedal of the loaded sheet. After humanizing you can switch between **Original**, **Humanized** and **Compare**, which draws the original as an outline over the humanized notes.

- Click a note to see when it starts, how long it lasts, its velocity, the pedal, and what changed.
- Turn the mouse wheel to move through the sheet, or drag. With `Ctrl` it zooms.
- The button at the right shows the whole sheet, and once more goes back to a closer look.
- `←` and `→` go from note to note, `Esc` closes the details.

## Good to know

- The same sheet with the same settings always gives the same result.
- Every sheet works. One you typed or pasted has no timing of its own, so shhh starts from the pace you hear: the even one of Original, or yours from Note Configuration with Configured.
- The AI reads the sheet first and the random timing comes after it. The pedal then moves along with the notes, so it still fits them.
- Editing notes in the Visual Viewer or on the Autoplayer page keeps the humanization, and the original changes with it. Rewriting the text of the sheet on the Sheets page drops both, as it does with the timing of a MIDI file.
- **Export as MIDI** writes the humanized timing, velocity and pedal.
- *Humanization* in [Note Configuration](note-configuration.md#humanization) is something else: missed notes, hesitations and other slips on purpose, while a sheet plays. You can use both.

The pedal and the velocity come from [Machine Pianist](https://github.com/ArthurlotLi/machine_pianist) by ArthurlotLi, trained on the MAESTRO dataset. The random timing comes from [MIDI Humanizer](https://github.com/vincerubinetti/midi-humanizer) by vincerubinetti. Both are used with their authors' permission.
