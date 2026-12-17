#pragma once
#include <QImage>
#include <QPair>
#include <QString>
#include <QVector>
#include <cstdint>
#include <memory>
#include <vector>

// Pictures out of a video, by Windows' own decoders (the video engine is given decoded pictures: it
// doesn't decode). Used from one thread at a time.
namespace Video {

// One decoded picture. Only the rows that were asked for are converted to color: reading a few
// rows of a video is several times faster than turning every picture into an image.
struct Picture {
    int width = 0, height = 0;
    double time = 0;                  // when it's shown, seconds from the start of the video
    int top = 0, bottom = 0;          // rows [top, bottom) of `pixels` hold this picture
    std::vector<std::uint8_t> pixels; // RGBA, top row first, width × height
    bool isNull() const { return width <= 0 || pixels.empty(); }
    int stride() const { return width * 4; }
    const std::uint8_t* row(int y) const { return pixels.data() + size_t(y) * size_t(stride()); }
    QImage image() const;             // the whole picture, copied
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
    double fps() const;               // as the file says it; pictures carry their own times
    double seconds() const;           // 0: the file doesn't say
    QString format() const;           // "H.264"
    // The next picture, its rows [top, bottom) in color (bottom < 0: all of them). False at the end
    // or on an error (`error` is empty at the end).
    bool next(Picture* out, int top = 0, int bottom = -1, QString* error = nullptr);
    // The same, for rows here and there: each [top, bottom).
    bool nextRows(Picture* out, const QVector<QPair<int, int>>& rows, QString* error = nullptr);
    // The picture shown at a time.
    bool at(double seconds, Picture* out, QString* error = nullptr);
    // The picture shown at a later time, by reading on to it (playing: no jump).
    bool ahead(double seconds, Picture* out, QString* error = nullptr);
    // Reading goes on from (about) there: from the last full picture before it.
    bool seek(double seconds);

private:
    struct Reader;
    std::unique_ptr<Reader> d;
};

} // namespace Video
