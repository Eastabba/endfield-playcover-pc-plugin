// Shared native control, configuration, and bounded file-operation helpers.
#pragma once

#import <Foundation/Foundation.h>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// NSJSONSerialization can round a tiny fraction to 0 or a near-one fraction
// to 1. Check the original number spelling as well as its NSNumber value.
static bool ufr_cpp_control_exact_number(const unsigned char* token, size_t length)
{
    size_t position = 0, digits = 0, integerDigits = 0, one = 0;
    bool negative = token[0] == '-', dot = false, nonzero = false;
    if (negative) ++position;
    for (; position < length && token[position] != 'e' && token[position] != 'E'; ++position) {
        unsigned char c = token[position];
        if (c == '.') { dot = true; continue; }
        if (!dot) ++integerDigits;
        if (c != '0') { if (c != '1' || nonzero) return false; nonzero = true; one = digits; }
        ++digits;
    }
    if (!nonzero) return true;
    if (negative) return false;
    int exponent = 0, sign = 1;
    if (position < length) {
        ++position;
        if (token[position] == '+' || token[position] == '-') { if (token[position] == '-') sign = -1; ++position; }
        for (; position < length; ++position) {
            exponent = exponent * 10 + (token[position] - '0');
            if (exponent > 2048) return false;
        }
    }
    return (int)integerDigits - (int)one - 1 + exponent * sign == 0;
}

// CPU-only, explicit startup settings. The caller owns its runtime stop gate.
// No file writes, caching, timers, or framework/GPU initialization occur here.
static bool ufr_cpp_control_requested(const char* field)
{
    const char* environment = nullptr;
    if (field && std::strcmp(field, "research") == 0) environment = "UFR_CPP_FX_RESEARCH";
    else if (field && std::strcmp(field, "hud") == 0) environment = "UFR_GPU_HUD";
    else if (field && std::strcmp(field, "shaderSource") == 0) environment = "UFR_CPP_SHADER_SOURCE";
    else if (field && std::strcmp(field, "uiAlpha") == 0) environment = "UFR_CPP_UI_ALPHA_TEST";
    else return false;
    if (const char* value = std::getenv(environment)) return std::strcmp(value, "1") == 0;

    @autoreleasepool {
        @try {
            const char* overridePath = std::getenv("UFR_CPP_CONTROL_FILE");
            NSString* path = overridePath ? [NSString stringWithUTF8String:overridePath] :
                [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-cpp-control.json"];
            if (!path.length) return false;
            int fd = open(path.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
            if (fd < 0) return false;
            struct stat info{};
            if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > 1024) {
                close(fd); return false;
            }
            unsigned char bytes[1025]; size_t count = 0;
            bool failed = false;
            while (count < sizeof(bytes)) {
                ssize_t amount = read(fd, bytes + count, sizeof(bytes) - count);
                if (amount < 0) { if (errno == EINTR) continue; failed = true; break; }
                if (amount == 0) break;
                count += (size_t)amount;
            }
            close(fd);
            if (failed || !count || count > 1024 || count != (size_t)info.st_size) return false;
            NSData* data = [NSData dataWithBytes:bytes length:count];
            id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr];
            if (![parsed isKindOfClass:[NSDictionary class]]) return false;
            NSDictionary* settings = parsed;
            if (![settings[@"schema"] isKindOfClass:[NSString class]] ||
                ![settings[@"schema"] isEqualToString:@"ufr-cpp-control-v1"]) return false;
            for (id key in settings)
                if (![key isEqual:@"schema"] && ![key isEqual:@"research"] && ![key isEqual:@"hud"] && ![key isEqual:@"shaderSource"] && ![key isEqual:@"uiAlpha"]) return false;
            for (size_t i = 0; i < count; ++i) {
                if (bytes[i] == '"') {
                    for (++i; i < count && bytes[i] != '"'; ++i) if (bytes[i] == '\\') ++i;
                } else if (bytes[i] == '-' || (bytes[i] >= '0' && bytes[i] <= '9')) {
                    size_t begin = i;
                    while (i < count && bytes[i] != ',' && bytes[i] != '}' && bytes[i] != ' ' &&
                        bytes[i] != '\n' && bytes[i] != '\r' && bytes[i] != '\t') ++i;
                    if (!ufr_cpp_control_exact_number(bytes + begin, i - begin)) return false;
                    --i;
                }
            }
            bool hasKnownField = false;
            for (NSString* key in @[@"research", @"hud", @"shaderSource", @"uiAlpha"]) {
                id value = settings[key]; if (!value) continue;
                hasKnownField = true;
                if (![value isKindOfClass:[NSNumber class]]) return false;
                double number = [value doubleValue];
                if (!std::isfinite(number) || (number != 0.0 && number != 1.0) ||
                    ([value compare:@0] != NSOrderedSame && [value compare:@1] != NSOrderedSame)) return false;
            }
            if (!hasKnownField) return false;
            NSString* requested = [NSString stringWithUTF8String:field];
            return settings[requested] != nil && [settings[requested] compare:@1] == NSOrderedSame;
        } @catch (NSException*) { return false; }
    }
}
