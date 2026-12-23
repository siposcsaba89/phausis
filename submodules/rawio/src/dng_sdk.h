#pragma once

namespace rawio
{
/// The XMP library of the DNG SDK is started by the first object of the process and stopped by the last one.
class DngSdk
{
public:
    DngSdk();
    ~DngSdk();
    DngSdk(const DngSdk &) = delete;
    DngSdk & operator=(const DngSdk &) = delete;

    bool isRunning() const { return m_is_running; }
private:
    bool m_is_running = false;
};
}
