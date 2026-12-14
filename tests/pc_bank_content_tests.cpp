#include "../UFRWwisePCBank.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <cstdlib>

static void check(bool ok, const char* reason) {
    if (!ok) { std::cerr << "FAIL: " << reason << '\n'; std::exit(1); }
}
static std::vector<uint8_t> read(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    check(bool(stream), "fixture must exist");
    return {std::istreambuf_iterator<char>(stream), {}};
}
using Key = std::pair<unsigned,uint32_t>;
static std::map<Key,std::vector<uint8_t>> records(const std::vector<uint8_t>& bank) {
    std::map<Key,std::vector<uint8_t>> result;
    for (size_t pos=0;pos<bank.size();) {
        uint32_t length=ufrpcbank::read32(bank.data()+pos+4);
        if (!std::memcmp(bank.data()+pos,"HIRC",4)) {
            size_t offset=pos+12;
            uint32_t count=ufrpcbank::read32(bank.data()+pos+8);
            for (uint32_t i=0;i<count;++i) {
                uint32_t size=ufrpcbank::read32(bank.data()+offset+1);
                Key key{bank[offset],ufrpcbank::read32(bank.data()+offset+5)};
                check(result.emplace(key,std::vector<uint8_t>(bank.begin()+offset+9,bank.begin()+offset+5+size)).second,
                      "fixtures have unique record IDs within their bank");
                offset+=5+size;
            }
        }
        pos+=8+length;
    }
    return result;
}
int main(int argc,char** argv) {
    check(argc==2,"supply fixture root containing ios and pc");
    std::filesystem::path root(argv[1]);
    size_t banks=0,replacements=0;
    for (const auto& entry:std::filesystem::recursive_directory_iterator(root/"ios")) {
        if (entry.path().extension()!=".bnk") continue;
        auto ios=read(entry.path()); const auto saved=ios;
        auto pc=read(root/"pc"/std::filesystem::relative(entry.path(),root/"ios"));
        auto expected=read(root/"runtime"/std::filesystem::relative(entry.path(),root/"ios"));
        auto result=ufrpcbank::transform(ios.data(),ios.size());
        check(result.valid && result.changes>0,"every affected bank converts");
        check(ios==saved,"conversion never writes into original bank");
        auto oldRecords=records(ios),newRecords=records(result.bytes),pcRecords=records(pc),expectedRecords=records(expected);
        check(oldRecords.size()==newRecords.size(),"all original objects retained");
        size_t changed=0;
        for (const auto& record:oldRecords) {
            const auto& converted=newRecords.at(record.first);
            if (record.second==converted) continue;
            check(converted==expectedRecords.at(record.first),"each changed payload equals the audited runtime content");
            if (converted!=pcRecords.at(record.first)) {
                const auto& original=pcRecords.at(record.first);
                check(record.first.first==2 && converted.size()==original.size() && original.size()>=14 &&
                      ufrpcbank::read32(original.data())==0x00040001 && original[4]>0 && original[4]<=2 &&
                      converted[4]==0,"only authored streaming Vorbis sources change transport to resident Data0");
                auto transport=original;transport[4]=0;
                std::copy(converted.begin()+9,converted.begin()+13,transport.begin()+9);
                check(transport==converted,"resident transport preserves every original PC effect byte outside type/size");
            }
            auto replacement=ufrpccontent::find(result.bankId,uint8_t(record.first.first),record.first.second,
                                                record.second.data(),record.second.size());
            check(replacement!=nullptr,"changes confined to exact approved bank/object/payload");
            ++changed;
        }
        check(changed==result.changes,"reported change count matches independently parsed changes");
        auto again=ufrpcbank::transform(result.bytes.data(),result.bytes.size());
        check(again.valid && !again.changes && again.bytes.empty(),"already PC metadata remains unchanged");
        auto wrong=ios;wrong[8]=149;
        auto rejected=ufrpcbank::transform(wrong.data(),wrong.size());
        check(!rejected.valid && rejected.bytes.empty(),"unsupported bank version cannot be partly converted");
        for (size_t cut: {size_t(0),size_t(8),size_t(15),ios.size()/2,ios.size()-1}) {
            auto truncated=ufrpcbank::transform(ios.data(),cut);
            check(!truncated.valid && truncated.bytes.empty(),"truncated bank cannot be partly converted");
        }
        auto corrupt=ios;
        // Corrupt a known original payload, keeping bank/object IDs and lengths.
        bool mutated=false;
        for (size_t pos=0;pos<corrupt.size() && !mutated;) {
            auto length=ufrpcbank::read32(corrupt.data()+pos+4);
            if (!std::memcmp(corrupt.data()+pos,"HIRC",4)) {
                size_t offset=pos+12;
                uint32_t count=ufrpcbank::read32(corrupt.data()+pos+8);
                for (uint32_t i=0;i<count;++i) {
                    uint32_t size=ufrpcbank::read32(corrupt.data()+offset+1);
                    auto replacement=ufrpccontent::find(result.bankId,corrupt[offset],
                        ufrpcbank::read32(corrupt.data()+offset+5),corrupt.data()+offset+9,size-4);
                    if (replacement) { corrupt[offset+9]^=0x80;mutated=true;break; }
                    offset+=5+size;
                }
            }
            pos+=8+length;
        }
        check(mutated,"found known payload to corrupt");
        rejected=ufrpcbank::transform(corrupt.data(),corrupt.size());
        check(!rejected.valid && rejected.bytes.empty(),"unknown payload version rejects whole bank atomically");
        replacements+=changed;++banks;
    }
    check(banks==1811 && replacements==3433,"all 1811 affected banks and 3433 exact source/sound records covered");
    std::cout << "PASS: " << banks << " banks, " << replacements << " exact PC content replacements; malformed/version guards\n";
}
