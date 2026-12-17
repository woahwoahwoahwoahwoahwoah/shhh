#pragma once
#include "Controls.h"

#include <functional>

class QLabel;

// Transpose and Octave for the whole sheet while it's edited (the Sheets page, the Visual
// Viewer's Edit): a button that opens a small panel — Transpose −/+ a semitone at a time, Octave
// −/+ an octave — each step one edit of the sheet itself (undoable), made through `shift`. The
// panel shows how far the sheet has moved since editing began and takes it back in one step. A
// step that would push a note off the keyboard is turned off, saying so — unless Keep transposed
// notes in range is on, when those notes move by octaves into range, as they do in playback.
// (Playback's own Transpose and Octave — the Autoplayer, the floater — don't change the sheet.)
class SheetPitchButton : public Button {
    Q_OBJECT
public:
    explicit SheetPitchButton(QWidget* parent = nullptr);
    std::function<QString()> sheetText;       // the sheet as it is now (named apart from the button's own text())
    std::function<bool(int semitones)> shift; // one edit; false when it couldn't be made (it says why)
    void resetMoved();                        // editing began: nothing moved yet
    int semitonesMoved() const { return m_semis; }
    int octavesMoved() const { return m_octaves; }
    // What the panel's buttons do: up or down by semitones (an octave is 12), or back to where
    // editing began. False when the sheet couldn't move.
    bool transposeBy(int semitones);
    bool octaveBy(int octaves);
    bool moveBack();
    // Whether a step can be made now: notes stay on the keyboard (or move into range).
    bool canMove(int semitones) const;
signals:
    void moved();

private:
    void openPanel();
    void refreshLabel();
    bool apply(int semitones);
    int m_semis = 0, m_octaves = 0;
};
