#pragma once
#include "core/Preferences.h"

#include <QList>
#include <QWidget>

class QBoxLayout;

class BindingEditor : public QWidget {
    Q_OBJECT
public:
    explicit BindingEditor(Preferences::Action action, bool brief = false, QWidget* parent = nullptr);
private:
    void rebuild();
    void rebuildLater();
    void addFull(const QList<quint32>& keys);
    void addBrief(const QList<quint32>& keys);
    void record();
    void remove(int index);
    Preferences::Action m_action;
    bool m_brief;
    QBoxLayout* m_layout;
    QList<quint32> m_shown;
    bool m_adding = false;
};
