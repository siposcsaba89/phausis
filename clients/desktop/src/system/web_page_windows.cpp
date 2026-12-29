#include <system/web_page.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <type_traits>
#include <windows.h>
#include <winhttp.h>

namespace desktop::system
{
namespace
{
struct Closer
{
    void operator()(HINTERNET handle) const { WinHttpCloseHandle(handle); }
};
using Handle = std::unique_ptr<std::remove_pointer_t<HINTERNET>, Closer>;

constexpr int STEP_MILLISECONDS = 5000;

std::unexpected<model::Error> failed(const char * step)
{
    return std::unexpected(model::Error{model::ErrorCode::IoFailure, std::string(step) + " failed, error " + std::to_string(GetLastError())});
}

bool setNumber(const Handle & request, DWORD option, DWORD value)
{
    return WinHttpSetOption(request.get(), option, &value, sizeof(value)) != FALSE;
}
}

model::Result<std::string> readWebPage(const std::string & address)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(WEB_PAGE_SECONDS);
    const std::wstring wide(address.begin(), address.end());
    std::array<wchar_t, 256> host{};
    std::array<wchar_t, 1024> path{};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host.data();
    parts.dwHostNameLength = DWORD(host.size());
    parts.lpszUrlPath = path.data();
    parts.dwUrlPathLength = DWORD(path.size());
    if (!WinHttpCrackUrl(wide.c_str(), DWORD(wide.size()), 0, &parts))
        return failed("Reading the address");
    if (parts.nScheme != INTERNET_SCHEME_HTTPS)
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "the address is not https"});

    const Handle session(WinHttpOpen(L"PixelLight", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session || !WinHttpSetTimeouts(session.get(), STEP_MILLISECONDS, STEP_MILLISECONDS, STEP_MILLISECONDS, STEP_MILLISECONDS))
        return failed("Opening WinHTTP");
    const Handle connection(WinHttpConnect(session.get(), host.data(), parts.nPort, 0));
    if (!connection)
        return failed("Connecting");
    const Handle request(WinHttpOpenRequest(connection.get(), L"GET", path.data(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE));
    if (!request || !setNumber(request, WINHTTP_OPTION_DISABLE_FEATURE, WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION) ||
        !setNumber(request, WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP) ||
        !setNumber(request, WINHTTP_OPTION_MAX_HTTP_AUTOMATIC_REDIRECTS, 5) ||
        !setNumber(request, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, STEP_MILLISECONDS))
        return failed("Preparing the request");
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        return failed("The request");
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
            WINHTTP_NO_HEADER_INDEX))
        return failed("Reading the answer");
    if (status != HTTP_STATUS_OK)
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the server has answered " + std::to_string(status)});

    std::string text;
    std::array<char, 4096> part;
    for (;;)
    {
        DWORD count = 0;
        if (!WinHttpReadData(request.get(), part.data(), DWORD(part.size()), &count))
            return failed("Reading the answer");
        if (count == 0)
            return text;
        if (text.size() + count > LONGEST_WEB_PAGE || std::chrono::steady_clock::now() > end)
            return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the answer took too long or was too long"});
        text.append(part.data(), count);
    }
}
}
