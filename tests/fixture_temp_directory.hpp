#pragma once

#import <Foundation/Foundation.h>
#include <cstdlib>
#include <cstdio>

// Foundation can return the Darwin user temp directory for Catalyst binaries
// even when the runner sets TMPDIR. Keep these included runtime paths isolated.
static NSString* ufr_fixture_temp_directory()
{
    const char* directory = std::getenv("UFR_TEST_TMP");
    if (!directory || !*directory) {
        std::fputs("UFR_TEST_TMP must name the runner's private temporary directory\n", stderr);
        std::exit(2);
    }
    return [NSString stringWithUTF8String:directory];
}

#define NSTemporaryDirectory ufr_fixture_temp_directory
