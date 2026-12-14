#import "../tools/UFRGameUIShaderAdmission.hpp"
#include <cstdio>

// Use an archived real UI scan, so a shader omitted from admission fails here
// before a driver or render encoder is involved. Deliberately altered input
// identities must still fail; admitting an arbitrary xlatMtlMain is unsafe.
int main(int argc,const char* argv[]) {
    @autoreleasepool {
        if(argc!=2)return 2;
        NSData* data=[NSData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]];
        NSDictionary* scan=data?[NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr]:nil;
        NSDictionary* pipelines=scan[@"pipelines"];
        NSNumber* first=[scan[@"pipelineSequence"] firstObject];
        if(!pipelines.count||!first)return 2;
        unsigned checked=0,failures=0;
        for(NSString* key in pipelines) {
            NSDictionary* metadata=pipelines[key][@"cachedShaderMetadata"];
            const bool scene=[key longLongValue]==first.longLongValue;
            if(!UFRGameUIShaderAdmissionV1::Admits(metadata,scene)) {
                std::fprintf(stderr,"unadmitted real pipeline %s\n",key.UTF8String);++failures;
            }
            NSMutableDictionary* altered=[metadata mutableCopy];
            NSMutableDictionary* fragment=[metadata[@"fragmentFunction"] mutableCopy];
            NSMutableDictionary* identity=[fragment[@"sourceIdentity"] mutableCopy];
            identity[@"binaryInputSHA256"]=@"0000000000000000000000000000000000000000000000000000000000000000";
            fragment[@"sourceIdentity"]=identity;altered[@"fragmentFunction"]=fragment;
            if(UFRGameUIShaderAdmissionV1::Admits(altered,scene))++failures;
            altered=[metadata mutableCopy];fragment=[metadata[@"fragmentFunction"] mutableCopy];
            fragment[@"name"]=@"differentEntryPoint";altered[@"fragmentFunction"]=fragment;
            if(UFRGameUIShaderAdmissionV1::Admits(altered,scene))++failures;
            if(UFRGameUIShaderAdmissionV1::Admits(metadata,!scene))++failures;
            ++checked;
        }
        if(UFRGameUIShaderAdmissionV1::Admits(nil,false))++failures;
        std::printf("real pipelines %u; unknown hash, wrong entrypoint and wrong role rejected; failures %u\n",checked,failures);
        return failures?1:0;
    }
}
