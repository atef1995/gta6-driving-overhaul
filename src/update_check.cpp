#include "update.h"

#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <thread>

namespace drivingoverhaul {
namespace {

std::atomic<bool> g_checked{false};
std::atomic<bool> g_available{false};
std::string g_tag;
std::thread g_thread;

std::string httpGetLatestRelease() {
    constexpr wchar_t kHost[] = L"api.github.com";
    constexpr wchar_t kPath[] =
        L"/repos/atef1995/gta6-driving-overhaul/releases/latest";

    HINTERNET session = WinHttpOpen(
        L"DrivingOverhaul/0.1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        return {};

    WinHttpSetTimeouts(session, 3000, 3000, 3000, 3000);

    HINTERNET connection = WinHttpConnect(session, kHost,
                                          INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection) {
        WinHttpCloseHandle(session);
        return {};
    }

    HINTERNET request = WinHttpOpenRequest(
        connection, L"GET", kPath, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) {
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return {};
    }

    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirects,
                     sizeof(redirects));

    const wchar_t* headers =
        L"User-Agent: DrivingOverhaul\r\n"
        L"Accept: application/vnd.github+json\r\n";
    std::string body;
    if (WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L),
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, nullptr)) {
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available) ||
                available == 0)
                break;
            const std::size_t oldSize = body.size();
            body.resize(oldSize + available);
            DWORD read = 0;
            if (!WinHttpReadData(request, body.data() + oldSize, available,
                                 &read) ||
                read == 0) {
                body.resize(oldSize);
                break;
            }
            body.resize(oldSize + read);
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return body;
}

void worker() {
    const std::string json = httpGetLatestRelease();
    const std::string tag = tagFromReleaseJson(json);
    if (!tag.empty() && isNewer(tag, kCurrentVersion)) {
        g_tag = tag;
        g_available.store(true, std::memory_order_release);
    }
    g_checked.store(true, std::memory_order_release);
}

}  // namespace

void startUpdateCheck() {
    if (g_thread.joinable())
        return;
    g_thread = std::thread(worker);
}

bool updateCheckFinished() {
    return g_checked.load(std::memory_order_acquire);
}

bool updateAvailable() {
    return g_available.load(std::memory_order_acquire);
}

const char* updateTag() {
    return g_tag.c_str();
}

void stopUpdateCheck() {
    if (g_thread.joinable())
        g_thread.join();
}

}  // namespace drivingoverhaul
