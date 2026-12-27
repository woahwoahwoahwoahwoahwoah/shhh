# Sheets and the editor

**Sheets** is your own library. Everything you add, import, transcribe or write lands here and is stored on your PC.

![The Sheets page: your library on the left, and the open sheet on the right](../screenshots/sheets.webp)

## Adding sheets

- **New sheet** (`Ctrl+N`) starts an empty one.
- **Import** (`Ctrl+O`) takes `.txt`, shhh's own `.json` and MIDI files, several at once. You can also drop them on the page.
- **Text from a website** can be dropped on the page or pasted. shhh finds the notation in it and leaves out ordinary sentences and links.
- **Play** in the [Sheet Library](sheet-library.md) and **Load** on the [Transcribe](transcription.md) pages add sheets as well.

An import never replaces a sheet you have. If the name is taken, the new one gets a number.

## Finding and sorting

Search looks at titles, authors and tags. Filter by favorites, by recently modified or imported, or by a collection. Sort by name, date or an order of your own, and switch between a list and a grid.

**Collections** group sheets, for example for practice or for one composer. A sheet can be in as many as you like, and nothing is copied. **Favorites** and **Recently imported** fill themselves.

## The editor

Open a sheet and press **Edit**. There are three views of the same sheet, and you can change between them at any time.

| View | Good for |
| --- | --- |
| **Visual** | Notes on a timeline. Drag them in time and pitch, change lengths, make chords |
| **Text** | The plain notation, in colors. Type as in any text editor |
| **Interactive text** | The same text, but notes can be dragged and right-clicked |

All three share one undo history. `Ctrl+Z` takes back up to 200 steps.

**Transpose sheet** moves every note of the sheet itself. This is different from Transpose in the Autoplayer, which only changes what is played.

## Saving

**Auto-save** is on by default and stores your changes a moment after you stop typing. **Cancel** still takes the sheet back to how it was when you pressed Edit. If you turn Auto-save off in Settings › Sheet Editing, **Save** keeps your changes.

**Save as…** makes a new sheet from your edits and leaves the first one alone.

Every saved change keeps a version. Under **History** you can compare an earlier version with the current one, line by line, and bring it back.

If shhh or Windows ends unexpectedly while you edit, shhh offers you the unsaved text the next time it starts.

## Details

Each sheet has an author, tags, a description and a picture under **Details**. The switch **88 Keys** is there too. It plays the sheet across a full piano on a [MIDI output](midi.md#midi-output).

## Exporting

| Format | Holds |
| --- | --- |
| `.json` | The notation and everything else: note settings, sections, bookmarks, loops and the sheet's configuration |
| `.txt` | Only the notation. shhh tells you when something would be lost |
| MIDI | The notes timed as Automatic plays them |

A sheet can also open in a window of its own. Only one window edits a sheet at a time.
