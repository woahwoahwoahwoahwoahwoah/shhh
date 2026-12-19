#pragma once
#include <QImage>
#include <QPair>
#include <QString>
#include <QVector>
#include <cstdint>
#include <memory>
#include <vector>

namespace Video {

struct Picture {
    int width = 0, height = 0;
    double time = 0;
    int top = 0, bottom = 0;
    std::vector<std::uint8_t> pixels;
    bool isNull() const { return width <= 0 || pixels.empty(); }
    int stride() const { return width * 4; }
    const std::uint8_t* row(int y) const { return pixels.data() + size_t(y) * size_t(stride()); }
    QImage image() const;
};

class File {
public:
    File();
    ~File();
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    bool open(const QString& path, QString* error);
    void close();
    bool isOpen() const;
    int width() const;
    int height() const;
    double fps() const;
    double seconds() const;
    QString format() const;
    bool next(Picture* out, int top = 0, int bottom = -1, QString* error = nullptr);
    bool nextRows(Picture* out, const QVector<QPair<int, int>>& rows, QString* error = nullptr);
    bool at(double seconds, Picture* out, QString* error = nullptr);
    bool ahead(double seconds, Picture* out, QString* error = nullptr);
    bool seek(double seconds);

private:
    struct Reader;
    std::unique_ptr<Reader> d;
};

}
