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
    enum KeyColors { ThemeKeys, Classic };
    enum KeyHighlight { HighlightColor, NoteColors };
    enum KeyLabels { NoLabels, NotesAndKeys, KeyLetters, NoteNames };
    enum PianoMotion { Falling, Ascending };
    PianoSide pianoSide = Left;
    int pianoWidth = 56;
    int keyboardSize = 56;
    int fallHeight = 160;
    int keyboardOpacity = 100;
    KeyColors keyColors = ThemeKeys;
    KeyHighlight keyHighlight = HighlightColor;
    KeyLabels keyLabels = NotesAndKeys;
    QColor keyLight;
    QColor floaterKeyLight;
    PianoMotion pianoMotion = Falling;
    enum KeyStyle { Realistic, Flat, Glass, Neon, Minimal };
    enum KeyHold { NoteLength, KeyDown };
    KeyStyle keyStyle = Realistic;
    QColor whiteKeyColor;
    QColor blackKeyColor;
    int keyRoundness = 100;
    bool glow = true;
    int glowIntensity = 60;
    int glowSize = 28;
    bool glowNotes = true;
    int pressDepth = 100;
    int releaseMs = 150;
    KeyHold keyHold = NoteLength;
    bool noteStrip = true;
    int fallSpeed = 100;

    static ViewerStyle load();
    void save() const;
    static const ViewerStyle& current();
    QColor highlightOr(const QColor& themeAccent) const { return highlight.isValid() ? highlight : themeAccent; }
    QColor keyLightFor(bool floater) const;
    static QStringList coloringNames() { return {"Syntax colors", "By pitch", "One color"}; }
    static QStringList densityNames() { return {"Roomy", "Normal", "Compact"}; }
    static QStringList pianoSideNames() { return {"Left", "Right"}; }
    static QStringList keyColorNames() { return {"Theme", "Classic"}; }
    static QStringList keyHighlightNames() { return {"Key light", "Note colors"}; }
    static QStringList keyLabelNames() { return {"None", "Notes and keys", "Keys to press", "Note names"}; }
    static QStringList pianoMotionNames() { return {"Falling", "Ascending"}; }
    static QStringList keyStyleNames() { return {"Realistic", "Flat", "Glass", "Neon", "Minimal"}; }
    static QStringList keyStyleDescriptions() {
        return {"Shaded keys with depth: each one sinks and fills with light as it plays.",
                "Clean, flat keys in solid colors, lit as a whole.",
                "Glossy keys you can see the light through, with a shine along the top.",
                "Dark keys drawn in lines of light — glowing brightest as they play.",
                "Just the outlines of the keys; the sounding ones fill with light."};
    }
    static QStringList keyHoldNames() { return {"For the note's length", "While the key is down"}; }
    static ViewerStyle defaults() { return ViewerStyle{}; }
    void resetVisualizer();
};
