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
struct SheetEntry;

// Small pieces shared by every page that shows sheets: Dashboard, Sheets, Collections,
// Playback History and sheet windows. They read from SheetStore, so they always agree.
namespace Library {
QString relativeTime(const QDateTime& when);            // "just now", "12 min ago", "Yesterday", "3 Mar"
QString noteCount(const SheetEntry& e);                 // "48 notes"
// The sheet's picture: its thumbnail, or a strip drawn from its own notes.
QPixmap art(const SheetEntry& e, const QSize& size, qreal dpr = 2.0);
void clearLayout(QLayout* layout);
std::optional<QString> askText(QWidget* parent, const QString& title, const QString& label,
                               const QString& value, const QString& okText = QStringLiteral("OK"));
bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& detail,
             const QString& yes, bool destructive = true);
// A question with several answers, as shhh's own dialog: the text wraps at a readable width and
// every button is as wide as its label (none is ever cut short); the window fits them all.
// Returns the index of the answer chosen, -1 when closed (Esc) without one.
struct Choice {
    QString label;
    QString icon;
    QString tip;
    bool destructive = false;
};
int choose(QWidget* parent, const QString& title, const QString& text, const QString& detail,
           const QVector<Choice>& choices, int defaultIndex = 0);
// Save as: the new sheet's name, author, tags and description (nullopt on cancel).
std::optional<SheetMeta> askSheetMeta(QWidget* parent, const SheetMeta& suggested);

// Your sheets folder: open it in File Explorer; choose another one (your sheets moved there
// safely, or the sheets already in it used); back to the default. True when it changed.
void openSheetsFolder();
bool chooseSheetsFolder(QWidget* parent);
bool resetSheetsFolder(QWidget* parent);

// Actions with the same behaviour wherever they're offered.
bool loadIntoAutoplayer(const QString& id, QWidget* parent, bool go = true);
void rename(const QString& id, QWidget* parent);
void remove(const QString& id, QWidget* parent);
void exportSheet(const QString& id, QWidget* parent);
void exportMidi(const QString& id, QWidget* parent);    // timed as Automatic playback plays it
// Copy sheet: the notation goes to the clipboard, ready to paste into a game or a message.
void copyNotation(const QString& text, const QString& name);
void copySheet(const QString& id);
// What only a .json export keeps: per-note settings, sections, bookmarks, loops, the sheet's configuration.
bool hasSheetSettings(const QString& id);
extern const char* const kTextExportNote;   // the disclosure shown wherever a sheet is saved as text
void toggleFavorite(const QString& id);
void showMenu(const QString& id, QWidget* parent, const QPoint& globalPos);   // right-click menu
// Files dropped to play: MIDI files (.mid, .midi) go through the MIDI import, text sheets
// (.txt) through the library's import; the last one imported is loaded into the Autoplayer.
// Anything else is named as not supported. `importMidi` replaces the MIDI step (it returns the
// new sheet's id, empty when cancelled). Returns the id loaded, empty when none was.
bool isDropPlayable(const QString& path);
bool hasDropPlayable(const QMimeData* data);
QStringList dropPaths(const QMimeData* data);
QString importAndLoad(const QStringList& paths, QWidget* parent, const std::function<QString(const QString&)>& importMidi = {});
// Text dropped onto shhh (from another app or from shhh itself, not files): a sheet is
// recognized in it — a shhh sheet's contents, or notation with or without a title — and added to
// the library, saying what was found. Returns the new sheet's id; "" when the text isn't a
// sheet (and why is said). `said` gets the message shown.
bool hasDroppedText(const QMimeData* data);
QString droppedText(const QMimeData* data);
QString importDroppedText(const QString& text, QString* said = nullptr);
void fillCollectionsMenu(Menu* menu, const QString& id, QWidget* parent);     // add to / remove from collections
} // namespace Library

// Star that marks a sheet as a favorite; follows the library.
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

// A sheet as a tile (grid view, Dashboard) or a row (list view).
class SheetItem : public Interactive {
    Q_OBJECT
public:
    enum Style { Row, Tile, Compact };
    SheetItem(const SheetEntry& e, Style style, QWidget* parent = nullptr);
    QString sheetId() const { return m_id; }
    void setSubtitle(const QString& text) { m_sub = text; update(); }
    void setSelected(bool on) { m_selected = on; update(); }
    // Picking several sheets (to delete them at once): a check box on each, a click ticks it.
    void setPickMode(bool on);
    void setPicked(bool on) { m_picked = on; update(); }
    bool picked() const { return m_picked; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {150, sizeHint().height()}; }   // shrinks with its column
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
