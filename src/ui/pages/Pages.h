#pragma once
#include "Page.h"
#include "ui/Theme.h"
#include "core/OctaveMarks.h"
#include "core/SheetStore.h"
#include "core/SheetDocument.h"

#include <QDialog>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <array>
#include <functional>
#include <memory>
#include <optional>

class Card;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QScrollArea;
class QVBoxLayout;
class QSpinBox;
class QAbstractButton;
class QHBoxLayout;
class Tag;
class Toggle;
class CheckBox;
class Button;
class IconButton;
class Dropdown;
class SegmentedControl;
class TabBar;
class GlassSection;
class KeyCap;
class KeyRecorder;
class IconView;
class RangeControl;
class ResponsiveRow;
class ResponsiveGrid;
class Tween;
class EventStrip;
class SheetEditor;
class ColorSwatch;
class StartStopButton;
class Timeline;
class StarButton;
class RollView;
class SheetDocument;
class SheetPitchButton;
class NumberField;
class SheetItem;
class ScoreSearch;
struct RecoveryDraft;
struct ImportResult;
struct NoteOverride;

class SettingRow : public QWidget {
    Q_OBJECT
public:
    SettingRow(const QString& title, const QString& description, QWidget* control, QWidget* parent = nullptr);
    void flash();
    bool highlighted() const { return m_glow > 0.0; }
    QLabel* descriptionLabel() const { return m_description; }
    QSize minimumSizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;
private:
    double m_glow = 0.0;
    Tween* m_tween;
    QTimer m_hold;
    QLabel *m_title, *m_description;
    QWidget* m_control;
    QBoxLayout* m_row;
};

class SettingsGroup : public QWidget {
    Q_OBJECT
public:
    explicit SettingsGroup(const QString& title, QWidget* parent = nullptr);
    void add(QWidget* row);
    Card* card() const { return m_card; }
private:
    Card* m_card;
    int m_count = 0;
};

class NotationGuideDialog : public QDialog {
    Q_OBJECT
public:
    explicit NotationGuideDialog(QWidget* parent = nullptr);
    static void showFor(QWidget* parent);
};

class KeyMapDialog : public QDialog {
    Q_OBJECT
public:
    explicit KeyMapDialog(QWidget* parent = nullptr);
    static void showFor(QWidget* parent);
};

QString sheetSummary(const QString& text, bool* hasErrors = nullptr);
class SaveIndicator : public QWidget {
    Q_OBJECT
public:
    enum State { Hidden, Unsaved, Saving, Saved, Failed };
    explicit SaveIndicator(QWidget* parent = nullptr);
    void setState(State s);
    State state() const { return m_state; }
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    State m_state = Hidden;
    double m_opacity = 0.0;
    Tween* m_tween;
    QTimer m_fade;
};

class DashboardPage : public Page {
    Q_OBJECT
public:
    DashboardPage();
    void activated() override { rebuild(); }
    static QStringList allWidgets();
    static QString widgetTitle(const QString& key);
    QStringList order() const { return m_order; }
    QStringList hidden() const { return m_hidden; }
    bool customizing() const { return m_customizing; }
    void setCustomizing(bool on);
    void moveWidget(const QString& key, int delta);
    void setWidgetVisible(const QString& key, bool visible);
    bool halfWidth(const QString& key) const;
    void setHalfWidth(const QString& key, bool half);
    QStringList halfWidths() const { return m_half; }
    void setArrangement(const QStringList& order, const QStringList& hidden, const QStringList& half);
    void restoreDefault();
private:
    void load();
    void save();
    void rebuild();
    QWidget* build(const QString& key);
    QWidget* frame(const QString& key, QWidget* content, QWidget* headerExtra = nullptr);
    QWidget* m_bar;
    QVBoxLayout* m_widgets;
    Button* m_customize;
    Button* m_addWidget;
    QStringList m_order, m_hidden, m_half;
    QString m_flashKey;
    Tween* m_barTween = nullptr;
    bool m_customizing = false;
    QTimer m_rebuild;
};

class MidiImportDialog;
class Pager;

class AutoplayerPage : public Page {
    Q_OBJECT
public:
    AutoplayerPage();
    void activated() override { refresh(); }

    bool fullView() const { return m_full; }
    void setFullView(bool full);
    int fullHeight() const;
    int usualHeight() const;
    int ownHeight() const { return m_fullWant; }
    void setFullHeight(int px, bool keep = true);
    void useUsualHeight();
    bool editing() const { return m_editing; }
    bool editorDirty() const;
    void openEditor();
    bool saveEditorToLibrary();
    void finishEditing();
    bool cancelEditing();
    void setFocusMode(bool on);
    bool focusMode() const { return m_focus; }
    void restoreDraft(const RecoveryDraft& d);
    static constexpr int kConfirmDiscardChars = 10;
    std::function<bool()> confirmDiscard;
    std::function<std::optional<QString>(const QString& suggestion)> askSheetName;
    void toggle();
    void togglePause();
    void schedule(int seconds);
    void importMidi(const QString& path = {});
    std::function<QString(MidiImportDialog&)> runMidiImport;
    void importDropped(const QStringList& paths);

protected:
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void showEvent(QShowEvent* e) override;
    int roomBelow(const QWidget* w) const;
    bool sideBySide() const;
    void applyLayout(bool animate);
    void fitHeights();
    void recolor();
    void refresh();
    void refreshKeys();
    void updateLayout();
    void validateEditor();
    void showCurrentNote();
    void syncFullText();
    void syncOctaveMarks();
    void marksMayChange();
    OctaveMarks::Context m_octave;
    void setViewerHeight(double h);
    void noteMenu(int index, const QPoint& globalPos);
    void stashRecovery();
    void scheduleMenu();

    ResponsiveRow* m_row;
    class SessionBox* m_session;
    Tag* m_state;
    QWidget* m_keyCaps;
    QWidget* m_startCaps = nullptr;
    QLabel* m_startTitle = nullptr;
    QWidget* m_startKeys = nullptr;
    QWidget* m_actionKeys = nullptr;
    QWidget* m_viewAndTools = nullptr;
    QWidget* m_scheduleGroup = nullptr;
    Button* m_floatButton = nullptr;
    int m_toolWords = 0;
    void fitToolbar();
    QLabel* m_sheetName;
    std::array<QLabel*, 3> m_meta{};
    SegmentedControl* m_viewMode;
    Button* m_editButton;
    Button* m_focusButton;
    QWidget* m_toolbar;
    QWidget* m_viewer;
    EventStrip* m_strip;
    SheetEditor* m_fullView;
    QWidget* m_player = nullptr;
    QWidget* m_lead = nullptr;
    Button* m_largeNote = nullptr;
    QWidget* m_fullEdge = nullptr;
    int m_fullWant = 0;
    Tween* m_viewerTween;
    double m_viewerHeight = 0;
    double m_animFrom = 0, m_animTo = 0;
    QWidget* m_editorPanel;
    SheetEditor* m_editor;
    QLabel* m_editorStatus;
    QString m_cleanNote;
    QTimer m_cleanTimer;
    Timeline* m_timeline;
    QLabel* m_position;
    QLabel* m_elapsed;
    StartStopButton* m_startStop;
    Button* m_pause;
    IconButton* m_restart;
    Button* m_loopButton;
    Button* m_loopStart;
    Button* m_loopEnd;
    IconButton* m_loopClear;
    QLabel* m_loopLabel;
    QLabel* m_hint;
    QWidget* m_exitFocus;
    SegmentedControl* m_playMode;
    Button* m_importMidi = nullptr;
    Button* m_resume;
    QLabel* m_keyTitle;
    Button* m_schedule = nullptr;
    bool m_stale = false;
    Button* m_scheduling = nullptr;
    SegmentedControl* m_layoutChoice = nullptr;
    QAbstractButton* m_stayPaused = nullptr;
    QWidget* m_playerColumn = nullptr;
    IconButton* m_naturalSettings = nullptr;
    Button* m_skip = nullptr;
    QLabel* m_heard = nullptr;
    QLabel* m_naturalStats = nullptr;
    void refreshHeard();
    QWidget* m_dropHint = nullptr;
    QList<KeyCap*> m_caps;
    QTimer m_flash;
    QTimer m_validate;
    QTimer m_tick;
    QTimer m_recovery;
    QString m_lastNotice;
    qint64 m_lastNoticeAt = 0;
    bool m_full = false;
    bool m_editing = false;
    bool m_focus = false;
};

struct CatalogSheet;
class LibraryPage : public Page {
    Q_OBJECT
public:
    enum Tab { AllTab, FavoritesTab, RecentTab, MineTab, SourcesTab };
    enum Part { Community, Scores };
    LibraryPage();
    void activated() override;
    void setPart(int part);
    int part() const;
    ScoreSearch* scores();
    void setQuery(const QString& q);
    void setTab(int tab);
    int tab() const;
    void setCategory(int category);
    int category() const { return m_category; }
    void setFormatFilter(int format);
    void setSourceFilter(int source);
    int sourceFilter() const { return m_source; }
    void setSortBy(const QString& sort);
    void setGridView(bool grid);
    bool gridView() const { return m_grid; }
    QStringList visibleIds() const;
    int resultCount() const { return int(m_results.size()); }
    Pager* pager() const { return m_pager; }
    QStringList pageIds() const;
    void showPageOf(const QString& id);
    void preview(const QString& id);
    QString addToMySheets(const QString& id, bool quiet = false);
    bool playNow(const QString& id);
    bool fixInSheets(const QString& id);
    bool importMidi(const QString& id, int which = 0);
    struct Away {
        QPointer<QWidget> host;
        std::function<void()> loaded;
        std::function<void(int source)> browse;
    };
    void previewFor(const QString& id, const Away& away);
    void menuFor(const QString& id, QWidget* anchor, const Away& away);
    bool addSource(const QString& link);
    std::function<QString(MidiImportDialog&)> runMidiImport;
    void refreshNow(bool everything = false);
protected:
    void resizeEvent(QResizeEvent* e) override;
private:
    void buildParts();
    void showPart();
    void offerScores();
    void fitTabs();
    QWidget* card(int index, bool grid);
    QWidget* sourceRow(int index);
    void rebuild();
    void runQuery();
    void filtersChanged();
    void updateStatus();
    void updateChips();
    void packsMenu();
    void cardMenu(const QString& id, QWidget* anchor);
    QWidget* host() const;
    bool playSheet(const QString& sheet, const std::shared_ptr<Away>& away);
    std::shared_ptr<Away> m_away;
    Pager* m_pager = nullptr;
    TabBar* m_parts;
    QWidget* m_community;
    ScoreSearch* m_scores = nullptr;
    Button* m_addSource;
    Button* m_emptyScores;
    QWidget* m_chips;
    QVector<QAbstractButton*> m_chipButtons;
    QLineEdit* m_search;
    SegmentedControl* m_tabs;
    Dropdown* m_format;
    Dropdown* m_sort;
    Button* m_sourceChip;
    Button* m_clearRecent;
    SegmentedControl* m_viewToggle;
    QWidget* m_filterRow;
    QLabel* m_count;
    ResponsiveGrid* m_gridHost;
    QVBoxLayout* m_list;
    QWidget* m_listHost;
    QWidget* m_sourcesHost;
    QVBoxLayout* m_sourcesList;
    Card* m_empty;
    QLabel* m_emptyTitle;
    QLabel* m_emptyText;
    Button* m_emptyAction;
    Card* m_status;
    QLabel* m_statusTitle;
    QLabel* m_statusText;
    QWidget* m_statusBar;
    Button* m_statusCancel;
    Button* m_statusGet;
    QLabel* m_footer;
    Button* m_refresh;
    Button* m_packsButton;
    QVector<int> m_results;
    QVector<int> m_sourceOrder;
    int m_category = -1;
    int m_source = -1;
    QString m_query;
    bool m_grid = true;
    bool m_dirty = true;
    bool m_soft = false;
    bool m_wideTabs = true;
    int m_wideTabsWidth = 0;
    QTimer m_rebuild, m_typing;
};

class NoteWorkspace;
class SheetsPage : public Page {
    Q_OBJECT
public:
    enum class Sort { Name, Added, Opened, Modified, Custom };
    SheetsPage();
    void activated() override;

    void setQuery(const QString& q);
    void setSort(Sort s);
    void setFilter(const QString& filter);
    void setGridView(bool grid);
    bool gridView() const { return m_grid; }
    QStringList visibleIds() const { return m_visible; }
    Pager* pager() const { return m_pager; }
    QStringList pageIds() const;
    void showPageOf(const QString& id);
    bool moveToPage(int direction);
    QStringList customOrder() const;
    void setPicking(bool on);
    bool picking() const { return m_picking; }
    void togglePicked(const QString& id);
    void pickAllVisible();
    QStringList pickedIds() const;
    int deletePicked();
    std::function<bool(const QStringList& names)> confirmDeleteMany;

    QString currentId() const { return m_id; }
    void openSheet(const QString& id);
    void newSheet();
    void importFiles(const QStringList& paths = {});
    bool isDirty() const { return m_dirty; }
    bool editing() const { return m_editing; }
    bool beginEdit();
    bool saveEdit();
    void cancelEdit();
    void showTab(int tab);
    void restoreDraft(const RecoveryDraft& d);
    SaveIndicator* saveIndicator() const { return m_saveState; }
    void flushAutoSave();
    std::function<bool()> confirmCancel;
    enum class EditMode { Visual, Text, InteractiveText };
    EditMode editMode() const;
    void setEditMode(EditMode mode);
    bool visualMode() const;
    void setVisualMode(bool visual);
    bool dropNotes(int fromTextPos, int toTextPos);
    NoteWorkspace* visualEditor() const { return m_visual; }
    SheetPitchButton* pitchButton() const { return m_pitch; }
    SheetEditor* textEditor() const { return m_editor; }
    SheetDocument* document() const { return m_doc; }
    void editNote(const QString& sheetId, int index);
    QStringList noteActions(int textPos);
    bool runNoteAction(int textPos, const QString& action);
    QString saveAsNew(const SheetMeta& meta);
    std::function<std::optional<QString>(const QString& title, const QString& label, const QString& value)> askValue;

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
public:
    QString dropText(const QString& text);

private:
    bool confirmDiscard();
    void rebuildList();
    void rebuildFilters();
    void syncFromStore();
    void loadDraft(const QString& id, const QString& name, const QString& text, bool dirty, bool editing);
    void setEditing(bool on);
    void validate();
    void setDirty(bool dirty);
    void updateDirty();
    void jumpToIssue();
    void showClean(int removed);
    void autoSave();
    void refreshDetails();
    void saveDetails();
    void refreshVersions();
    void showVersion(int row);
    void showImportResults(const QVector<ImportResult>& results);
    void stashRecovery();
    void syncDoc();
    void syncEditor();
    int playedIndexAt(int textPos) const;
    QList<int> notesForAction(int textPos) const;
    void showNoteMenu(int textPos, const QPoint& globalPos);
    struct NoteAction { QString name, icon, group; std::function<bool()> run; bool destructive = false; };
    QVector<NoteAction> buildNoteActions(int textPos);
    void finishEditing();

    QLineEdit* m_search;
    Dropdown* m_filter;
    Dropdown* m_sortBox;
    SegmentedControl* m_viewToggle;
    QVBoxLayout* m_list;
    QWidget* m_listHost;
    ResponsiveGrid* m_gridHost;
    QLabel* m_count;
    QWidget* m_dropHint;
    Card* m_importCard;
    QVBoxLayout* m_importRows;
    QStringList m_filterKeys;
    QStringList m_visible;
    QLabel* m_duration = nullptr;
    bool m_picking = false;
    QStringList m_picked;
    QAbstractButton* m_pickButton = nullptr;
    QWidget* m_pickBar = nullptr;
    QLabel* m_pickCount = nullptr;
    QAbstractButton* m_pickDelete = nullptr;
    QString m_query, m_filterKey = QStringLiteral("all");
    Pager* m_pager = nullptr;
    QAbstractButton* m_movePrev = nullptr;
    QAbstractButton* m_moveNext = nullptr;
    void refreshMoveButtons();
    Sort m_sort = Sort::Name;
    bool m_grid = false;
    QLineEdit* m_name;
    StarButton* m_star;
    SaveIndicator* m_saveState;
    Tag* m_mode;
    SegmentedControl* m_tabs;
    QWidget* m_tabSheet;
    QWidget* m_tabDetails;
    QWidget* m_tabHistory;
    SheetEditor* m_editor;
    IconView* m_statusIcon;
    QLabel* m_status;
    Button* m_show;
    QWidget* m_viewActions;
    QWidget* m_editActions;
    QWidget* m_editBar = nullptr;
    SegmentedControl* m_editView = nullptr;
    QLabel* m_dropText = nullptr;
    Button* m_clickMenu = nullptr;
    SheetPitchButton* m_pitch = nullptr;
    EditMode m_textMode = EditMode::Text;
    QLabel* m_detailsHint = nullptr;
    NoteWorkspace* m_visual = nullptr;
    SheetDocument* m_doc = nullptr;
    DocState m_editBase;
    bool m_docSaved = false;
    bool m_syncingEditor = false;
    QPlainTextEdit* m_description;
    QLineEdit* m_author;
    QLineEdit* m_tags;
    QLabel* m_thumb;
    Button* m_removeThumb;
    QLabel* m_facts;
    CheckBox* m_keys88 = nullptr;
    QLabel* m_collectionChips;
    QVBoxLayout* m_versionList;
    SheetEditor* m_compareOld;
    SheetEditor* m_compareNew;
    QLabel* m_compareTitle;
    Button* m_restoreVersion;
    QWidget* m_compareBox;
    QString m_versionId;

    QString m_id;
    QString m_baseName, m_baseText;
    bool m_dirty = false;
    bool m_editing = false;
    bool m_loading = false;
    int m_issuePos = -1;
    QString m_cleanNote;
    QTimer m_cleanTimer;
    QTimer m_validate;
    QTimer m_autoSave;
    QTimer m_recovery;
    QTimer m_rebuild;
};

class CollectionsPage : public Page {
    Q_OBJECT
public:
    CollectionsPage();
    void activated() override { rebuild(); }
    QString currentId() const { return m_current; }
    void select(const QString& id);
    QString createCollection(const QString& name = {});
    void setQuery(const QString& q);
    QStringList visibleCollections() const { return m_visibleCollections; }
    QStringList visibleSheets() const { return m_visibleSheets; }
    static constexpr int kListMin = 240;
    static constexpr int kListStacked = 360;
protected:
    void resizeEvent(QResizeEvent* e) override;
private:
    void fitLists();
    void rebuild();
    void rebuildSheets();
    void addSheets();
    bool sheetMatches(const SheetEntry& e) const;
    QLineEdit* m_search;
    QLabel* m_searchCount = nullptr;
    QString m_query;
    QStringList m_visibleCollections, m_visibleSheets;
    QVBoxLayout* m_collections;
    QVBoxLayout* m_sheets;
    QLabel* m_title;
    QLabel* m_meta;
    QWidget* m_actions;
    Button* m_add;
    Button* m_clearImports;
    ResponsiveRow* m_row;
    QScrollArea* m_collectionScroll;
    QScrollArea* m_sheetScroll;
    QString m_current, m_shown;
    QTimer m_rebuild;
};

class HistoryPage : public Page {
    Q_OBJECT
public:
    HistoryPage();
    void activated() override { rebuild(); }
    void setQuery(const QString& q);
    void setSheetFilter(const QString& sheetKey);
    int shownCount() const { return m_shown; }
private:
    void rebuild();
    QLineEdit* m_search;
    Dropdown* m_sheet;
    Dropdown* m_sort;
    Button* m_clear;
    QVBoxLayout* m_list;
    QLabel* m_count;
    QStringList m_sheetKeys;
    QString m_query, m_sheetFilter;
    int m_limit = 100;
    int m_shown = 0;
    QTimer m_rebuild;
};

class StatisticsPage : public Page {
    Q_OBJECT
public:
    StatisticsPage();
    void activated() override { rebuild(); }
private:
    void rebuild();
    void buildAnalysis();
    QVBoxLayout* m_content;
    QTimer m_rebuild;
};

class ThemeEditor;
class ThemesPage : public QWidget {
    Q_OBJECT
public:
    ThemesPage(QWidget* parent = nullptr);
    QWidget* syntaxSection() const { return m_syntax; }
    ThemeEditor* editor() const { return m_editor; }
    void editTheme(const QString& id);
    bool creatorOpen() const;
    void closeCreator();
    bool canCloseEditor();
    bool editorDirty() const;
    bool saveCreator(bool use);
    void setDraftColor(const QString& token, const QColor& c);
    void setDraftName(const QString& name);
    void setDraftNoteColor(int role, const QColor& c);
    bool deleteTheme(const QString& id, bool ask = true);
    bool renameTheme(const QString& id, const QString& name = {});
    QString duplicateTheme(const QString& id);
    bool exportTheme(const QString& id, const QString& path = {});
    QStringList importThemeFiles(const QStringList& paths = {});
    std::function<int(const QString& themeName)> askUnsaved;
    std::function<int(const QString& themeName)> askImportConflict;
protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void hideEvent(QHideEvent* e) override;
private:
    void rebuildCards();
    void showEditor(bool on);
    void reveal(QWidget* w);
    QVBoxLayout* m_body;
    QWidget* m_syntax = nullptr;
    QWidget* m_gallery = nullptr;
    QWidget* m_motion = nullptr;
    QWidget* m_dropHint = nullptr;
    QLabel* m_count = nullptr;
    ResponsiveGrid* m_grid;
    ThemeEditor* m_editor = nullptr;
};

class SettingsPage : public Page {
    Q_OBJECT
public:
    SettingsPage();
    ~SettingsPage() override;
    void reveal(const QString& setting);
    SettingRow* triggerRow() const { return m_triggerRow; }
    SettingRow* pauseRow() const { return m_pauseRow; }
    static QStringList categoryKeys();
    void showCategory(const QString& key);
    QString category() const { return m_category; }
    QString categoryOf(QWidget* w) const;
    ThemesPage* themes() const { return m_themes; }
protected:
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
private:
    void place(const QString& category, QWidget* group);
    void rebuildLayouts();
    void rebuildSheetConfig();
    QHash<QString, QWidget*> m_categories;
    QHash<QString, QAbstractButton*> m_chips;
    QWidget* m_categoryHost = nullptr;
    QWidget* m_navSlot = nullptr;
    QHBoxLayout* m_navFrame = nullptr;
    QWidget* m_nav = nullptr;
    ThemesPage* m_themes = nullptr;
    void placeNav();
    QString m_category = QStringLiteral("playback");
    SettingRow* m_pauseRow = nullptr;
    QVBoxLayout* m_layoutList = nullptr;
    SettingRow* m_sheetConfigRow = nullptr;
    Button* m_sheetKeep = nullptr;
    Button* m_sheetForget = nullptr;
    Dropdown* m_newSheetDefaults = nullptr;
    QStringList m_defaultsKeys;
    QTimer m_rebuildSoon;
    void rebuildBackups();
    void rebuildExtensions();
    void rebuildProfiles();
    void rebuildPresets();
    void rebuildRepeaterKeys();
    SettingRow* m_triggerRow;
    QVBoxLayout* m_presetList = nullptr;
    QWidget* m_repeaterKeys = nullptr;
    QList<QWidget*> m_repeaterRows;
    SettingRow* m_restartRow;
    QHash<QString, QWidget*> m_anchors;
    QVBoxLayout* m_backupList;
    QVBoxLayout* m_extensionList;
    QVBoxLayout* m_profileList;
    QWidget* m_profileEditor;
    std::function<void(const QString&)> m_restore;
};

class NoteWorkspace;
class ViewerPage : public Page {
    Q_OBJECT
public:
    ViewerPage();
    void activated() override;
    NoteWorkspace* workspace() const { return m_workspace; }
private:
    NoteWorkspace* m_workspace;
};

class PianoKeyboard;
class PianoVisualizerPage : public Page {
    Q_OBJECT
public:
    PianoVisualizerPage();
    void activated() override;
    PianoKeyboard* piano() const { return m_piano; }
    void showLook();
private:
    void refresh();
    void dress();
    void playOrPause();
    class PianoStage* m_stage = nullptr;
    PianoKeyboard* m_piano = nullptr;
    ElidedLabel* m_name = nullptr;
    ElidedLabel* m_where = nullptr;
    class StageButton* m_sound = nullptr;
    class StageButton* m_pause = nullptr;
    class StageButton* m_look = nullptr;
    class StageButton* m_floater = nullptr;
    QPointer<class LookPanel> m_panel;
    Button* m_start = nullptr;
    NumberField* m_bpm = nullptr;
    QLabel* m_bpmLabel = nullptr;
    QLabel* m_speed = nullptr;
    Button* m_speedReset = nullptr;
};

class HumanizerPage : public Page {
    Q_OBJECT
public:
    explicit HumanizerPage(bool compact = false);
    ~HumanizerPage() override;
    void activated() override;
    bool showingAutomatic() const;
    bool showingNaturalMode() const;
    void showAutomatic(bool automatic);
    void showNaturalMode();
    void showNatural();
protected:
    void showEvent(QShowEvent* e) override;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
