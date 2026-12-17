#pragma once
#include "core/transcribe/Job.h"   // StageState

#include <QLabel>
#include <QTimer>
#include <QWidget>
#include <functional>

// Pieces the Transcribe pages (PDF Transcriber, Audio Reader and MIDI Importer) are built from.
namespace TranscribeUi {

QLabel* label(const QString& text, int px = 13, QFont::Weight weight = QFont::Normal, const char* tone = nullptr, bool wrap = false);

// A line of text that does something when clicked (wraps, so it never widens the page).
class ClickLabel : public QLabel {
public:
    ClickLabel(const QString& text, std::function<void()> onClick);
protected:
    void mouseReleaseEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
private:
    std::function<void()> m_onClick;
};

// Where a file goes: a dashed outline that lights up while one is dragged over the page.
class DropZone : public QWidget {
public:
    explicit DropZone(QWidget* parent = nullptr);
    void setHot(bool on);
    bool hot() const { return m_hot; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    bool m_hot = false;
};

// How far along: a rounded bar (red when it failed).
class ProgressLine : public QWidget {
public:
    ProgressLine();
    void setValue(double v);
    double value() const { return m_value; }
    void setFailed(bool on);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    double m_value = 0;
    bool m_failed = false;
};

// One step of a transcription: its state (waiting, working, done, failed, skipped), its
// title and a line about how it went.
class StageRow : public QWidget {
public:
    explicit StageRow(const QString& title);
    void set(Transcribe::StageState s, const QString& detail);
    Transcribe::StageState state() const { return m_state; }
    QString detail() const;
protected:
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    QWidget* m_icon;
    QLabel* m_title;
    QLabel* m_detail;
    Transcribe::StageState m_state = Transcribe::StageState::Pending;
    QTimer m_spin;
    int m_angle = 0;
};

} // namespace TranscribeUi
