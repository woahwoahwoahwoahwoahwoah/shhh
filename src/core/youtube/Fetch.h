#pragma once
#include "Formats.h"
#include "Link.h"
#include "Program.h"
#include "Shelf.h"
#include "Tools.h"
#include "core/transcribe/Steps.h"

namespace YouTube {

class Fetch : public Transcribe::Steps {
    Q_OBJECT
public:
    enum Step { Check, Look, Download, Prepare };
    static constexpr int kSteps = 4;
    static QString stepTitle(Step step, Want want);

    explicit Fetch(Want want, QObject* parent = nullptr);
    ~Fetch() override;

    bool start(const Link& link, QString* error);
    const Link& link() const { return m_link; }
    Want want() const { return m_want; }
    const Media& media() const { return m_media; }
    const Trouble& trouble() const { return m_trouble; }
    QString videoTitle() const;
    QString newer() const { return m_newer; }
    static Fetch* current();
    static QString report();
    static QString reportFile();

private:
    struct Round { bool plainAddresses = false; };
    void work() override;
    void ended() override;
    Trouble attempt(const Round& round);
    Trouble look(const Round& round, QJsonObject* info);
    Trouble download(const Round& round);
    Trouble prepare();
    Trouble convert(const QStringList& arguments, const QString& to, const QString& doing, double seconds, double* reached);
    Trouble blame(const Ended& e, const QString& program);
    QStringList usual(const Round& round) const;
    Ended ask(const Program& program, const QString& what);
    void say(const QString& line);
    void writeReport() const;
    void begin(Step step, const QString& detail = {});

    const Want m_want;
    Link m_link;
    Tools m_tools;
    Media m_media;
    Trouble m_trouble;
    Choice m_choice;
    QString m_newer;
    QString m_folder, m_parts, m_info;
    QStringList m_files;
    QStringList m_log;
    QString m_title;
    int m_at = 0;
};

}
