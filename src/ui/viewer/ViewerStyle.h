#pragma once
#include <QColor>
#include <QString>

struct ViewerStyle {
    enum Coloring { Syntax, ByPitch, Single };
    enum Density { Roomy, Normal, Compact };
    Coloring coloring = Syntax;
    QColor noteColor;
    QColor background;
    QColor highlight;
    Density density = Normal;
    bool trail = true;
    bool waveform = true;
    enum PianoSide { Left, Right };
    enum KeyColors { ThemeKeys, Classic, Dark };
    enum KeyHighlight { HighlightColor, NoteColors };
    enum KeyLabels { NoLabels, NotesAndKeys, KeyLetters, NoteNames };
    PianoSide pianoSide = Left;
    int pianoWidth = 56;
    int keyboardOpacity = 100;
    KeyColors keyColors = ThemeKeys;
    KeyHighlight keyHighlight = HighlightColor;
    KeyLabels keyLabels = NotesAndKeys;
    QColor keyLight;
    QColor whiteKeyColor;
    QColor blackKeyColor;

    static ViewerStyle load();
    void save() const;
    static const ViewerStyle& current();
    QColor highlightOr(const QColor& themeAccent) const { return highlight.isValid() ? highlight : themeAccent; }
    QColor keyLightOrTheme() const;
    static QStringList coloringNames() { return {"Syntax colors", "By pitch", "One color"}; }
    static QStringList densityNames() { return {"Roomy", "Normal", "Compact"}; }
    static QStringList pianoSideNames() { return {"Left", "Right"}; }
    static QStringList keyColorNames() { return {"Theme", "Classic", "Dark"}; }
    static QStringList keyHighlightNames() { return {"Key light", "Note colors"}; }
    static QStringList keyLabelNames() { return {"None", "Notes and keys", "Keys to press", "Note names"}; }
    static ViewerStyle defaults() { return ViewerStyle{}; }
};
