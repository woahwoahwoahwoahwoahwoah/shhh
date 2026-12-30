#pragma once
#include "Controls.h"

class StartStopButton : public Interactive {
    Q_OBJECT
public:
    explicit StartStopButton(QWidget* parent = nullptr);
    void setWords(const QString& start, const QString& stop);
    void setMark(const QString& icon);
    void setActive(bool on);
    bool active() const { return m_active; }
    void setCaption(const QString& c);
    void setActiveCaption(const QString& c);
    QString caption() const { return m_active ? m_activeCaption : m_caption; }
    void setPaused(bool on);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    bool m_active = false;
    bool m_paused = false;
    QString m_start = QStringLiteral("Start"), m_stop = QStringLiteral("Stop"), m_mark;
    QString m_activeCaption = QStringLiteral("Listening…");
    QString m_caption;
};
