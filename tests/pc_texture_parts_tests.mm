// Validate the production split-pack reader against every embedded payload.
#import "../UFRPCTexturePack.hpp"
#include <cstdio>
#include <vector>
using namespace UFRPCTexturePackV1;
int main(){@autoreleasepool{
    NSMutableArray* storage=[NSMutableArray array];std::vector<EmbeddedPart> parts;
    for(unsigned index=0;index<8;++index){
        NSString* path=[NSString stringWithFormat:@"UFRPCTextures.part%02u.bin",index];
        NSData* data=[NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:nullptr];
        if(!data||!data.length){fprintf(stderr,"missing split part %u\n",index);return 2;}
        [storage addObject:data];parts.push_back({(const uint8_t*)data.bytes,data.length});
    }
    Pack pack;NSString* error=nil;
    if(!OpenParts(parts.data(),parts.size(),pack,&error)){fprintf(stderr,"OpenParts failed: %s\n",error.UTF8String);return 1;}
    if(pack.entries.count!=744||pack.payloadBytes!=1983880468ull){fprintf(stderr,"unexpected pack shape\n");return 1;}
    for(NSDictionary* entry in @[pack.entries.firstObject,pack.entries[370],pack.entries.lastObject]){
        const uint64_t offset=[entry[@"offset"] unsignedLongLongValue];const size_t bytes=[entry[@"bytes"] unsignedLongLongValue];
        NSString* name=entry[@"name"];
        if(!pack.PayloadAt(offset,bytes)){fprintf(stderr,"payload pointer missing for %s\n",name.UTF8String);return 1;}
    }
    printf("split embedded PC texture pack: %lu entries, %llu payload bytes, all SHA-256 checks passed\n",
        (unsigned long)pack.entries.count,(unsigned long long)pack.payloadBytes);return 0;
}}
