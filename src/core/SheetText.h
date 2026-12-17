#pragma once
#include <QJsonObject>
#include <QString>

// Text dropped onto shhh — from another app, or dragged out of shhh itself — read for a sheet:
//
//   a shhh sheet file's contents (JSON, "format": "shhh-sheet"): its name, notes, details and
//     settings, as importing the .json file would bring them;
//   piano notation (t y [uo] {asd} | - …), with or without a title line or lines of words
//     around it (a song's name, who arranged it, "Verse 1:"): those are left out, the first
//     short one before the notes becomes the sheet's name;
//   anything else isn't a sheet, and `reason` says why in plain words.
//
// Ordinary sentences are told apart from notation by what's in them: notation has brackets,
// bar lines, digits, keys written apart or run together without vowels to read; sentences have
// punctuation, common words and capitalized names. The notes themselves are never changed.
namespace SheetText {

struct Recognized {
    enum Kind { None, ShhhSheet, Notation };
    Kind kind = None;
    QString name;        // a title found with it, or the sheet's own name (may be empty)
    QString text;        // the notation, as it will be saved (unsupported characters left out)
    QJsonObject sheet;   // ShhhSheet: the sheet object as dropped
    int notes = 0;       // notes (events) in it
    int errors = 0;      // notation errors to fix (an unclosed bracket, …)
    int linesLeftOut = 0;   // lines of words around the notes, not part of the sheet
    QString reason;      // None: why it isn't a sheet
    bool ok() const { return kind != None; }
};

Recognized recognize(const QString& dropped);

// Whether one line reads as notation (true) or as words (false); empty lines are neither (false).
bool isNotationLine(const QString& line);

} // namespace SheetText
