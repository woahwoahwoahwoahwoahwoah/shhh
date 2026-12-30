#pragma once
#include "Controls.h"

#include <QWidget>

class HumanizeSheet : public QWidget {
    Q_OBJECT
public:
    explicit HumanizeSheet(const QString& prefix, QWidget* parent = nullptr);
    static QString status();
private:
    void refresh();
    IconButton* m_back;
    Button* m_go;
};

class HumanizeEvery : public Toggle {
    Q_OBJECT
public:
    explicit HumanizeEvery(const char* name, QWidget* parent = nullptr);
    static QString title() { return QStringLiteral("Humanize every sheet"); }
    static QString text();
    static QString tip();
};
