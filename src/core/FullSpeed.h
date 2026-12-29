#pragma once

class FullSpeed {
public:
    explicit FullSpeed(bool exactTimer = false);
    ~FullSpeed();
    FullSpeed(const FullSpeed&) = delete;
    FullSpeed& operator=(const FullSpeed&) = delete;

    static bool on();
    static bool exactTimer();

private:
    const bool m_exactTimer;
};
