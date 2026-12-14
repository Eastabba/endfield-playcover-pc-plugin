#import <Foundation/Foundation.h>

#define UFR_DISCORD_PRESENCE_TESTING 1
#include "UFRDiscordPresence.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace {

struct Captured {
    std::atomic<bool> handshakeSeen{false};
    std::atomic<bool> activitySeen{false};
    std::atomic<bool> updatedActivitySeen{false};
    std::atomic<bool> updatedActivityAcked{false};
    std::atomic<bool> clearSeen{false};
    std::string handshake;
    std::string activity;
    std::string updatedActivity;
};

bool SendFrame(int fd, uint32_t opcode, const std::string& payload)
{
    std::vector<uint8_t> frame = UFRDiscordPresenceV1::detail::EncodeFrame(opcode, payload);
    size_t offset = 0;
    while (offset < frame.size()) {
        ssize_t wrote = send(fd, frame.data() + offset, frame.size() - offset, 0);
        if (wrote <= 0) return false;
        offset += (size_t)wrote;
    }
    return true;
}

bool ReceiveFrame(int fd, std::string& payload)
{
    uint8_t header[8];
    size_t offset = 0;
    while (offset < sizeof(header)) {
        ssize_t got = recv(fd, header + offset, sizeof(header) - offset, 0);
        if (got <= 0) return false;
        offset += (size_t)got;
    }
    uint32_t length = 0;
    for (int i = 0; i < 4; ++i) length |= (uint32_t)header[4 + i] << (8 * i);
    payload.assign(length, '\0');
    offset = 0;
    while (offset < length) {
        ssize_t got = recv(fd, payload.data() + offset, length - offset, 0);
        if (got <= 0) return false;
        offset += (size_t)got;
    }
    return true;
}

int ServerMain(Captured* captured, int listenFd)
{
    int client = accept(listenFd, nullptr, nullptr);
    if (client < 0) return 1;
    int noSignalPipe = 1;
    setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &noSignalPipe, sizeof(noSignalPipe));
    if (!ReceiveFrame(client, captured->handshake)) return 2;
    captured->handshakeSeen.store(true, std::memory_order_release);
    if (!SendFrame(client, 1, "{\"cmd\":\"DISPATCH\",\"data\":{\"v\":1},\"evt\":\"READY\",\"nonce\":null}"))
        return 3;
    if (!ReceiveFrame(client, captured->activity)) return 4;
    captured->activitySeen.store(true, std::memory_order_release);
    if (!SendFrame(client, 1, "{\"cmd\":\"SET_ACTIVITY\",\"data\":{},\"evt\":null,\"nonce\":\"ufr-discord-set\"}"))
        return 5;

    if (!ReceiveFrame(client, captured->updatedActivity)) return 6;
    captured->updatedActivitySeen.store(true, std::memory_order_release);
    if (!SendFrame(client, 1, "{\"cmd\":\"SET_ACTIVITY\",\"data\":{},\"evt\":null,\"nonce\":\"ufr-discord-set\"}"))
        return 7;
    captured->updatedActivityAcked.store(true, std::memory_order_release);

    std::string clear;
    if (!ReceiveFrame(client, clear)) return 8;
    captured->clearSeen.store(true, std::memory_order_release);
    SendFrame(client, 1, "{\"cmd\":\"SET_ACTIVITY\",\"data\":null,\"evt\":null,\"nonce\":\"ufr-discord-clear\"}");
    close(client);
    return 0;
}

struct BlockingServerState {
    std::atomic<bool> activityAcked{false};
    std::atomic<bool> release{false};
};

int BlockingServerMain(BlockingServerState* state, int listenFd)
{
    int client = accept(listenFd, nullptr, nullptr);
    if (client < 0) return 1;
    int noSignalPipe = 1;
    setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &noSignalPipe, sizeof(noSignalPipe));
    std::string frame;
    if (!ReceiveFrame(client, frame)) return 2;
    if (!SendFrame(client, 1, "{\"cmd\":\"DISPATCH\",\"data\":{\"v\":1},\"evt\":\"READY\",\"nonce\":null}"))
        return 3;
    if (!ReceiveFrame(client, frame)) return 4;
    if (!SendFrame(client, 1, "{\"cmd\":\"SET_ACTIVITY\",\"data\":{},\"evt\":null,\"nonce\":\"ufr-discord-set\"}"))
        return 5;
    state->activityAcked.store(true, std::memory_order_release);
    while (!state->release.load(std::memory_order_acquire)) usleep(10 * 1000);
    close(client);
    return 0;
}

NSDictionary* ParseJSON(const std::string& json)
{
    NSData* data = [NSData dataWithBytes:json.data() length:json.size()];
    id object = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    assert([object isKindOfClass:[NSDictionary class]]);
    return object;
}

void TestStateComposition()
{
    using UFRDiscordPresenceV1::ComposeState;
    assert(ComposeState("80", "Asia") == "Lv.80 | Asia");
    assert(ComposeState("12", "") == "Lv.12");
    assert(ComposeState("", "Asia") == "Asia");
    assert(ComposeState("", "").empty());
}

void TestActivityJSON()
{
    UFRDiscordPresenceV1::Config config;
    config.details = "Endministrator \"quoted\"\nline";
    config.state = "Lv.80 | 亚服";
    config.buttons[0] = {"Official Site", "https://endfield.gryphline.com"};
    config.buttons[1] = {"Invalid", "http://example.com"};
    NSDictionary* root = ParseJSON(UFRDiscordPresenceV1::detail::ActivityJSON(config));
    assert([root[@"name"] isEqualToString:@"Arknights: Endfield"]);
    assert([root[@"details"] isEqualToString:@"Endministrator \"quoted\"\nline"]);
    assert([root[@"state"] isEqualToString:@"Lv.80 | 亚服"]);
    NSArray* buttons = root[@"buttons"];
    assert(buttons.count == 1);
    assert([buttons[0][@"url"] isEqualToString:@"https://endfield.gryphline.com"]);
    assert(root[@"assets"] == nil && root[@"timestamps"] == nil);

    UFRDiscordPresenceV1::Button bound;
    bound.label = std::string(32, 'a');
    bound.url = "https://example.com";
    assert(UFRDiscordPresenceV1::detail::ValidButton(bound));
    bound.label.push_back('a');
    assert(!UFRDiscordPresenceV1::detail::ValidButton(bound));
    bound.label = "x";
    bound.url = "https://exa mple.com";
    assert(!UFRDiscordPresenceV1::detail::ValidButton(bound));
    bound.url = "https://user:pass@example.com";
    assert(!UFRDiscordPresenceV1::detail::ValidButton(bound));
}

void TestFrameAndPayload()
{
    std::vector<uint8_t> frame = UFRDiscordPresenceV1::detail::EncodeFrame(3, "abc");
    assert(frame.size() == 11);
    assert(frame[0] == 3 && frame[1] == 0 && frame[2] == 0 && frame[3] == 0);
    assert(frame[4] == 3 && frame[5] == 0 && frame[6] == 0 && frame[7] == 0);
    assert(std::string((const char*)frame.data() + 8, 3) == "abc");

    std::string activity = UFRDiscordPresenceV1::detail::ActivityJSON({});
    NSDictionary* root = ParseJSON(UFRDiscordPresenceV1::detail::SetActivityPayload(
        1234, activity, "nonce\"value"));
    assert([root[@"cmd"] isEqualToString:@"SET_ACTIVITY"]);
    assert([root[@"args"][@"pid"] intValue] == 1234);
    assert([root[@"nonce"] isEqualToString:@"nonce\"value"]);
    assert([root[@"args"][@"activity"][@"name"] isEqualToString:@"Arknights: Endfield"]);
}

void TestRoundTrip()
{
    char socketPath[256];
    snprintf(socketPath, sizeof(socketPath), "/tmp/ufr-discord-test-%d.sock", (int)getpid());
    unlink(socketPath);

    int listenFd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(listenFd >= 0);
    struct sockaddr_un address = {};
    address.sun_family = AF_UNIX;
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", socketPath);
    assert(bind(listenFd, (struct sockaddr*)&address, sizeof(address)) == 0);
    assert(listen(listenFd, 1) == 0);

    Captured captured;
    std::thread server(ServerMain, &captured, listenFd);
    UFRDiscordPresenceV1::SetSocketOverrideForTesting(socketPath);
    UFRDiscordPresenceV1::Config config;
    config.details = "Endministrator";
    config.state = "Lv.80 | Asia";
    config.buttons[0] = {"Official Site", "https://endfield.gryphline.com"};
    UFRDiscordPresenceV1::Start(config, nullptr);

    for (int i = 0; i < 50 && !(captured.handshakeSeen && captured.activitySeen); ++i)
        usleep(100 * 1000);
    assert(captured.handshakeSeen.load());
    assert(captured.activitySeen.load());
    assert(UFRDiscordPresenceV1::UpdateActivity("Kyukuro", "Lv.58 | Asia"));
    for (int i = 0; i < 50 && !captured.updatedActivityAcked; ++i)
        usleep(100 * 1000);
    assert(captured.updatedActivitySeen.load());
    assert(captured.updatedActivityAcked.load());
    UFRDiscordPresenceV1::Stop(true);
    server.join();
    close(listenFd);
    unlink(socketPath);
    assert(captured.clearSeen.load());

    NSDictionary* handshake = ParseJSON(captured.handshake);
    assert([[handshake[@"client_id"] description] isEqualToString:@"1461154307171811401"]);
    NSDictionary* set = ParseJSON(captured.activity);
    NSDictionary* activity = set[@"args"][@"activity"];
    assert([activity[@"name"] isEqualToString:@"Arknights: Endfield"]);
    assert([activity[@"details"] isEqualToString:@"Endministrator"]);
    assert([activity[@"state"] isEqualToString:@"Lv.80 | Asia"]);
    assert([activity[@"buttons"] count] == 1);
    assert(activity[@"assets"] == nil && activity[@"timestamps"] == nil);
    NSDictionary* updated = ParseJSON(captured.updatedActivity);
    NSDictionary* updatedRole = updated[@"args"][@"activity"];
    assert([updatedRole[@"details"] isEqualToString:@"Kyukuro"]);
    assert([updatedRole[@"state"] isEqualToString:@"Lv.58 | Asia"]);
}

void TestMainThreadStopDoesNotJoinWorker()
{
    char socketPath[256];
    snprintf(socketPath, sizeof(socketPath), "/tmp/ufr-discord-stop-test-%d.sock", (int)getpid());
    unlink(socketPath);

    int listenFd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(listenFd >= 0);
    struct sockaddr_un address = {};
    address.sun_family = AF_UNIX;
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", socketPath);
    assert(bind(listenFd, (struct sockaddr*)&address, sizeof(address)) == 0);
    assert(listen(listenFd, 1) == 0);

    BlockingServerState state;
    std::thread server(BlockingServerMain, &state, listenFd);
    UFRDiscordPresenceV1::SetSocketOverrideForTesting(socketPath);
    UFRDiscordPresenceV1::Config config;
    UFRDiscordPresenceV1::Start(config, nullptr);
    for (int i = 0; i < 50 && !state.activityAcked.load(std::memory_order_acquire); ++i)
        usleep(100 * 1000);
    assert(state.activityAcked.load(std::memory_order_acquire));

    const auto begin = std::chrono::steady_clock::now();
    UFRDiscordPresenceV1::Stop(true);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - begin).count();
    assert(elapsed < 250);

    state.release.store(true, std::memory_order_release);
    for (int i = 0; i < 50 && !UFRDiscordPresenceV1::detail::g_threadFinished.load(std::memory_order_acquire); ++i)
        usleep(100 * 1000);
    assert(UFRDiscordPresenceV1::detail::g_threadFinished.load(std::memory_order_acquire));
    server.join();
    close(listenFd);
    unlink(socketPath);
}

void TestStopHasBoundedJoinWhenWorkerIsBlocked()
{
    char socketPath[256];
    snprintf(socketPath, sizeof(socketPath), "/tmp/ufr-discord-blocked-test-%d.sock", (int)getpid());
    unlink(socketPath);
    UFRDiscordPresenceV1::SetSocketOverrideForTesting(socketPath);
    UFRDiscordPresenceV1::SetBlockSleepForTesting(true);

    UFRDiscordPresenceV1::Config config;
    UFRDiscordPresenceV1::Start(config, nullptr);
    for (int i = 0; i < 50 && !UFRDiscordPresenceV1::detail::g_testSleepEntered.load(std::memory_order_acquire); ++i)
        usleep(100 * 1000);
    assert(UFRDiscordPresenceV1::detail::g_testSleepEntered.load(std::memory_order_acquire));

    const auto begin = std::chrono::steady_clock::now();
    UFRDiscordPresenceV1::Stop(true);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - begin).count();
    assert(elapsed < 500);

    UFRDiscordPresenceV1::SetBlockSleepForTesting(false);
    for (int i = 0; i < 50 && !UFRDiscordPresenceV1::detail::g_threadFinished.load(std::memory_order_acquire); ++i)
        usleep(100 * 1000);
    assert(UFRDiscordPresenceV1::detail::g_threadFinished.load(std::memory_order_acquire));
    unlink(socketPath);
}

} // namespace

int main()
{
    @autoreleasepool {
        TestStateComposition();
        TestActivityJSON();
        TestFrameAndPayload();
        TestRoundTrip();
        TestMainThreadStopDoesNotJoinWorker();
        TestStopHasBoundedJoinWhenWorkerIsBlocked();
        puts("discord presence tests: PASS");
    }
    return 0;
}
