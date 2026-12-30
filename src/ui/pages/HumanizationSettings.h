#pragma once
#include "core/humanize/Settings.h"

#include <QVector>
#include <QWidget>
#include <functional>
#include <optional>

class Button;
class QLabel;
class QVBoxLayout;
class ValueControl;

class HumanizationSettings : public QWidget {
    Q_OBJECT
public:
    using Settings = Humanize::Settings;
    using Level = Humanize::SettingsStore::Level;
    explicit HumanizationSettings(QWidget* parent = nullptr);
    void sync();

protected:
    void showEvent(QShowEvent* e) override;

private:
    using Number = std::function<int&(Settings&)>;
    using Flag = std::function<bool&(Settings&)>;
    struct Slide {
        const char* name;
        QString title, tip;
        int least, most, usual;
        QString suffix, low, high;
        int step = 1;
        QString before = {};
        bool sign = false;
        int decimals = 0;
        QString atLeast = {};
    };
    class Section;
    class Offer;

    Section* section(const char* name, const QString& icon, const QString& title, const QString& text, const Flag& on);
    ValueControl* slide(const Slide& s, const Number& at, const std::function<void(Settings&, int)>& put = {});
    QWidget* flag(const char* name, const QString& title, const QString& text, const Flag& at, const QString& tip);
    QWidget* part(const char* name, const Slide& s, const Flag& on, const Number& at);
    void add(QVBoxLayout* rows, QWidget* row, Level level, int indent = 0, const std::function<bool(const Settings&)>& when = {});
    void buildConfigs();
    void saveConfig(bool asNew);
    void showConfigMenu(QWidget* at);
    void buildPedal();
    void buildVelocity();
    void buildRandom();
    void buildPianist();
    void buildFoot();
    void offers();

    QVBoxLayout* m_all;
    QLabel* m_hidden = nullptr;
    Offer *m_pedalOffer = nullptr, *m_velocityOffer = nullptr, *m_timingOffer = nullptr;
    Button* m_save = nullptr;
    Button* m_reset = nullptr;
    std::optional<Settings> m_undo;
    QString m_undoConfig;
    QVector<std::function<void(const Settings&, Level)>> m_syncs;
    Level m_shown = Level::Basic;
    bool m_stale = false, m_ready = false;
};
