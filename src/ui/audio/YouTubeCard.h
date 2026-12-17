#pragma once
#include "core/audio/SoundListener.h"
#include "core/audio/YouTube.h"

#include <QTimer>
#include <QWidget>
#include <functional>

class Button;
class QLabel;
class QLineEdit;
namespace TranscribeUi { class ProgressLine; }

// Audio Reader's start: a YouTube link instead of a file. The link is checked as it's pasted, the
// video looked up on YouTube, then played in your browser while shhh listens to what the PC plays —
// nothing is downloaded (YouTube doesn't allow it) — and what was heard goes on as any recording.
// Whatever goes wrong is said here, in words; it never ends with nothing.
class YouTubeCard : public QWidget {
    Q_OBJECT
public:
    explicit YouTubeCard(QWidget* parent = nullptr);
    ~YouTubeCard() override;
    void setLink(const QString& text);           // as pasting it does
    void begin();                                // as "Listen to it" does
    void stop();                                 // cancels listening or looking up
    enum class Stage { Entry, LookingUp, Listening };
    Stage stage() const { return m_stage; }
    QString message() const;                     // what it says under the link now
    void showProblem(const QString& text);
    Audio::SoundListener& listener() { return m_listener; }
    static QString folder();                     // where what was heard is kept: data\\audio-heard
    // A reason reading can't start now (empty: it can) — asked before anything else happens.
    std::function<QString()> blocked;
    std::function<bool(const QUrl&)> openLink;   // opens the browser (tests don't)
signals:
    void heard(const QString& path, const QString& title);
    void listeningStarted();                     // shhh's own sounds stop
private:
    void show(Stage s);
    void say(const QString& text, bool problem);
    void found(const YouTube::Info& info);
    void listen(const YouTube::Info& info);
    void refresh();
    void done(bool ok);
    Audio::SoundListener m_listener;
    Stage m_stage = Stage::Entry;
    YouTube::Info m_info;
    int m_lookup = 0;                            // which look-up is awaited: an older answer counts for nothing
    QTimer m_tick, m_typing;
    QLineEdit* m_edit = nullptr;
    Button *m_go = nullptr, *m_anyway = nullptr;
    QLabel* m_message = nullptr;
    QWidget *m_entry = nullptr, *m_live = nullptr;
    QLabel *m_title = nullptr, *m_state = nullptr, *m_time = nullptr;
    TranscribeUi::ProgressLine* m_level = nullptr;
    Button *m_again = nullptr, *m_finish = nullptr, *m_cancel = nullptr, *m_open = nullptr;
};
