#pragma once
#include <QDialog>
#include <QString>

struct PlaybackProfile;
class QVBoxLayout;
class QLabel;
class QAbstractButton;

// Choosing the playback profile — how each note is performed — in a dialog of its own (from the
// Autoplayer's Playing tab): every profile, yours first (newest first), then the built-in ones,
// each with what it does; the one in use is marked. Pick one and Use it, or Cancel and nothing
// changes. Profiles made or changed meanwhile (in Settings, or Duplicate here) show at once.
// Editing a profile's values stays in Settings › Playback profiles: Edit opens it there.
class ProfilePicker : public QDialog {
    Q_OBJECT
public:
    explicit ProfilePicker(QWidget* parent = nullptr);
    QString selected() const { return m_selected; }
    void select(const QString& id);
    // What a profile does, in a line ("Keys held 30 ms · struck once · runs 100 ms apart").
    static QString summary(const PlaybackProfile& p);
    // Built-in profiles say what they're for.
    static QString purpose(const PlaybackProfile& p);
    // Shows the picker; true when a profile was chosen (and is now in use).
    static bool choose(QWidget* parent);
protected:
    void keyPressEvent(QKeyEvent* e) override;
private:
    void rebuild();
    void refreshActions();
    QString m_selected;
    QVBoxLayout* m_list = nullptr;
    QLabel* m_current = nullptr;
    QAbstractButton* m_use = nullptr;
    QAbstractButton* m_edit = nullptr;
};
