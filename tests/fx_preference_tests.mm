#import <Foundation/Foundation.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#ifdef UFR_FX_PREFERENCE_RED_BASELINE
static bool ufr_fx_preference_load(NSString*, bool*) { return false; }
static bool ufr_fx_preference_save(NSString*, bool) { return false; }
#else
#include "../UFRFXPreference.hpp"
#endif

static unsigned failures = 0;
static void check(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); ++failures; }
}
static void reject(NSString* path) {
    bool choice = true;
    check(!ufr_fx_preference_load(path, &choice) && choice, "invalid input leaves true output unchanged");
    choice = false;
    check(!ufr_fx_preference_load(path, &choice) && !choice, "invalid input leaves false output unchanged");
}
static void put(NSString* path, NSString* contents) {
    check([contents writeToFile:path atomically:NO encoding:NSUTF8StringEncoding error:nil], "write real fixture");
}
static void expectChoice(NSString* path, bool expected) {
    bool choice = !expected;
    check(ufr_fx_preference_load(path, &choice) && choice == expected, "reopened preference matches saved choice");
}
int main() {
    @autoreleasepool {
        NSString* base = [[[NSProcessInfo processInfo] environment] objectForKey:@"UFR_FX_TEST_DIR"];
        check(base.length > 0, "explicit test directory supplied");
        if (!base.length) return 2;
        NSString* path = [base stringByAppendingPathComponent:@"preference.json"];
        reject(path);
        check(ufr_fx_preference_save(path, true), "save ON succeeds");
        expectChoice(path, true);
        // Read through an independent Foundation file handle as well as the production loader.
        NSData* onData = [NSData dataWithContentsOfFile:path];
        NSDictionary* on = onData ? [NSJSONSerialization JSONObjectWithData:onData options:0 error:nil] : nil;
        check([on[@"schema"] isEqual:@"ufr-fx-preference-v1"] && [on[@"enabled"] isEqual:@YES], "ON is actually serialized on disk");
        check(ufr_fx_preference_save(path, false), "save OFF succeeds");
        expectChoice(path, false);
        NSData* offData = [NSData dataWithContentsOfFile:path];
        NSDictionary* off = offData ? [NSJSONSerialization JSONObjectWithData:offData options:0 error:nil] : nil;
        check([off[@"enabled"] isEqual:@NO], "OFF is actually serialized on disk");
        check(!ufr_fx_preference_load(path, nullptr), "null output rejected");
        reject(nil); reject(@"");
        check(!ufr_fx_preference_save(nil, true) && !ufr_fx_preference_save(@"", true), "empty save path rejected");
        NSArray<NSString*>* invalid = @[
            @"", @"{", @"[]", @"null", @"true", @"{}",
            @"{\"schema\":\"wrong\",\"enabled\":true}",
            @"{\"schema\":\"ufr-fx-preference-v1\"}",
            @"{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":1}",
            @"{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":0}",
            @"{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":\"true\"}",
            @"{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":null}",
            @"{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":true,\"extra\":1}"
        ];
        for (NSString* fixture in invalid) { put(path, fixture); reject(path); }
        NSString* valid = @"{\"schema\":\"ufr-fx-preference-v1\",\"enabled\":true}";
        put(path, [valid stringByPaddingToLength:1024 withString:@" " startingAtIndex:0]);
        expectChoice(path, true);
        put(path, [valid stringByPaddingToLength:1025 withString:@" " startingAtIndex:0]);
        reject(path);
        check(ufr_fx_preference_save(path, false), "replace malformed file with OFF");
        NSString* link = [base stringByAppendingPathComponent:@"link.json"];
        check(symlink(path.fileSystemRepresentation, link.fileSystemRepresentation) == 0, "create real symlink");
        reject(link);
        check(!ufr_fx_preference_save(link, true), "save refuses target symlink");
        expectChoice(path, false);
        struct stat info{};
        check(lstat(link.fileSystemRepresentation, &info) == 0 && S_ISLNK(info.st_mode), "failed save preserves symlink");
        NSString* directory = [base stringByAppendingPathComponent:@"directory"];
        check(mkdir(directory.fileSystemRepresentation, 0700) == 0, "create directory fixture");
        reject(directory);
        check(!ufr_fx_preference_save(directory, true), "save refuses nonregular target");
        NSString* fifo = [base stringByAppendingPathComponent:@"fifo"];
        check(mkfifo(fifo.fileSystemRepresentation, 0600) == 0, "create FIFO fixture");
        reject(fifo);
        check(!ufr_fx_preference_save(fifo, true), "save refuses FIFO without blocking");
        NSString* parentLink = [base stringByAppendingPathComponent:@"parent-link"];
        check(symlink(base.fileSystemRepresentation, parentLink.fileSystemRepresentation) == 0, "create parent symlink");
        NSString* linkedPath = [parentLink stringByAppendingPathComponent:@"preference.json"];
        reject(linkedPath);
        check(!ufr_fx_preference_save(linkedPath, true), "save refuses parent symlink");
        expectChoice(path, false);
        NSString* missing = [base stringByAppendingPathComponent:@"missing/choice.json"];
        check(!ufr_fx_preference_save(missing, true), "missing parent fails instead of creating directories");
        check(![[NSFileManager defaultManager] fileExistsAtPath:[missing stringByDeletingLastPathComponent]], "save has no directory creation side effect");
        NSString* locked = [base stringByAppendingPathComponent:@"locked"];
        check(mkdir(locked.fileSystemRepresentation, 0700) == 0, "create failed write directory");
        NSString* lockedPath = [locked stringByAppendingPathComponent:@"choice.json"];
        check(ufr_fx_preference_save(lockedPath, false), "seed old choice before failure");
        check(chmod(locked.fileSystemRepresentation, 0500) == 0, "make parent unwritable");
        check(!ufr_fx_preference_save(lockedPath, true), "failed actual write reports failure");
        expectChoice(lockedPath, false);
        check(chmod(locked.fileSystemRepresentation, 0700) == 0, "restore fixture permissions");
        NSArray* leftovers = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:base error:nil];
        for (NSString* name in leftovers) check(![name hasPrefix:@".ufr-fx-preference-"], "no temporary write files left behind");
        std::printf("fx preference: %u failures\n", failures);
        return failures ? 1 : 0;
    }
}
