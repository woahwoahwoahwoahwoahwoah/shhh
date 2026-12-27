#pragma once
#include "ScoreImportView.h"
#include "core/library/MuseScoreLink.h"
#include "ui/pages/Page.h"

#include <functional>

class QLabel;
class Card;
class ImportHistory;

class LibreScorePage : public Page {
    Q_OBJECT
public:
    LibreScorePage();
    void activated() override;

    enum class View { Start, File };
    View view() const { return m_view; }
    void openFile(const QString& path);
    void chooseFile();
    void closeFile();
    ScoreImportView* importView() const { return m_import; }
    QString lastSheet() const { return m_lastSheet; }
    QStringList historySheets() const;

    std::function<bool()> askBrowser;
    std::function<void(const QString& message)> sayNoPermission;

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    QWidget* buildStart();
    QWidget* buildDownload();
    void updateDownload(const QString& message = {});
    void download();
    void cancelDownload();
    void downloaded(bool ok);
    bool showExisting(const MuseScoreLink& link);
    void showView(View v);
    void saved(const QString& id, bool play);
    void refreshResult();

    View m_view = View::Start;
    QWidget* m_start = nullptr;
    QWidget* m_file = nullptr;
    QWidget* m_drop = nullptr;
    QLineEdit* m_url = nullptr;
    Button* m_downloadButton = nullptr;
    Button* m_openDownload = nullptr;
    bool m_linked = false;
    QLabel* m_downloadStatus = nullptr;
    bool m_downloading = false;
    Card* m_result = nullptr;
    QLabel* m_resultText = nullptr;
    ImportHistory* m_history = nullptr;
    ScoreImportView* m_import = nullptr;
    QString m_lastSheet, m_lastFile;
};
