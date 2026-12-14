// Atomic persistence for the MetalFX preference owned by the plugin.
#pragma once
#import <Foundation/Foundation.h>
#import <CoreFoundation/CoreFoundation.h>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

// Explicit-path, CPU-only storage. The kernel rejects links anywhere in the
// parent path. Opening that path directly also works inside a container whose
// ancestors cannot be opened for directory reads. Callers own directory creation.
static inline int ufr_fx_preference_parent(NSString* path, std::string& leaf) {
    const char* bytes = [path UTF8String];
    if (!bytes || !*bytes || std::strlen(bytes) != [path lengthOfBytesUsingEncoding:NSUTF8StringEncoding]) return -1;
    const std::string full(bytes);
    const size_t slash = full.rfind('/');
    leaf = slash == std::string::npos ? full : full.substr(slash + 1);
    if (leaf.empty() || leaf == "." || leaf == "..") return -1;
    const std::string parent = slash == std::string::npos ? "." : (slash == 0 ? "/" : full.substr(0, slash));
    // O_NOFOLLOW_ANY and O_NOFOLLOW cannot be combined on Darwin (EINVAL).
    return open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW_ANY);
}

static inline bool ufr_fx_preference_load(NSString* path, bool* enabled) {
    if (!enabled) return false;
    std::string leaf;
    const int directory = ufr_fx_preference_parent(path, leaf);
    if (directory < 0) return false;
    const int file = openat(directory, leaf.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    close(directory);
    if (file < 0) return false;
    struct stat info{};
    bool valid = fstat(file, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0 && info.st_size <= 1024;
    unsigned char bytes[1025];
    size_t count = 0;
    while (valid && count < sizeof(bytes)) {
        const ssize_t received = read(file, bytes + count, sizeof(bytes) - count);
        if (received < 0 && errno == EINTR) continue;
        if (received < 0) { valid = false; break; }
        if (received == 0) break;
        count += static_cast<size_t>(received);
    }
    close(file);
    if (!valid || count == 0 || count > 1024) return false;
    id object = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:bytes length:count] options:0 error:nil];
    if (![object isKindOfClass:[NSDictionary class]]) return false;
    NSDictionary* value = object;
    if (value.count != 2 || ![value[@"schema"] isKindOfClass:[NSString class]] ||
        ![value[@"schema"] isEqualToString:@"ufr-fx-preference-v1"]) return false;
    id choice = value[@"enabled"];
    if (!choice || CFGetTypeID((__bridge CFTypeRef)choice) != CFBooleanGetTypeID()) return false;
    *enabled = [choice boolValue];
    return true;
}

static inline bool ufr_fx_preference_regular_or_absent(int directory, const char* leaf) {
    struct stat info{};
    if (fstatat(directory, leaf, &info, AT_SYMLINK_NOFOLLOW) == 0) return S_ISREG(info.st_mode);
    return errno == ENOENT;
}

static inline bool ufr_fx_preference_save(NSString* path, bool enabled) {
    std::string leaf;
    const int directory = ufr_fx_preference_parent(path, leaf);
    if (directory < 0) return false;
    if (!ufr_fx_preference_regular_or_absent(directory, leaf.c_str())) { close(directory); return false; }
    char temporary[80];
    int file = -1;
    for (unsigned attempt = 0; attempt < 8 && file < 0; ++attempt) {
        std::snprintf(temporary, sizeof(temporary), ".ufr-fx-preference-%08x-%08x.tmp", arc4random(), arc4random());
        file = openat(directory, temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (file < 0 && errno != EEXIST) break;
    }
    if (file < 0) { close(directory); return false; }
    const char* json = enabled ? "{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":true}\n"
                               : "{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":false}\n";
    const size_t length = std::strlen(json);
    size_t count = 0;
    bool success = true;
    while (count < length) {
        const ssize_t written = write(file, json + count, length - count);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) { success = false; break; }
        count += static_cast<size_t>(written);
    }
    if (success && fsync(file) != 0) success = false;
    if (close(file) != 0) success = false;
    if (success) success = ufr_fx_preference_regular_or_absent(directory, leaf.c_str()) &&
                           renameat(directory, temporary, directory, leaf.c_str()) == 0;
    if (!success) unlinkat(directory, temporary, 0);
    // The file is synced before atomic replacement. Sync the directory as well
    // where supported; successful rename is the observable write-success point.
    if (success) (void)fsync(directory);
    close(directory);
    return success;
}
