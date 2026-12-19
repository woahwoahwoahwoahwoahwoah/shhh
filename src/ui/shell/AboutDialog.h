#pragma once
#include "core/Updates.h"

#include <QDialog>
#include <QVector>

class Button;
class QLabel;
class QLineEdit;
class QListWidget;
class QStackedWidget;
class QTextBrowser;
class TabBar;

class AboutDialog : public QDialog {
    Q_OBJECT
public:
    enum Section { About, HowToUse, WhatsNew };
    explicit AboutDialog(Section open = About, QWidget* parent = nullptr);
    static void showFor(QWidget* parent, Section open = About);
    void showSection(Section s);
    static void remember(const Updates::Result& r);
private:
    QWidget* aboutPage();
    QWidget* guidePage();
    QWidget* newsPage();
    void showTopics();
    void showUpdate();
    TabBar* m_tabs = nullptr;
    QStackedWidget* m_pages = nullptr;
    QLineEdit* m_search = nullptr;
    QListWidget* m_categories = nullptr;
    QTextBrowser* m_guide = nullptr;
    QLabel* m_update = nullptr;
    Button* m_check = nullptr;
};

class GetStartedDialog : public QDialog {
    Q_OBJECT
public:
    explicit GetStartedDialog(QWidget* parent = nullptr);
    static void showFor(QWidget* parent);
    int page() const { return m_page; }
    int pageCount() const;
    void go(int page);
protected:
    void done(int result) override;
private:
    int m_page = 0;
    QLabel* m_kicker = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_body = nullptr;
    QLabel* m_dots = nullptr;
    Button* m_back = nullptr;
    Button* m_next = nullptr;
};

class UpdateDialog : public QDialog {
    Q_OBJECT
public:
    UpdateDialog(const Updates::Release& r, QWidget* parent = nullptr);
    static void showFor(QWidget* parent, const Updates::Release& r);
};
