# Notation

Virtual piano sheets are plain text. Each character is a key on your computer keyboard, and each key is a note. This is the same notation that Roblox pianos and most virtual piano sites use.

## The keys

There are 61 of them, from C2 to C7:

```text
1!2@34$5%6^78*9(0qQwWeErtTyYuiIoOpPasSdDfgGhHjJklLzZxcCvVbBnm
```

Numbers and lowercase letters are the white keys. Black keys are the same keys with Shift: `!` is the black key above `1`, and `Q` is the one above `q`.

| Key | Note | Key | Note |
| --- | --- | --- | --- |
| `1` | C2 | `s` | C5 |
| `8` | C3 | `l` | C6 |
| `t` | C4, middle C | `m` | C7 |

**Help › Piano key map** shows every key on a piano.

## Chords, runs and pauses

| You write | It means |
| --- | --- |
| `t y u` | Three notes, one after another. Spaces make no difference |
| `[tuo]` | A chord. All keys go down together |
| `{tuo}` | A run. The notes follow each other quickly, after one press in Manual |
| `{t[yi]o}` | A run can hold chords |
| `-` `--` | A pause. More dashes make a longer one |
| `\|` | A bar line. It only pauses if you give it a length |

How long a dash or a bar line pauses is set in [Note Configuration](note-configuration.md). A new line adds no pause unless you want it to.

## Example

The beginning of *Für Elise*:

```text
f D f D f a d s
[6p] 0 e t u p | [3a] 0 W u O a | [6s] 0 e
```

The first line is the melody alone. In the second, `[6p]` is a chord of a bass note and a melody note, and the bar lines only help you read along.

## Comments and mistakes

A line that starts with `#` is skipped, so you can use it for a title or a note to yourself.

A bracket that doesn't close is underlined in red, and pointing at it says what is wrong. Characters that aren't part of the notation can't be typed in the editors. When you paste text that has some, shhh removes them and tells you how many.

## Colors

Notes are drawn in the color of your theme's text. Chords and runs have two shades of green, dashes are red and bar lines are purple. You can change them in Settings › Themes & Appearance.

## Notes beyond the keyboard

Music from a MIDI file or a recording can have notes that a game's 61 keys don't reach. shhh moves them by whole octaves onto the keyboard and marks them: a small **+1** means the note sounds an octave higher than its key, **(−1)** an octave lower. With a MIDI output and **88 Keys** on, they play where they belong.
