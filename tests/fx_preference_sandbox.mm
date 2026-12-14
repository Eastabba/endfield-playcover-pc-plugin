#import <Foundation/Foundation.h>
#include "../UFRFXPreference.hpp"

// A container permits its own full path while denying directory reads on an
// ancestor. Reproduce that distinction with the real macOS sandbox, not a mock.
int main() {
    @autoreleasepool {
        NSDictionary* environment = NSProcessInfo.processInfo.environment;
        NSString* base = environment[@"UFR_FX_TEST_DIR"];
        NSString* blocked = environment[@"UFR_FX_BLOCKED_ANCESTOR"];
        if (!base.length || !blocked.length) return 2;
        int ancestor = open(blocked.fileSystemRepresentation, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        const int ancestorError = errno;
        if (ancestor >= 0) close(ancestor);
        int ownDirectory = open(base.fileSystemRepresentation, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (ownDirectory >= 0) close(ownDirectory);
        if (ancestor >= 0 || ancestorError != EPERM || ownDirectory < 0) {
            std::fprintf(stderr, "FAIL: sandbox fixture did not deny only the ancestor (errno=%d)\n", ancestorError);
            return 2;
        }
        NSString* path = [base stringByAppendingPathComponent:@"sandbox-choice.json"];
        bool choice = false;
        bool on = ufr_fx_preference_save(path, true) && ufr_fx_preference_load(path, &choice) && choice;
        bool off = ufr_fx_preference_save(path, false) && ufr_fx_preference_load(path, &choice) && !choice;
        if (!on || !off) {
            std::fprintf(stderr, "FAIL: real sandbox ON/OFF round trip (ON=%d OFF=%d errno=%d)\n", on, off, errno);
            return 1;
        }
        std::puts("PASS: own-container ON/OFF persistence with unreadable ancestor");
        return 0;
    }
}
