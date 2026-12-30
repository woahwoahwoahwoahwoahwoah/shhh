#pragma once
#include "CompactView.h"

#include <QJsonObject>
#include <QTimer>
#include <functional>

class AudioReaderPage;
class HumanizerPage;
class LibraryList;
class LibraryPage;
class QStackedWidget;
class QVBoxLayout;
class SheetBox;
class Slider;
class TargetPicker;
class YouTubeRow;
namespace TranscribeUi { class DropZone; class ProgressLine; }

class CompactLibrary : public CompactPage {
    Q_OBJECT
public:
    CompactLibrary(LibraryPage* page, const std::function<void()>& played, QWidget* parent = nullptr);
    void refresh() override;
    LibraryList* list() const { return m_list; }
private:
    LibraryPage* m_page;
    LibraryList* m_list;
};

class CompactConfig : public CompactPage {
    Q_OBJECT
public:
    explicit CompactConfig(QWidget* parent = nullptr);
    void refresh() override;
    HumanizerPage* page() const { return m_page; }
private:
    HumanizerPage* m_page = nullptr;
};

class CompactTranscribe : public CompactPage {
    Q_OBJECT
public:
    CompactTranscribe(AudioReaderPage* reader, const std::function<void()>& played, QWidget* parent = nullptr);
    void refresh() override;
protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
private:
    QWidget* buildStart();
    QWidget* buildProgress();
    QWidget* buildResult();
    void showStart();
    void showProgress();
    void showResult();
    void showRecent();
    void showSheet();
    void showTime();
    void listen();
    void load();
    void playSheet(const QString& id);
    struct Spot { double at; int start, length; };
    AudioReaderPage* m_reader;
    std::function<void()> m_played;
    QStackedWidget* m_views;
    QTimer m_tick;
    TranscribeUi::DropZone* m_drop;
    Button* m_choose;
    YouTubeRow* m_link;
    Dropdown* m_engine;
    QLabel* m_engineNote;
    QLabel* m_recentTitle;
    QVBoxLayout* m_recent;
    QString m_recentShown;
    QLabel* m_file;
    QLabel* m_percent;
    TranscribeUi::ProgressLine* m_bar;
    QLabel* m_step;
    QLabel* m_elapsed;
    QLabel* m_error;
    Button* m_cancel;
    Button* m_again;
    Button* m_renew;
    Button* m_details;
    Button* m_leave;
    QLabel* m_name;
    QLabel* m_meta;
    QLabel* m_check;
    QWidget* m_checkRow;
    SheetBox* m_draft;
    SheetBox* m_sheet;
    QJsonObject m_timing;
    QVector<Spot> m_spots;
    size_t m_sheetKey = 0;
    int m_marked = -1;
    int m_heardAs = -1;
    bool m_kept = false;
    IconButton* m_listen;
    Slider* m_place;
    QLabel* m_time;
    Button* m_load;
    Button* m_save;
};

class CompactSettings : public CompactPage {
    Q_OBJECT
public:
    explicit CompactSettings(QWidget* parent = nullptr);
    void refresh() override;
private:
    Toggle* m_everywhere;
    QWidget* m_targetRow;
    TargetPicker* m_target;
    Toggle* m_autoResume;
};
