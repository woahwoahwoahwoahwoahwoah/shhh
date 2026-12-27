#pragma once
#include "core/transcribe/Job.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>
#include <QWidget>
#include <functional>

namespace TranscribeUi {

QLabel* label(const QString& text, int px = 13, QFont::Weight weight = QFont::Normal, const char* tone = nullptr, bool wrap = false);
void addSheetButtons(QHBoxLayout* row, QWidget* owner, const std::function<QString()>& sheet, bool brief = false);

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

}
