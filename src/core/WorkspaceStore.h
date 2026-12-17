#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QVector>

// The arrangement of shhh's window, kept in workspace.json:
//   layouts   named arrangements the user saved (window size and place, sidebar, floating
//             viewer, dashboard sections, panels shown) to switch between in one step;
//   session   the last arrangement plus what was open (sheet, sheet windows, viewer
//             position), restored at start when "Restore the previous session" is on.
// The main window decides what goes into a layout (MainWindow::captureLayout); this only
// stores them, so an unknown key in a file written by a newer shhh is kept, not lost.
struct SavedLayout {
    QString name;
    QDateTime saved;
    QJsonObject layout;
};

class WorkspaceStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static constexpr int kMaxLayouts = 20;
    static WorkspaceStore& instance();

    const QVector<SavedLayout>& layouts() const { return m_layouts; }
    const SavedLayout* find(const QString& name) const;
    // Saves under this name (replacing a layout with the same name). Returns the name used.
    QString saveLayout(const QString& name, const QJsonObject& layout, QString* error = nullptr);
    bool renameLayout(const QString& from, const QString& to, QString* error = nullptr);
    bool removeLayout(const QString& name);
    QString uniqueName(const QString& base) const;

    QJsonObject session() const { return m_session; }
    void setSession(const QJsonObject& session);
    void reload();

signals:
    void changed();

private:
    WorkspaceStore();
    bool write() const;
    QVector<SavedLayout> m_layouts;
    QJsonObject m_session;
};
