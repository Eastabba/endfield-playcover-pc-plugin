#import <Foundation/Foundation.h>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <unistd.h>
#include <sys/stat.h>
#if defined(UFR_CPP_CONTROL_RED_BASELINE) || !__has_include("../UFRCPPControl.hpp")
static bool ufr_cpp_control_requested(const char*) { return false; }
#else
#include "../UFRCPPControl.hpp"
#endif
static void require(bool ok, const char* message)
{ if (!ok) { fprintf(stderr, "FAIL: %s\n", message); exit(1); } }
static void writeSettings(NSString* path, NSString* text)
{ require([[text dataUsingEncoding:NSUTF8StringEncoding] writeToFile:path atomically:YES], "test settings fixture writes inside temporary directory"); }
int main()
{
    @autoreleasepool {
        unsetenv("UFR_CPP_FX_RESEARCH"); unsetenv("UFR_GPU_HUD"); unsetenv("UFR_CPP_SHADER_SOURCE"); unsetenv("UFR_CPP_UI_ALPHA_TEST"); unsetenv("UFR_CPP_CONTROL_FILE");
        NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-cpp-control.json"];
        [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];
        require(!ufr_cpp_control_requested("research") && !ufr_cpp_control_requested("hud"), "missing environment and file default off");
        require(!ufr_cpp_control_requested(nullptr) && !ufr_cpp_control_requested("unknown"), "unknown fields fail closed");
        NSString* valid = @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"hud\":0}";
        writeSettings(path, valid);
        require(ufr_cpp_control_requested("research") && !ufr_cpp_control_requested("hud"), "valid default-path control file survives absent launch environment");
        require(!ufr_cpp_control_requested("shaderSource"), "shader provenance capture is independently off by default");
        require(!ufr_cpp_control_requested("uiAlpha"), "actual UI alpha experiment is independently off by default");
        writeSettings(path,@"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"hud\":1,\"shaderSource\":1,\"uiAlpha\":1}");
        require(ufr_cpp_control_requested("uiAlpha") && ufr_cpp_control_requested("research") && ufr_cpp_control_requested("shaderSource"), "explicit UI alpha profile preserves existing valid settings");
        setenv("UFR_CPP_UI_ALPHA_TEST", "0", 1);
        require(!ufr_cpp_control_requested("uiAlpha"), "UI alpha environment disable overrides enabled profile");
        setenv("UFR_CPP_UI_ALPHA_TEST", "1", 1);
        writeSettings(path,@"invalid");
        require(ufr_cpp_control_requested("uiAlpha"), "exact UI alpha environment opt-in is independent of file parsing");
        unsetenv("UFR_CPP_UI_ALPHA_TEST");
        writeSettings(path,@"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"uiAlpha\":0.5}");
        require(!ufr_cpp_control_requested("research") && !ufr_cpp_control_requested("uiAlpha"), "fractional UI alpha setting rejects complete profile");
        writeSettings(path,@"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"hud\":1,\"shaderSource\":1}");
        require(ufr_cpp_control_requested("shaderSource") && ufr_cpp_control_requested("research") && ufr_cpp_control_requested("hud"), "explicit shader source profile keeps existing research/HUD fields eligible");
        setenv("UFR_CPP_SHADER_SOURCE","0",1);
        require(!ufr_cpp_control_requested("shaderSource"), "shader source environment disable overrides enabled profile");
        unsetenv("UFR_CPP_SHADER_SOURCE");
        writeSettings(path,@"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"shaderSource\":0.5}");
        require(!ufr_cpp_control_requested("shaderSource")&&!ufr_cpp_control_requested("research"), "invalid shader source field fails complete profile closed");
        writeSettings(path,valid);
        for (const char* value : {"0", "01", "true", "", " 1", "1 ", "2"}) {
            setenv("UFR_CPP_FX_RESEARCH", value, 1);
            require(!ufr_cpp_control_requested("research"), "present disable or malformed environment overrides enabled file");
        }
        setenv("UFR_CPP_FX_RESEARCH", "1", 1); writeSettings(path, @"malformed");
        require(ufr_cpp_control_requested("research"), "exact enabled environment takes priority without requiring a readable file");
        setenv("UFR_GPU_HUD", "1", 1);
        require(ufr_cpp_control_requested("hud") && !ufr_cpp_control_requested("unknown"), "HUD maps its own exact environment and unknown names remain false");
        unsetenv("UFR_CPP_FX_RESEARCH"); unsetenv("UFR_GPU_HUD");
        for (NSString* text in @[@"{}", @"[]", @"null", @"malformed", @"{\"schema\":\"ufr-cpp-control-v2\",\"research\":1}",
            @"{\"schema\":1,\"research\":1}", @"{\"schema\":\"ufr-cpp-control-v1\"}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":\"1\"}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":null}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":[]}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":0.5}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":2}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":NaN}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1e999}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"hud\":\"1\"}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"hud\":1.0000000000000000000001}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"hud\":1e-999}",
            @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":1,\"extra\":1}"]) {
            writeSettings(path, text);
            require(!ufr_cpp_control_requested("research") && !ufr_cpp_control_requested("hud"), "malformed schema, type, fraction or incompatible setting fails whole file closed");
        }
        writeSettings(path, @"{\"schema\":\"ufr-cpp-control-v1\",\"hud\":1}");
        require(!ufr_cpp_control_requested("research") && ufr_cpp_control_requested("hud"), "absent known field is off while independently valid requested field is on");
        NSMutableString* padded = [valid mutableCopy];
        while (padded.length < 1024) [padded appendString:@" "];
        writeSettings(path, padded); require(ufr_cpp_control_requested("research"), "exact 1024-byte regular settings file stays eligible");
        [padded appendString:@" "]; writeSettings(path, padded);
        require(!ufr_cpp_control_requested("research"), "oversize settings file fails before JSON parse");
        NSString* custom = [NSTemporaryDirectory() stringByAppendingPathComponent:@"custom.json"];
        writeSettings(custom, valid); setenv("UFR_CPP_CONTROL_FILE", custom.fileSystemRepresentation, 1);
        require(ufr_cpp_control_requested("research"), "explicit test path uses fresh settings");
        writeSettings(custom, @"{\"schema\":\"ufr-cpp-control-v1\",\"research\":0}");
        require(!ufr_cpp_control_requested("research"), "reader does not cache previously enabled settings");
        writeSettings(custom, valid);
        NSString* link = [NSTemporaryDirectory() stringByAppendingPathComponent:@"link.json"];
        require(symlink(custom.fileSystemRepresentation, link.fileSystemRepresentation) == 0, "create test symlink");
        setenv("UFR_CPP_CONTROL_FILE", link.fileSystemRepresentation, 1);
        require(!ufr_cpp_control_requested("research"), "settings symlink is never followed");
        NSString* fifo = [NSTemporaryDirectory() stringByAppendingPathComponent:@"fifo.json"];
        require(mkfifo(fifo.fileSystemRepresentation, 0600) == 0, "create test FIFO");
        setenv("UFR_CPP_CONTROL_FILE", fifo.fileSystemRepresentation, 1);
        require(!ufr_cpp_control_requested("research"), "nonregular settings path fails without blocking");
        setenv("UFR_CPP_CONTROL_FILE", NSTemporaryDirectory().fileSystemRepresentation, 1);
        require(!ufr_cpp_control_requested("research"), "directory cannot supply settings");
        for (NSString* item in @[path, custom, link, fifo]) [[NSFileManager defaultManager] removeItemAtPath:item error:nullptr];
        unsetenv("UFR_CPP_CONTROL_FILE");
        puts("PASS CPP control: defaults, exact environment priority, schema/types, bounded fresh read, no-follow and nonregular paths");
    }
}
