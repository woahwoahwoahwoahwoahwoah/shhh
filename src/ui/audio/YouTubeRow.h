#pragma once
#include <QTimer>
#include <QWidget>

class Button;
class QLabel;
class QLineEdit;

class YouTubeRow : public QWidget {
    Q_OBJECT
public:
    YouTubeRow(const QString& prefix, const QString& action, const QString& icon, const QString& tip, QWidget* parent = nullptr);
    QString text() const;
    void setText(const QString& text);
    void setReady(bool on, const QString& why = {});
    void takeFocus();
    QLabel* message() const { return m_message; }
    Button* button() const { return m_go; }

    static void showReport(QWidget* parent);

signals:
    void asked(const QString& link);

private:
    void ask();
    void check(bool said);
    void say(const QString& problem);
    QLineEdit* m_edit = nullptr;
    Button* m_go = nullptr;
    QLabel* m_message = nullptr;
    QTimer m_typing;
    QString m_tip, m_why;
    bool m_ready = true;
};
