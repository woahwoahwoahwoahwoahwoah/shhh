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
    static void showToNewUser(QWidget* parent);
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

class UpdateDialog : public QDialog {
    Q_OBJECT
public:
    UpdateDialog(const Updates::Release& r, QWidget* parent = nullptr);
    static void showFor(QWidget* parent, const Updates::Release& r);
};
