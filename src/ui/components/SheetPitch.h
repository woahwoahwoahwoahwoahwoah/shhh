#pragma once
#include "Controls.h"

#include <functional>

class QLabel;

class SheetPitchButton : public Button {
    Q_OBJECT
public:
    explicit SheetPitchButton(QWidget* parent = nullptr);
    std::function<QString()> sheetText;
    std::function<bool(int semitones)> shift;
    void resetMoved();
    int semitonesMoved() const { return m_semis; }
    int octavesMoved() const { return m_octaves; }
    bool transposeBy(int semitones);
    bool octaveBy(int octaves);
    bool moveBack();
    bool canMove(int semitones) const;
signals:
    void moved();

private:
    void openPanel();
    void refreshLabel();
    bool apply(int semitones);
    int m_semis = 0, m_octaves = 0;
};
