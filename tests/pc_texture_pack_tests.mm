// Rejecting corrupt/ambiguous packs must happen before Unity or GPU mutation.
#import "../UFRPCTexturePack.hpp"
#import <CommonCrypto/CommonDigest.h>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace UFRPCTexturePackV1;
static unsigned failures=0, checks=0;
static void Expect(bool value,const char* name) { ++checks; if(!value){++failures;fprintf(stderr,"FAIL %s\n",name);} }
static NSString* Digest(NSData* data) {
    unsigned char d[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(data.bytes,(CC_LONG)data.length,d);
    NSMutableString* s=[NSMutableString string]; for(auto b:d)[s appendFormat:@"%02x",b]; return s;
}
static NSMutableDictionary* Entry(void) {
    const uint8_t pixels[16]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    return [@{@"name":@"fixture_diffuse",@"width":@2,@"height":@2,@"mip_count":@1,
        @"format":@4,@"linear":@NO,@"offset":@0,@"bytes":@16,
        @"sha256":Digest([NSData dataWithBytes:pixels length:16]),
        @"source":@{@"logical_name":@"Data/Bundles/Windows/main/fixture.ab",@"file_md5":@"0123456789abcdef0123456789abcdef",
                     @"container":@"assets/fixture_diffuse.png"},
        @"target":@{@"mode":@"probe"}} mutableCopy];
}
static NSMutableData* Bytes(NSArray* entries) {
    NSData* manifest=[NSJSONSerialization dataWithJSONObject:@{@"schema":@"ufr.pc-texture-pack.v1",@"entries":entries} options:0 error:nullptr];
    const uint8_t pixels[16]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    uint8_t header[32]={ 'U','F','R','P','T','X','1',0,1,0,0,0 };
    uint32_t m=(uint32_t)manifest.length; uint64_t b=16; memcpy(header+12,&m,4);memcpy(header+16,&b,8);
    NSMutableData* data=[NSMutableData dataWithBytes:header length:32];[data appendData:manifest];[data appendBytes:pixels length:16];return data;
}
static bool Accepted(NSData* data) { Pack p;NSString* error=nil;return Open(data.bytes,data.length,p,&error); }
int main(){@autoreleasepool{
    NSMutableDictionary* e=Entry();NSMutableData* good=Bytes(@[e]);Pack p;NSString* err=nil;
    Expect(Open(good.bytes,good.length,p,&err),"valid exact 2x2 RGBA mip payload opens");
    Expect(p.entries.count==1 && p.payloadBytes==16,"view exposes only validated entries and payload");
    for(NSUInteger n: {NSUInteger(0),NSUInteger(7),NSUInteger(31),good.length-1})
        Expect(!Accepted([good subdataWithRange:NSMakeRange(0,n)]),"truncated pack rejected");
    NSMutableData* broken=[good mutableCopy];((uint8_t*)[broken mutableBytes])[broken.length-1]^=1;
    Expect(!Accepted(broken),"corrupt payload rejected before upload");
    auto bad=Entry();bad[@"width"]=@16385;Expect(!Accepted(Bytes(@[bad])),"oversized width rejected");
    bad=Entry();bad[@"width"]=@1.5;Expect(!Accepted(Bytes(@[bad])),"fractional dimension rejected");
    bad=Entry();bad[@"format"]=@25;bad[@"width"]=@4;bad[@"height"]=@4;bad[@"bytes"]=@16;
    const uint8_t bc7[16]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    bad[@"sha256"]=Digest([NSData dataWithBytes:bc7 length:16]);
    NSMutableData* compressed=[Bytes(@[bad]) mutableCopy];
    memcpy((uint8_t*)compressed.mutableBytes+compressed.length-16,bc7,16);
    Expect(Accepted(compressed),"valid BC7 platform compression accepted with exact block payload");
    bad=Entry();bad[@"mip_count"]=@3;Expect(!Accepted(Bytes(@[bad])),"impossible mip layout rejected");
    bad=Entry();bad[@"offset"]=@18446744073709551615ULL;Expect(!Accepted(Bytes(@[bad])),"overflowing payload offset rejected");
    bad=Entry();bad[@"offset"]=@1;Expect(!Accepted(Bytes(@[bad])),"unaccounted payload gaps rejected");
    bad=Entry();bad[@"bytes"]=@15;Expect(!Accepted(Bytes(@[bad])),"mip byte count mismatch rejected");
    Expect(!Accepted(Bytes(@[Entry(),Entry()])),"duplicate target identity rejected");
    bad=Entry();bad[@"target"]=@{@"mode":@"material",@"verified":@NO};
    Expect(!Accepted(Bytes(@[bad])),"unverified binding cannot become active");
    bad=Entry();bad[@"source"]=@{};Expect(!Accepted(Bytes(@[bad])),"missing provenance rejected");
    broken=[good mutableCopy];uint64_t overflow=UINT64_MAX;memcpy((uint8_t*)broken.mutableBytes+16,&overflow,8);
    Expect(!Accepted(broken),"header length overflow rejected");
    bad=Entry();bad[@"linear"]=@"false";Expect(!Accepted(Bytes(@[bad])),"ambiguous color space rejected");
    NSDictionary* mapped=@{@"mode":@"material",@"verified":@YES,@"material":@"M_body",@"shader":@"HGRP/Skin",
        @"slot":@"_BaseMap",@"evidence":@"fixture",@"width":@2,@"height":@2,@"format":@4,@"mip_count":@1};
    NSMutableDictionary* target=[mapped mutableCopy];
    target[@"additional_materials"]=@[@{@"material":@"M_brow",@"shader":@"HGRP/Eye"}];
    bad=Entry();bad[@"target"]=target;Expect(Accepted(Bytes(@[bad])),"exact additional material/shader mappings accepted");
    for(id extra in @[@"invalid",@[@"invalid"],@[@{@"material":@"M_brow",@"shader":@""}],
                     @[@{@"material":@"M_body",@"shader":@"HGRP/Eye"}],
                     @[@{@"material":@"M_brow",@"shader":@"HGRP/Eye"},@{@"material":@"M_brow",@"shader":@"HGRP/Skin"}]]) {
        target=[mapped mutableCopy];target[@"additional_materials"]=extra;bad=Entry();bad[@"target"]=target;
        Expect(!Accepted(Bytes(@[bad])),"invalid or ambiguous additional material mapping rejected");
    }
    fprintf(stdout,"pc texture pack: %u/%u checks passed\n",checks-failures,checks);return failures?1:0;
}}
