#include "dng_sdk.h"

#include <mutex>
#include <dng_globals.h>
#include <dng_xmp_sdk.h>

namespace rawio
{
namespace
{
std::mutex g_mutex;
int g_users = 0;
}

DngSdk::DngSdk()
{
    const std::lock_guard lock(g_mutex);
    if (g_users == 0)
    {
        gDNGShowTimers = false;
        gPrintAsserts = false;
        try
        {
            dng_xmp_sdk::InitializeSDK();
        }
        catch (...)
        {
            return;
        }
    }
    ++g_users;
    m_is_running = true;
}

DngSdk::~DngSdk()
{
    const std::lock_guard lock(g_mutex);
    if (m_is_running && --g_users == 0)
        dng_xmp_sdk::TerminateSDK();
}
}
