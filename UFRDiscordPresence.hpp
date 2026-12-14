#ifndef UFR_DISCORD_PRESENCE_HPP
#define UFR_DISCORD_PRESENCE_HPP

// Official Discord Rich Presence for the iOS package running under PlayCover.
// The Windows client uses the Discord Social SDK with application
// 1461154307171811401 and sends only the activity name, role details, level /
// server state, and optional server-authored buttons.  This module implements
// that same local Discord IPC wire format without loading a Windows binary and
// without making the game's main thread wait on Discord.

#import <Foundation/Foundation.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace UFRDiscordPresenceV1 {

inline constexpr const char* kOfficialApplicationID = "1461154307171811401";
inline constexpr const char* kOfficialGameName = "Arknights: Endfield";

struct Button {
    std::string label;
    std::string url;
};

struct Config {
    bool enabled = true;
    std::string details;
    std::string state;
    std::array<Button, 2> buttons{};
};

using LogFn = void (*)(const char*, ...);

inline std::string ComposeState(const std::string& level, const std::string& server)
{
    if (!level.empty() && !server.empty()) return "Lv." + level + " | " + server;
    if (!level.empty()) return "Lv." + level;
    return server;
}

namespace detail {

inline std::atomic<bool> g_running{false};
inline std::atomic<bool> g_stop{false};
inline std::atomic<bool> g_connected{false};
inline std::atomic<bool> g_threadFinished{true};
inline std::atomic<int> g_socket{-1};
inline std::atomic<bool> g_allowStatusWrite{true};
inline std::atomic<uint64_t> g_activitiesSent{0};
inline std::atomic<uint64_t> g_connectAttempts{0};
inline std::atomic<uint64_t> g_activityVersion{0};
inline std::atomic<uint64_t> g_appliedActivityVersion{0};

inline pthread_t g_thread{};
inline Config g_config{};
inline LogFn g_log = nullptr;
inline std::string g_lastError;
inline std::string g_socketPath;
inline std::mutex* g_statusMutex = new std::mutex;
inline std::mutex* g_configMutex = new std::mutex;
#if defined(UFR_DISCORD_PRESENCE_TESTING)
inline std::string g_testSocketOverride;
inline std::atomic<bool> g_testBlockSleep{false};
inline std::atomic<bool> g_testSleepEntered{false};
#endif

inline void Log(const char* fmt, ...)
{
    if (!g_log || g_stop.load(std::memory_order_acquire)) return;
    char buf[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    g_log("%s", buf);
}

inline Config SnapshotConfig()
{
    std::lock_guard<std::mutex> lock(*g_configMutex);
    return g_config;
}

inline void SetStatus(const char* state, const char* error, const char* socketPath)
{
    if (!g_allowStatusWrite.load(std::memory_order_acquire)) return;
    const Config config = SnapshotConfig();
    @autoreleasepool {
        std::lock_guard<std::mutex> lock(*g_statusMutex);
        if (error && *error) g_lastError = error;
        else g_lastError.clear();
        if (socketPath) g_socketPath = socketPath;

        NSString* stateString = state ? [NSString stringWithUTF8String:state] : @"";
        NSString* errorString = g_lastError.empty() ? @""
            : ([NSString stringWithUTF8String:g_lastError.c_str()] ?: @"invalid UTF-8 error");
        NSString* socketString = g_socketPath.empty() ? @""
            : ([NSString stringWithUTF8String:g_socketPath.c_str()] ?: @"");
        NSString* details = config.details.empty() ? @""
            : ([NSString stringWithUTF8String:config.details.c_str()] ?: @"");
        NSString* activityState = config.state.empty() ? @""
            : ([NSString stringWithUTF8String:config.state.c_str()] ?: @"");

        NSDictionary* status = @{
            @"enabled": @(config.enabled),
            @"state": stateString ?: @"",
            @"connected": @(g_connected.load(std::memory_order_acquire)),
            @"applicationId": @(kOfficialApplicationID),
            @"gameName": @(kOfficialGameName),
            @"details": details ?: @"",
            @"activityState": activityState ?: @"",
            @"socketPath": socketString ?: @"",
            @"activitiesSent": @(g_activitiesSent.load(std::memory_order_acquire)),
            @"connectAttempts": @(g_connectAttempts.load(std::memory_order_acquire)),
            @"lastError": errorString ?: @"",
            @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
        };
        NSData* data = [NSJSONSerialization dataWithJSONObject:status
                                                       options:NSJSONWritingPrettyPrinted
                                                         error:nil];
        if (!data) return;
        NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-discord.status.json"];
        [data writeToFile:path options:NSDataWritingAtomic error:nil];
    }
}

inline void AppendJSONString(std::string& out, const std::string& value)
{
    static constexpr char hex[] = "0123456789abcdef";
    out.push_back('"');
    for (unsigned char ch : value) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    out += "\\u00";
                    out.push_back(hex[ch >> 4]);
                    out.push_back(hex[ch & 0x0f]);
                } else {
                    out.push_back((char)ch);
                }
                break;
        }
    }
    out.push_back('"');
}

inline size_t UTF8CharacterCount(const std::string& value, size_t cap)
{
    size_t count = 0;
    for (unsigned char ch : value) {
        if ((ch & 0xC0) != 0x80 && ++count > cap) return count;
    }
    return count;
}

inline bool ValidButton(const Button& button)
{
    const size_t labelLength = UTF8CharacterCount(button.label, 32);
    if (!labelLength || labelLength > 32 || button.url.size() > 512) return false;
    NSString* raw = [NSString stringWithUTF8String:button.url.c_str()];
    if (!raw || [raw rangeOfCharacterFromSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]].location != NSNotFound)
        return false;
    NSURLComponents* components = [NSURLComponents componentsWithString:raw];
    if (!components || !components.host.length || components.user.length || components.password.length)
        return false;
    return [components.scheme.lowercaseString isEqualToString:@"https"];
}

inline std::string ActivityJSON(const Config& config)
{
    std::string out = "{\"name\":";
    AppendJSONString(out, kOfficialGameName);
    if (!config.details.empty()) {
        out += ",\"details\":";
        AppendJSONString(out, config.details);
    }
    if (!config.state.empty()) {
        out += ",\"state\":";
        AppendJSONString(out, config.state);
    }

    std::vector<const Button*> buttons;
    for (const Button& button : config.buttons) {
        if (ValidButton(button)) buttons.push_back(&button);
    }
    if (!buttons.empty()) {
        out += ",\"buttons\":[";
        for (size_t i = 0; i < buttons.size(); ++i) {
            if (i) out.push_back(',');
            out += "{\"label\":";
            AppendJSONString(out, buttons[i]->label);
            out += ",\"url\":";
            AppendJSONString(out, buttons[i]->url);
            out.push_back('}');
        }
        out.push_back(']');
    }
    out.push_back('}');
    return out;
}

inline std::vector<uint8_t> EncodeFrame(uint32_t opcode, const std::string& payload)
{
    std::vector<uint8_t> frame(8 + payload.size());
    for (int i = 0; i < 4; ++i) {
        frame[i] = (uint8_t)((opcode >> (8 * i)) & 0xff);
        frame[4 + i] = (uint8_t)(((uint32_t)payload.size() >> (8 * i)) & 0xff);
    }
    if (!payload.empty()) memcpy(frame.data() + 8, payload.data(), payload.size());
    return frame;
}

inline std::string SetActivityPayload(pid_t pid, const std::string& activityJSON,
                                      const std::string& nonce)
{
    return "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(pid) +
           ",\"activity\":" + activityJSON + "},\"nonce\":" + [&] {
               std::string value;
               AppendJSONString(value, nonce);
               return value;
           }() + "}";
}

inline bool WaitReadable(int fd, int timeoutMs)
{
    const int stepMs = 100;
    int remaining = timeoutMs;
    while (remaining > 0) {
        if (g_stop.load(std::memory_order_acquire)) return false;
        struct pollfd pfd = {fd, POLLIN, 0};
        int wait = remaining < stepMs ? remaining : stepMs;
        int result = poll(&pfd, 1, wait);
        if (result > 0) return (pfd.revents & (POLLIN | POLLHUP | POLLERR)) != 0;
        if (result < 0 && errno != EINTR) return false;
        remaining -= wait;
    }
    return false;
}

inline bool ReadExact(int fd, void* data, size_t count, int timeoutMs)
{
    uint8_t* cursor = (uint8_t*)data;
    while (count) {
        if (!WaitReadable(fd, timeoutMs)) return false;
        ssize_t got = recv(fd, cursor, count, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return false;
        cursor += got;
        count -= (size_t)got;
    }
    return true;
}

inline bool WriteAll(int fd, const void* data, size_t count)
{
    const uint8_t* cursor = (const uint8_t*)data;
    while (count) {
        ssize_t wrote = send(fd, cursor, count, 0);
        if (wrote <= 0) {
            if (wrote < 0 && errno == EINTR) continue;
            return false;
        }
        cursor += wrote;
        count -= (size_t)wrote;
    }
    return true;
}

inline bool SendFrame(int fd, uint32_t opcode, const std::string& payload)
{
    std::vector<uint8_t> frame = EncodeFrame(opcode, payload);
    return WriteAll(fd, frame.data(), frame.size());
}

inline bool ReadFrame(int fd, std::string& payload, int timeoutMs)
{
    uint8_t header[8];
    if (!ReadExact(fd, header, sizeof(header), timeoutMs)) return false;
    uint32_t length = 0;
    for (int i = 0; i < 4; ++i) length |= (uint32_t)header[4 + i] << (8 * i);
    if (length > 256 * 1024) return false;
    payload.assign(length, '\0');
    return length == 0 || ReadExact(fd, payload.data(), length, timeoutMs);
}

inline void AddSocketDirectory(std::vector<std::string>& paths, std::set<std::string>& seen,
                               const char* directory)
{
    if (!directory || !*directory) return;
    std::string base(directory);
    while (base.size() > 1 && base.back() == '/') base.pop_back();
    for (int i = 0; i < 10; ++i) {
        std::string path = base + "/discord-ipc-" + std::to_string(i);
        if (seen.insert(path).second) paths.push_back(path);
    }
}

inline std::vector<std::string> SocketCandidates(void)
{
    std::vector<std::string> paths;
    std::set<std::string> seen;

#if defined(UFR_DISCORD_PRESENCE_TESTING)
    if (!g_testSocketOverride.empty()) {
        paths.push_back(g_testSocketOverride);
        return paths;
    }
#endif

    // The game runs in a macOS app sandbox.  Its TMPDIR is redirected, while
    // confstr still reports Discord's Darwin user-temp directory.  Connecting
    // to a POSIX socket is allowed by PlayCover's ipc-posix entitlement.
    char userTemp[4096] = {};
    if (confstr(_CS_DARWIN_USER_TEMP_DIR, userTemp, sizeof(userTemp)) > 0)
        AddSocketDirectory(paths, seen, userTemp);
    AddSocketDirectory(paths, seen, getenv("TMPDIR"));
    @autoreleasepool {
        AddSocketDirectory(paths, seen, [NSTemporaryDirectory() UTF8String]);
    }
    return paths;
}

inline int ConnectDiscord(std::string& connectedPath)
{
    for (const std::string& path : SocketCandidates()) {
        if (g_stop.load(std::memory_order_acquire)) return -1;
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        int noSignalPipe = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &noSignalPipe, sizeof(noSignalPipe));
        struct sockaddr_un address = {};
        address.sun_family = AF_UNIX;
        if (path.size() >= sizeof(address.sun_path)) { close(fd); continue; }
        memcpy(address.sun_path, path.c_str(), path.size() + 1);
        if (connect(fd, (struct sockaddr*)&address, sizeof(address)) == 0) {
            struct timeval receiveTimeout = {5, 0};
            struct timeval sendTimeout = {2, 0};
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &receiveTimeout, sizeof(receiveTimeout));
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &sendTimeout, sizeof(sendTimeout));
            connectedPath = path;
            return fd;
        }
        close(fd);
    }
    return -1;
}

inline bool Handshake(int fd)
{
    std::string handshake = "{\"v\":1,\"client_id\":\"";
    handshake += kOfficialApplicationID;
    handshake += "\"}";
    if (!SendFrame(fd, 0, handshake)) return false;
    std::string response;
    return ReadFrame(fd, response, 5000) && response.find("\"READY\"") != std::string::npos;
}

inline bool SendActivity(int fd, bool clear, const Config& config)
{
    std::string activity = clear ? "null" : ActivityJSON(config);
    const std::string nonce = clear ? "ufr-discord-clear" : "ufr-discord-set";
    if (!SendFrame(fd, 1, SetActivityPayload(getpid(), activity, nonce))) return false;
    std::string response;
    if (!ReadFrame(fd, response, 5000)) return false;
    return response.find("\"error\"") == std::string::npos;
}

inline void SleepInterruptible(unsigned seconds)
{
#if defined(UFR_DISCORD_PRESENCE_TESTING)
    if (g_testBlockSleep.load(std::memory_order_acquire)) {
        g_testSleepEntered.store(true, std::memory_order_release);
        while (g_testBlockSleep.load(std::memory_order_acquire)) usleep(10 * 1000);
    }
#endif
    for (unsigned elapsed = 0; elapsed < seconds * 10; ++elapsed) {
        if (g_stop.load(std::memory_order_acquire)) return;
        usleep(100 * 1000);
    }
}

inline void* ThreadMain(void*)
{
    @autoreleasepool {
        bool unavailableLogged = false;
        while (!g_stop.load(std::memory_order_acquire)) {
            std::string socketPath;
            g_connectAttempts.fetch_add(1, std::memory_order_relaxed);
            int fd = ConnectDiscord(socketPath);
            if (fd < 0) {
                if (!unavailableLogged) {
                    Log("[DISCORD] Discord desktop IPC not available; retrying");
                    SetStatus("waitingForDiscord", "Discord desktop IPC socket not found", "");
                    unavailableLogged = true;
                }
                SleepInterruptible(5);
                continue;
            }
            unavailableLogged = false;
            g_socket.store(fd, std::memory_order_release);
            SetStatus("handshaking", "", socketPath.c_str());

            if (!Handshake(fd)) {
                if (!g_stop.load(std::memory_order_acquire)) {
                    Log("[DISCORD] handshake failed socket=%s", socketPath.c_str());
                    SetStatus("handshakeFailed", "Discord handshake failed", socketPath.c_str());
                }
                g_socket.store(-1, std::memory_order_release);
                close(fd);
                SleepInterruptible(5);
                continue;
            }

            Config initialConfig = SnapshotConfig();
            uint64_t sentVersion = g_activityVersion.load(std::memory_order_acquire);
            if (SendActivity(fd, false, initialConfig)) {
                g_connected.store(true, std::memory_order_release);
                g_appliedActivityVersion.store(sentVersion, std::memory_order_release);
                g_activitiesSent.fetch_add(1, std::memory_order_relaxed);
                Log("[DISCORD] official activity active socket=%s details=%s state=%s",
                    socketPath.c_str(), initialConfig.details.c_str(), initialConfig.state.c_str());
                SetStatus("connected", "", socketPath.c_str());
            } else {
                Log("[DISCORD] SET_ACTIVITY failed socket=%s", socketPath.c_str());
                SetStatus("activityFailed", "Discord rejected SET_ACTIVITY", socketPath.c_str());
                g_connected.store(false, std::memory_order_release);
                g_socket.store(-1, std::memory_order_release);
                close(fd);
                SleepInterruptible(5);
                continue;
            }

            while (!g_stop.load(std::memory_order_acquire)) {
                const uint64_t version = g_activityVersion.load(std::memory_order_acquire);
                if (version != g_appliedActivityVersion.load(std::memory_order_acquire)) {
                    Config updated = SnapshotConfig();
                    if (!SendActivity(fd, false, updated)) {
                        Log("[DISCORD] profile update failed socket=%s", socketPath.c_str());
                        SetStatus("activityFailed", "Discord rejected profile update", socketPath.c_str());
                        g_connected.store(false, std::memory_order_release);
                        break;
                    }
                    g_appliedActivityVersion.store(version, std::memory_order_release);
                    g_activitiesSent.fetch_add(1, std::memory_order_relaxed);
                    Log("[DISCORD] activity updated details=%s state=%s",
                        updated.details.c_str(), updated.state.c_str());
                    SetStatus("connected", "", socketPath.c_str());
                    continue;
                }
                if (!WaitReadable(fd, 500)) continue;
                std::string event;
                if (!ReadFrame(fd, event, 1000)) break;
            }

            if (g_stop.load(std::memory_order_acquire) &&
                g_allowStatusWrite.load(std::memory_order_acquire)) {
                SendActivity(fd, true, SnapshotConfig());
            }
            g_connected.store(false, std::memory_order_release);
            g_socket.store(-1, std::memory_order_release);
            shutdown(fd, SHUT_RDWR);
            close(fd);
            if (!g_stop.load(std::memory_order_acquire)) {
                Log("[DISCORD] connection closed; reconnecting");
                SetStatus("disconnected", "Discord connection closed", "");
                SleepInterruptible(1);
            }
        }
        SetStatus("stopped", "", "");
        g_threadFinished.store(true, std::memory_order_release);
    }
    return nullptr;
}

} // namespace detail

#if defined(UFR_DISCORD_PRESENCE_TESTING)
inline void SetSocketOverrideForTesting(const std::string& path)
{
    detail::g_testSocketOverride = path;
}

inline void SetBlockSleepForTesting(bool block)
{
    detail::g_testSleepEntered.store(false, std::memory_order_release);
    detail::g_testBlockSleep.store(block, std::memory_order_release);
}
#endif

inline void Start(const Config& config, LogFn log = nullptr)
{
    if (detail::g_running.exchange(true, std::memory_order_acq_rel)) return;
    {
        std::lock_guard<std::mutex> lock(*detail::g_configMutex);
        detail::g_config = config;
    }
    detail::g_log = log;
    detail::g_allowStatusWrite.store(true, std::memory_order_release);
    detail::g_stop.store(false, std::memory_order_release);
    detail::g_connected.store(false, std::memory_order_release);
    detail::g_threadFinished.store(false, std::memory_order_release);
    detail::g_activityVersion.store(1, std::memory_order_release);
    detail::g_appliedActivityVersion.store(0, std::memory_order_release);

    if (!config.enabled) {
        detail::SetStatus("disabled", "", "");
        detail::g_threadFinished.store(true, std::memory_order_release);
        detail::g_running.store(false, std::memory_order_release);
        return;
    }

    int result = pthread_create(&detail::g_thread, nullptr, detail::ThreadMain, nullptr);
    if (result != 0) {
        detail::SetStatus("threadFailed", "pthread_create failed", "");
        detail::g_threadFinished.store(true, std::memory_order_release);
        detail::g_running.store(false, std::memory_order_release);
        return;
    }
    detail::Log("[DISCORD] background worker started app=%s", kOfficialApplicationID);
}

inline bool UpdateActivity(const std::string& details, const std::string& state)
{
    if (!detail::g_running.load(std::memory_order_acquire)) return false;
    {
        std::lock_guard<std::mutex> lock(*detail::g_configMutex);
        if (detail::g_config.details == details && detail::g_config.state == state) return false;
        detail::g_config.details = details;
        detail::g_config.state = state;
    }
    detail::g_activityVersion.fetch_add(1, std::memory_order_release);
    return true;
}

inline void Stop(bool allowStatusWrite = true)
{
    if (!detail::g_running.exchange(false, std::memory_order_acq_rel)) return;
    detail::g_allowStatusWrite.store(allowStatusWrite, std::memory_order_release);
    detail::g_stop.store(true, std::memory_order_release);

    // The worker must never hold up application termination.  Keep a short
    // grace period for the normal clear-activity path, then detach a worker
    // that did not acknowledge the stop.  Detached workers only touch the
    // process-lifetime atomics/heap-owned mutexes after this point; status
    // writes are disabled by g_allowStatusWrite during a late exit path.
    constexpr int kGraceMilliseconds = 200;
    for (int elapsed = 0;
         elapsed < kGraceMilliseconds && !detail::g_threadFinished.load(std::memory_order_acquire);
         elapsed += 10)
        usleep(10 * 1000);

    // Only interrupt a still-running socket operation after the graceful
    // window.  This lets a responsive worker send the explicit clear frame;
    // the fallback is what handles the PlayTools sleep/mutex hang.
    if (!detail::g_threadFinished.load(std::memory_order_acquire)) {
        int fd = detail::g_socket.load(std::memory_order_acquire);
        if (fd >= 0) shutdown(fd, SHUT_RDWR);
    }

    if (pthread_equal(detail::g_thread, pthread_self())) return;
    if (detail::g_threadFinished.load(std::memory_order_acquire)) {
        pthread_join(detail::g_thread, nullptr);
    } else {
        pthread_detach(detail::g_thread);
    }
}

} // namespace UFRDiscordPresenceV1

#endif
