#pragma once
#include "ui/components/Controls.h"

#include <QDialog>
#include <functional>

class QTextBrowser;
namespace TranscribeUi { class ProgressLine; }

class UpdateDialog : public QDialog {
    Q_OBJECT
public:
    explicit UpdateDialog(QWidget* parent = nullptr);
    static void showFor(QWidget* parent);
    static QString summary();
    static QString action();
    static std::function<void(const QString& url)> visit;
private:
    void refresh();
    QLabel* m_title;
    QLabel* m_sub;
    QTextBrowser* m_notes;
    QWidget* m_work;
    TranscribeUi::ProgressLine* m_line;
    QLabel* m_say;
    Button *m_skip, *m_view, *m_later, *m_go;
    QString m_shown;
};

class UpdateButton : public Interactive {
    Q_OBJECT
public:
    explicit UpdateButton(QWidget* parent = nullptr);
    void setBrief(bool on);
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    void refresh();
    QString m_text;
    bool m_brief = false;
};
