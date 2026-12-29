#pragma once
#include "core/audio/LiveListener.h"
#include "core/transcribe/Preview.h"

#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

class Button;
class CheckBox;
class ElidedLabel;
class FloaterWindow;
class IconButton;
class ListeningPaper;
class Menu;
class QAbstractButton;
class QHBoxLayout;
class QLabel;
class QVBoxLayout;
namespace TranscribeUi { class ProgressLine; }

class ListeningPanel : public QWidget {
    Q_OBJECT
public:
    explicit ListeningPanel(FloaterWindow* w);
    ~ListeningPanel() override;

    static ListeningPanel* of(const FloaterWindow* w);
    static ListeningPanel* current();
    static ListeningPanel* present();

    struct Step {
        QAbstractButton* button = nullptr;
        QString text;
        QString icon;
    };
    const QVector<Step>& steps() const { return m_steps; }
    QAbstractButton* startButton() const { return m_steps.first().button; }

    Audio::LiveListener* listener() { return &m_listener; }
    QString status() const;
    QString count() const;
    QString problem() const;
    bool idle() const;

signals:
    void refreshed();
    void said();

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    Button* button(QHBoxLayout* row, const QString& text, const QString& icon, int look, const char* name, const std::function<void()>& go);
    void setIcon(Button* b, const QString& icon);
    void placePiano();
    void start();
    void changed();
    void refresh();
    void say();
    QString usualName() const;
    bool inAutoplayer() const;
    bool save();
    void load();
    void hear(bool on);
    bool settled();

    Audio::LiveListener m_listener;
    Transcribe::Preview m_preview;
    FloaterWindow* m_window;
    ListeningPaper* m_paper = nullptr;
    ElidedLabel* m_status = nullptr;
    QLabel *m_count = nullptr, *m_problem = nullptr;
    TranscribeUi::ProgressLine* m_progress = nullptr;
    Button *m_start = nullptr, *m_pause = nullptr, *m_stop = nullptr, *m_save = nullptr, *m_load = nullptr, *m_skip = nullptr;
    IconButton *m_hear = nullptr, *m_again = nullptr;
    CheckBox* m_piano = nullptr;
    QHBoxLayout *m_above = nullptr, *m_row = nullptr;
    QVector<Step> m_steps;
    QTimer m_tick;
    QString m_name, m_loaded;
    bool m_closing = false;
};

void buildListeningFloater(FloaterWindow* w, QVBoxLayout* body);
void listeningFloaterOptions(FloaterWindow* w, Menu& menu);
bool listeningFloatersHaveUnsavedNotes();
Audio::LiveListener* listenerOf(const FloaterWindow* w);
