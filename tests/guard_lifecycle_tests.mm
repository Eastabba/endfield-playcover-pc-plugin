#define UFR_GUARD_TESTING 1
#include "fixture_temp_directory.hpp"
#include "../UFRResolutionGuard.mm"
static int g_domainCalls=0;
static void* fake_domain(){++g_domainCalls;return (void*)0x1;}
static void* fake_corlib(){return (void*)0x2;}
static void* fake_thread(){return (void*)0x3;}
static void* null_probe(){return nullptr;}
int main(void)
{
    @autoreleasepool {
        if(guard_domain_if_ready(fake_domain,null_probe,fake_thread)!=nullptr||g_domainCalls!=0){
            fprintf(stderr,"FAIL: domain_get called before corlib readiness\n");return 1;
        }
        if(guard_domain_if_ready(fake_domain,fake_corlib,fake_thread)!=(void*)0x1||g_domainCalls!=1){
            fprintf(stderr,"FAIL: ready IL2CPP probes did not call domain_get exactly once\n");return 1;
        }
        puts("PASS: guard waits for corlib and current-thread readiness before domain_get");
        guard_tick();
        NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-resolution-guard-status.json"];
        NSString* marker = @"test sentinel: must survive a queued guard tick after termination";
        [[NSNotificationCenter defaultCenter] postNotificationName:@"UIApplicationWillTerminateNotification" object:nil];
        [marker writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nullptr];
        guard_tick();
        bool untouched = [[NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nullptr] isEqualToString:marker];
        [NSFileManager.defaultManager removeItemAtPath:path error:nullptr];
        if (!untouched) { fprintf(stderr, "FAIL: queued guard tick wrote Foundation status after termination\n"); return 1; }
        puts("PASS: queued guard tick stopped before config/Unity/Foundation work");
    }
    return 0;
}
