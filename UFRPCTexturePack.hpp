// Embedded PC texture-pack metadata and payload accessors.
#pragma once
#import <Foundation/Foundation.h>
#import <CommonCrypto/CommonDigest.h>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <vector>
namespace UFRPCTexturePackV1 {
struct EmbeddedPart { const uint8_t* bytes=nullptr; size_t length=0; };
struct EmbeddedSegment { const uint8_t* bytes=nullptr; size_t length=0; uint64_t base=0; };
struct Pack {
    NSArray<NSDictionary*>* entries = nil;
    const uint8_t* payload = nullptr; // non-null for a single contiguous pack (unit tests/legacy callers)
    size_t payloadBytes = 0;
    uint64_t payloadBase = 0;
    std::vector<EmbeddedSegment> segments;
    const uint8_t* FileAt(uint64_t offset,size_t length) const {
        for(const auto& segment:segments) {
            if(offset<segment.base||offset-segment.base>segment.length)continue;
            const uint64_t local=offset-segment.base;
            if(local<=segment.length&&length<=segment.length-local)return segment.bytes+local;
        }
        return nullptr;
    }
    const uint8_t* PayloadAt(uint64_t offset,size_t length) const {
        if(segments.empty()) {
            if(!payload||offset>payloadBytes||length>payloadBytes-offset)return nullptr;
            return payload+offset;
        }
        if(offset>payloadBytes||length>payloadBytes-offset)return nullptr;
        return FileAt(payloadBase+offset,length);
    }
};
// Unity TextureFormat values used by the embedded source pack. The payload
// remains in the original GPU block layout; it is never decoded to RGBA on
// the CPU. These values are checked again after construction through
// Texture2D.get_format at runtime.
static inline bool IsSupportedFormat(uint64_t format) {
    return format==4 || format==25 || format==26 || format==27; // RGBA32, BC7, BC4, BC5
}
static inline uint64_t BlockBytes(uint64_t format) {
    return format==26 ? 8 : 16; // BC4 is one channel; BC5/BC7 are 16 bytes per 4x4 block
}
static inline uint64_t MipBytes(uint64_t format,uint64_t width,uint64_t height) {
    if(format==4)return width*height*4;
    const uint64_t blocksWide=(width+3)/4,blocksHigh=(height+3)/4;
    return blocksWide*blocksHigh*BlockBytes(format);
}
static inline uint64_t FullMipBytes(uint64_t format,uint64_t width,uint64_t height,uint64_t mips,bool& valid) {
    valid=true;uint64_t total=0,mw=width,mh=height;
    for(uint64_t level=0;level<mips;++level) {
        const uint64_t bytes=MipBytes(format,mw,mh);
        if(bytes>UINT64_MAX-total){valid=false;return 0;}
        total+=bytes;
        if(level+1<mips&&mw==1&&mh==1){valid=false;return 0;}
        mw=mw>1?mw/2:1;mh=mh>1?mh/2:1;
    }
    return total;
}
static inline bool Fail(NSString** error,NSString* message) { if(error)*error=message;return false; }
static inline bool Boolean(id value) {
    return value && CFGetTypeID((__bridge CFTypeRef)value)==CFBooleanGetTypeID();
}
static inline bool Integer(id value,uint64_t low,uint64_t high,uint64_t& result) {
    if(![value isKindOfClass:NSNumber.class]||Boolean(value))return false;
    double n=[value doubleValue];
    if(!std::isfinite(n)||std::trunc(n)!=n||n<(double)low||n>(double)high)return false;
    result=[value unsignedLongLongValue];return result>=low&&result<=high;
}
static inline bool String(id value,NSUInteger limit) {
    if(![value isKindOfClass:NSString.class]||![value length]||[value length]>limit)return false;
    NSString* s=value;return s.length==strlen(s.UTF8String); // resource identities are ASCII, never truncated C strings
}
static inline bool Hex(id value,NSUInteger length) {
    if(!String(value,length)||[value length]!=length)return false;
    const char* s=[value UTF8String];for(NSUInteger i=0;i<length;++i)
        if(!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f')))return false;
    return true;
}
static inline uint64_t ReadLE(const uint8_t* bytes,size_t n) {
    uint64_t value=0;for(size_t i=0;i<n;++i)value|=(uint64_t)bytes[i]<<(8*i);return value;
}
static inline bool CopyFileRange(const std::vector<EmbeddedSegment>& segments,uint64_t offset,size_t length,uint8_t* out) {
    size_t copied=0;
    while(copied<length) {
        const EmbeddedSegment* found=nullptr;uint64_t local=0;
        for(const auto& segment:segments) {
            if(offset+copied<segment.base||offset+copied-segment.base>segment.length)continue;
            local=offset+copied-segment.base;
            if(local<segment.length){found=&segment;break;}
        }
        if(!found)return false;
        const size_t available=found->length-(size_t)local;
        const size_t amount=std::min(available,length-copied);
        if(!amount)return false;
        memcpy(out+copied,found->bytes+local,amount);copied+=amount;
    }
    return true;
}
static inline bool HashFileRange(const std::vector<EmbeddedSegment>& segments,uint64_t offset,size_t length,unsigned char digest[CC_SHA256_DIGEST_LENGTH]) {
    CC_SHA256_CTX context;CC_SHA256_Init(&context);size_t hashed=0;
    while(hashed<length) {
        const EmbeddedSegment* found=nullptr;uint64_t local=0;
        for(const auto& segment:segments) {
            if(offset+hashed<segment.base||offset+hashed-segment.base>segment.length)continue;
            local=offset+hashed-segment.base;
            if(local<segment.length){found=&segment;break;}
        }
        if(!found)return false;
        const size_t available=found->length-(size_t)local;
        const size_t amount=std::min(available,length-hashed);
        if(!amount)return false;
        CC_SHA256_Update(&context,found->bytes+local,(CC_LONG)amount);hashed+=amount;
    }
    CC_SHA256_Final(digest,&context);return true;
}
static inline bool OpenParts(const EmbeddedPart* parts,size_t partCount,Pack& result,NSString** error) {
    result=Pack{};if(error)*error=nil;
    if(!parts||!partCount)return Fail(error,@"missing-embedded-parts");
    std::vector<EmbeddedSegment> segments;segments.reserve(partCount);uint64_t totalLength=0;
    for(size_t i=0;i<partCount;++i) {
        if(!parts[i].bytes||!parts[i].length||totalLength>UINT64_MAX-parts[i].length)
            return Fail(error,@"invalid-embedded-part");
        segments.push_back({parts[i].bytes,parts[i].length,totalLength});totalLength+=parts[i].length;
    }
    if(totalLength<32)return Fail(error,@"truncated-header");
    uint8_t header[32];if(!CopyFileRange(segments,0,sizeof(header),header))return Fail(error,@"truncated-header");
    if(memcmp(header,"UFRPTX1\0",8)||ReadLE(header+8,4)!=1||ReadLE(header+24,8))return Fail(error,@"unsupported-header");
    const uint64_t manifestBytes=ReadLE(header+12,4),payloadBytes=ReadLE(header+16,8);
    if(manifestBytes<2||manifestBytes>8ull*1024*1024||payloadBytes>4ull*1024*1024*1024||
       manifestBytes>totalLength-32||payloadBytes!=totalLength-32-manifestBytes)
        return Fail(error,@"invalid-pack-length");
    std::vector<uint8_t> manifestRaw((size_t)manifestBytes);
    if(!CopyFileRange(segments,32,(size_t)manifestBytes,manifestRaw.data()))return Fail(error,@"truncated-manifest");
    NSData* json=[NSData dataWithBytes:manifestRaw.data() length:manifestRaw.size()];
    id manifest=[NSJSONSerialization JSONObjectWithData:json options:0 error:nullptr];
    if(![manifest isKindOfClass:NSDictionary.class]||
       ![manifest[@"schema"] isEqual:@"ufr.pc-texture-pack.v1"]||
       ![manifest[@"entries"] isKindOfClass:NSArray.class])return Fail(error,@"invalid-manifest");
    NSArray* entries=manifest[@"entries"];
    if(entries.count>2048)return Fail(error,@"too-many-entries");
    NSMutableSet* identities=[NSMutableSet set];uint64_t next=0;
    const uint64_t payloadBase=32+manifestBytes;
    for(id object in entries) {
        if(![object isKindOfClass:NSDictionary.class])return Fail(error,@"invalid-entry");
        NSDictionary* e=object;
        if(!String(e[@"name"],256)||[identities containsObject:e[@"name"]])return Fail(error,@"ambiguous-name");
        [identities addObject:e[@"name"]];
        uint64_t w=0,h=0,m=0,f=0,offset=0,size=0;
        if(!Integer(e[@"width"],1,16384,w)||!Integer(e[@"height"],1,16384,h)||
           !Integer(e[@"mip_count"],1,15,m)||!Integer(e[@"format"],1,255,f)||!IsSupportedFormat(f)||
           !Boolean(e[@"linear"])||!Integer(e[@"offset"],0,4ull*1024*1024*1024,offset)||
           !Integer(e[@"bytes"],1,4ull*1024*1024*1024,size)||!Hex(e[@"sha256"],64))return Fail(error,@"invalid-texture-layout");
        bool validMips=false;const uint64_t expected=FullMipBytes(f,w,h,m,validMips);
        if(!validMips)return Fail(error,@"invalid-mip-layout");
        if((f==26||f==27)&&![e[@"linear"] boolValue])return Fail(error,@"compressed-linear-format-required");
        if(size!=expected||offset!=next||offset>payloadBytes||size>payloadBytes-offset)return Fail(error,@"mip-payload-bounds");
        NSDictionary* source=e[@"source"];
        if(![source isKindOfClass:NSDictionary.class]||!String(source[@"logical_name"],1024)||
           !Hex(source[@"file_md5"],32)||!String(source[@"container"],1024))return Fail(error,@"missing-source-provenance");
        NSDictionary* target=e[@"target"];
        if(![target isKindOfClass:NSDictionary.class])return Fail(error,@"missing-target-policy");
        if([target[@"mode"] isEqual:@"material"]) {
            uint64_t tw=0,th=0,tf=0,tm=0;
            if(!Boolean(target[@"verified"])||![target[@"verified"] boolValue]||
               !String(target[@"material"],256)||!String(target[@"shader"],256)||!String(target[@"slot"],256)||
               !String(target[@"evidence"],2048)||!Integer(target[@"width"],1,16384,tw)||
               !Integer(target[@"height"],1,16384,th)||!Integer(target[@"format"],1,255,tf)||
               !Integer(target[@"mip_count"],1,15,tm))return Fail(error,@"unverified-material-target");
            id additional=target[@"additional_materials"];
            if(additional) {
                if(![additional isKindOfClass:NSArray.class]||[(NSArray*)additional count]>32)return Fail(error,@"invalid-additional-materials");
                NSMutableSet* names=[NSMutableSet setWithObject:target[@"material"]];
                for(id candidate in additional) {
                    if(![candidate isKindOfClass:NSDictionary.class]||!String(candidate[@"material"],256)||
                       !String(candidate[@"shader"],256)||[names containsObject:candidate[@"material"]])
                        return Fail(error,@"ambiguous-additional-material");
                    [names addObject:candidate[@"material"]];
                }
            }
        } else if([target[@"mode"] isEqual:@"auto"]) {
            if(!String(target[@"evidence"],2048))return Fail(error,@"missing-auto-target-evidence");
            id slots=target[@"slots"];
            if(![slots isKindOfClass:NSArray.class]||[(NSArray*)slots count]<1||[(NSArray*)slots count]>32)return Fail(error,@"invalid-auto-target-slots");
            NSMutableSet* slotNames=[NSMutableSet set];
            for(id slot in slots) {
                if(!String(slot,128)||[slotNames containsObject:slot])return Fail(error,@"ambiguous-auto-target-slot");
                [slotNames addObject:slot];
            }
        } else if(![target[@"mode"] isEqual:@"probe"])return Fail(error,@"unsupported-target-policy");
        unsigned char digest[CC_SHA256_DIGEST_LENGTH];
        if(!HashFileRange(segments,payloadBase+offset,(size_t)size,digest))return Fail(error,@"payload-range-unavailable");
        NSMutableString* actual=[NSMutableString stringWithCapacity:64];
        for(auto b:digest)[actual appendFormat:@"%02x",b];
        if(![actual isEqual:e[@"sha256"]])return Fail(error,@"payload-hash-mismatch");
        next+=size;
    }
    if(next!=payloadBytes)return Fail(error,@"unreferenced-payload");
    result.entries=entries;result.payloadBytes=(size_t)payloadBytes;result.payloadBase=payloadBase;result.segments=std::move(segments);
    result.payload=result.PayloadAt(0,result.payloadBytes);return true;
}
static inline bool Open(const void* bytes,size_t length,Pack& result,NSString** error) {
    EmbeddedPart part{(const uint8_t*)bytes,length};return OpenParts(&part,1,result,error);
}
}
