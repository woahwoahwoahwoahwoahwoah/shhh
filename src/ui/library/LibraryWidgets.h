#pragma once
#include "core/SheetStore.h"
#include "ui/components/Controls.h"

#include <QDateTime>
#include <QPixmap>
#include <functional>
#include <optional>

class QLayout;
class QMimeData;
class Menu;
class MidiImportDialog;
struct SheetEntry;

namespace Library {
QString relativeTime(const QDateTime& when);
QString noteCount(const SheetEntry& e);
QPixmap art(const SheetEntry& e, const QSize& size, qreal dpr = 2.0);
void clearLayout(QLayout* layout);
std::optional<QString> askText(QWidget* parent, const QString& title, const QString& label,
                               const QString& value, const QString& okText = QStringLiteral("OK"));
bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& detail,
             const QString& yes, bool destructive = true, bool* dontAsk = nullptr);
struct Choice {
    QString label;
    QString icon;
    QString tip;
    bool destructive = false;
};
int choose(QWidget* parent, const QString& title, const QString& text, const QString& detail,
           const QVector<Choice>& choices, int defaultIndex = 0);
std::optional<SheetMeta> askSheetMeta(QWidget* parent, const SheetMeta& suggested);

void openSheetsFolder();
bool chooseSheetsFolder(QWidget* parent);
bool resetSheetsFolder(QWidget* parent);

bool loadIntoAutoplayer(const QString& id, QWidget* parent, bool go = true);
bool loadUnsavedIntoAutoplayer(const QString& name, const QString& text, const QJsonObject& timing, QWidget* parent);
void noteCardImport(const QString& card, const QString& sheet, const QString& url);
void playCard(const QString& card, QWidget* parent, const std::function<void()>& loaded = {});
void importMidiFile(const QString& path, QWidget* parent, const std::function<QString(MidiImportDialog&)>& run = {});
void rename(const QString& id, QWidget* parent);
void remove(const QString& id, QWidget* parent);
void exportSheet(const QString& id, QWidget* parent);
void exportMidi(const QString& id, QWidget* parent);
void copyNotation(const QString& text, const QString& name);
void copySheet(const QString& id);
bool hasSheetSettings(const QString& id);
extern const char* const kTextExportNote;
void toggleFavorite(const QString& id);
void showMenu(const QString& id, QWidget* parent, const QPoint& globalPos);
bool isDropPlayable(const QString& path);
bool hasDropPlayable(const QMimeData* data);
QStringList dropPaths(const QMimeData* data);
QString importAndLoad(const QStringList& paths, QWidget* parent, const std::function<QString(const QString&)>& importMidi = {});
bool hasDroppedText(const QMimeData* data);
QString droppedText(const QMimeData* data);
QString importDroppedText(const QString& text, QString* said = nullptr);
void fillCollectionsMenu(Menu* menu, const QString& id, QWidget* parent);
}

class StarButton : public Interactive {
    Q_OBJECT
public:
    explicit StarButton(const QString& sheetId = {}, int size = 28, QWidget* parent = nullptr);
    void setSheet(const QString& id);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_id;
    int m_size;
};

class SheetItem : public Interactive {
    Q_OBJECT
public:
    enum Style { Row, Tile, Compact };
    SheetItem(const SheetEntry& e, Style style, QWidget* parent = nullptr);
    QString sheetId() const { return m_id; }
    void setSubtitle(const QString& text) { m_sub = text; update(); }
    void setSelected(bool on) { m_selected = on; update(); }
    void setPickMode(bool on);
    void setPicked(bool on) { m_picked = on; update(); }
    bool picked() const { return m_picked; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {150, sizeHint().height()}; }
signals:
    void opened(const QString& id);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
private:
    QString m_id, m_name, m_sub, m_tags;
    QPixmap m_art;
    Style m_style;
    bool m_loaded = false, m_error = false, m_selected = false, m_pickMode = false, m_picked = false;
    StarButton* m_star;
};
