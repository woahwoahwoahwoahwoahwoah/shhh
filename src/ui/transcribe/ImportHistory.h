#pragma once
#include "ui/components/Containers.h"

#include <QJsonArray>
#include <QStringList>

class Button;

class ImportHistory : public Panel {
    Q_OBJECT
public:
    struct Words {
        QString key, name, title, subtitle, empty;
    };
    explicit ImportHistory(const Words& words, QWidget* parent = nullptr);
    void note(const QString& sheet, const QString& source);
    QStringList sheets() const { return sheets(m_words.key); }
    void refresh();

    static void note(const QString& key, const QString& sheet, const QString& source);
    static QStringList sheets(const QString& key);

private:
    static QJsonArray entries(const QString& key);
    static void setEntries(const QString& key, const QJsonArray& entries);
    Words m_words;
    QVBoxLayout* m_list;
    Button* m_clear;
};
