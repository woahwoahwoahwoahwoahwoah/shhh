#pragma once

class QProcess;

class ProcessGroup {
public:
    ProcessGroup() = default;
    ~ProcessGroup() { close(); }
    ProcessGroup(const ProcessGroup&) = delete;
    ProcessGroup& operator=(const ProcessGroup&) = delete;

    void prepare(QProcess* process, bool gently = false);
    void adopt(QProcess* process);
    void end();
    void close();

private:
    void* m_job = nullptr;
};
