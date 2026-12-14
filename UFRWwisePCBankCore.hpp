// Pure Wwise bank parser and replacement transformation core.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <limits>
#include <algorithm>

// The game owns every input buffer. Build a separate bank containing only the
// PC-authored Motion records; never modify a game resource or its memory view.
namespace ufrpcbank {
inline uint32_t read32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1])<<8) | (uint32_t(p[2])<<16) | (uint32_t(p[3])<<24);
}
inline void append32(std::vector<uint8_t>& out,uint32_t value) {
    for (unsigned i=0;i<4;++i) out.push_back(uint8_t(value>>(8*i)));
}
struct Result {
    bool valid=false;
    uint32_t bankId=0;
    size_t changes=0;
    std::vector<uint8_t> bytes;
};
namespace detail {
template<class Replacement>
inline Result transform(const void* input, size_t size,
                        const Replacement* begin, const Replacement* end) {
    Result result;
    if (!input || size<16 || size>64u*1024u*1024u) return result;
    const auto* data=static_cast<const uint8_t*>(input);
    if (std::memcmp(data,"BKHD",4) || read32(data+4)<8 || read32(data+4)>size-8 || read32(data+8)!=150) return result;
    result.bankId=read32(data+12);
    const auto* first=std::lower_bound(begin,end,
        result.bankId,[](const auto& item,uint32_t bank){return item.bankId<bank;});
    const auto* last=std::upper_bound(first,end,result.bankId,
        [](uint32_t bank,const auto& item){return bank<item.bankId;});
    size_t expected=size_t(last-first);
    if (!expected) { result.valid=true;return result; }
    struct Record { size_t offset,length;const Replacement* replacement; };
    std::vector<Record> records;
    size_t hirc=0,hircEnd=0,seen=0,changes=0;
    std::vector<uint32_t> seenKeys;
    for (size_t pos=0;pos<size;) {
        if (size-pos<8) return result;
        size_t length=read32(data+pos+4);
        if (length>size-pos-8) return result;
        if (!std::memcmp(data+pos,"BKHD",4) && pos!=0) return result;
        // Verified target banks have no embedded media. Reject a future
        // embedded-media layout instead of silently changing its alignment.
        if (!std::memcmp(data+pos,"DATA",4) || !std::memcmp(data+pos,"DIDX",4)) return result;
        if (!std::memcmp(data+pos,"HIRC",4)) {
            if (hirc || length<4) return result;
            hirc=pos;hircEnd=pos+8+length;
            uint32_t count=read32(data+pos+8);
            if (count>(length-4)/9) return result;
            size_t offset=pos+12;
            for (uint32_t i=0;i<count;++i) {
                if (hircEnd-offset<9) return result;
                uint8_t type=data[offset];uint32_t bytes=read32(data+offset+1),id=read32(data+offset+5);
                if (bytes<4 || bytes>hircEnd-offset-5) return result;
                const Replacement* replacement=nullptr;
                for (const auto* candidate=first;candidate!=last;++candidate) {
                    const auto& item=*candidate;
                    if (item.type!=type || item.objectId!=id) continue;
                    // A known key with unknown bytes means the installed bank
                    // is a different version. Reject the entire conversion.
                    bool ios=item.iosSize==bytes-4 && !std::memcmp(item.iosPayload,data+offset+9,item.iosSize);
                    bool pc=item.pcSize==bytes-4 && !std::memcmp(item.pcPayload,data+offset+9,item.pcSize);
                    if (!ios && !pc) return result;
                    uint32_t key=uint32_t(&item-first);
                    for (uint32_t old:seenKeys) if (old==key) return result;
                    seenKeys.push_back(key);++seen;
                    if (ios) { replacement=&item;++changes; }
                    break;
                }
                records.push_back({offset,size_t(bytes)+5,replacement});
                offset+=5+bytes;
            }
            if (offset!=hircEnd) return result;
        }
        pos+=8+length;
    }
    if (!hirc || seen!=expected) return result;
    result.valid=true;
    if (!changes) return result;
    size_t newLength=4;
    for (const auto& record:records) newLength+=record.replacement?9+record.replacement->pcSize:record.length;
    if (newLength>std::numeric_limits<uint32_t>::max()) { result.valid=false;return result; }
    auto& out=result.bytes;
    out.reserve(size-(hircEnd-hirc-8)+newLength);
    out.insert(out.end(),data,data+hirc+4);append32(out,uint32_t(newLength));
    out.insert(out.end(),data+hirc+8,data+hirc+12);
    for (const auto& record:records) {
        if (!record.replacement) { out.insert(out.end(),data+record.offset,data+record.offset+record.length);continue; }
        const auto& item=*record.replacement;
        out.push_back(item.type);append32(out,uint32_t(item.pcSize+4));append32(out,item.objectId);
        out.insert(out.end(),item.pcPayload,item.pcPayload+item.pcSize);
    }
    out.insert(out.end(),data+hircEnd,data+size);
    result.changes=changes;
    return result;
}
} // namespace detail

} // namespace ufrpcbank
