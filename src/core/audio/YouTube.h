#pragma once
#include <QString>
#include <QUrl>
#include <functional>

class QObject;

// YouTube links for Audio Reader. YouTube's terms don't allow downloading a video or pulling out its
// sound, so shhh never does: it reads the link, asks YouTube's public lookup (oEmbed) whether the
// video is there and what it's called, and plays it where it's meant to play — on YouTube, in your
// browser — while SoundListener hears what the PC plays, as a microphone would.
namespace YouTube {

struct Link {
    QString id;              // the video: 11 letters, digits, - and _
    int start = 0;           // seconds into it, when the link says (t=1m30s)
    bool isValid() const { return !id.isEmpty(); }
    QUrl watchUrl() const;   // the video's own page (nothing else of the link is kept: no playlist, no tracking)
};

// The video a link points to: youtube.com/watch?v=…, youtu.be/…, /shorts/…, /live/…, /embed/…, on
// www., m. and music. — with or without https://. Else an invalid Link, and why in `error`.
Link parse(const QString& text, QString* error = nullptr);
bool looksLikeLink(const QString& text);   // a web address at all (for a paste anywhere on the page)

struct Info {
    Link link;
    QString title, channel;
    enum class Status { Found, NotFound, Private, Offline, Busy } status = Status::Offline;
    QString problem;         // in plain words, unless Found
    bool found() const { return status == Status::Found; }
};
// What a reply of YouTube's lookup means (its HTTP status: 0 when there was none).
Info interpret(const Link& link, int httpStatus, const QByteArray& body);

// Asks YouTube, without holding shhh up; `done` is called on `context`'s thread (not if it's gone).
// Only the video's id is sent.
void lookUp(const Link& link, QObject* context, const std::function<void(const Info&)>& done);
// The web request itself: replaceable in tests. Returns the HTTP status (0: no answer).
extern std::function<int(const QString& host, const QString& pathAndQuery, QByteArray* body)> fetch;

} // namespace YouTube
