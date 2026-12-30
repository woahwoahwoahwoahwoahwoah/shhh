#pragma once
#include <QString>

namespace YouTube {

struct Media {
    QString path, sound;
    QString title, address;
    double seconds = 0;
    bool isNull() const { return path.isEmpty(); }
};

namespace Shelf {
QString folder();
QString newFolder();
QString folderOf(const QString& path);
inline bool ours(const QString& path) { return !folderOf(path).isEmpty(); }
QString nameFor(const QString& title, const QString& id);
bool note(const Media& media);
Media at(const QString& path);
bool used(const QString& path);
void drop(const QString& path);
void dropUnused(const QString& path);
void letVideoGo(const QString& path);
void tidy();

class Hold {
public:
    Hold() = default;
    ~Hold() { reset(); }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
    void reset(const QString& path = {});
    QString folder() const { return m_folder; }
private:
    QString m_folder;
};
}

}
