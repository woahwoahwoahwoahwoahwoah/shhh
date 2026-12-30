#pragma once
#include "core/humanize/Settings.h"

#include <QVector>
#include <QWidget>
#include <functional>

class BriefRow;
class QVBoxLayout;
class SliderField;
class Toggle;

class CompactHumanize : public QWidget {
    Q_OBJECT
public:
    explicit CompactHumanize(QWidget* parent = nullptr);
    static QString brief();
private:
    using Settings = Humanize::Settings;
    struct Slide {
        const char* name;
        QString title, tip;
        int least, most, usual;
        QString suffix;
        int step = 1;
        bool around = false;
    };
    BriefRow* part(const char* name, const QString& title, const QString& text, const std::function<bool&(Settings&)>& on);
    void slide(const Slide& s, const std::function<int(const Settings&)>& get, const std::function<void(Settings&, int)>& set);
    void refresh();
    QVBoxLayout* m_all;
    BriefRow* m_config;
    BriefRow* m_pedal;
    std::function<bool(const Settings&)> m_partOn;
    QVector<std::function<void(const Settings&)>> m_syncs;
};
