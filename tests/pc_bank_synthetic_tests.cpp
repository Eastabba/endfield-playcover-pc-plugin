#include "../UFRWwisePCBankCore.hpp"
#include <cstdio>
#include <cstdlib>

using Bytes = std::vector<uint8_t>;

struct SyntheticReplacement {
    uint32_t bankId, objectId;
    uint8_t type;
    const uint8_t* iosPayload;
    size_t iosSize;
    const uint8_t* pcPayload;
    size_t pcSize;
};

static void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static void append(Bytes& into, const Bytes& bytes) {
    into.insert(into.end(), bytes.begin(), bytes.end());
}

static void appendLE32(Bytes& into, uint32_t value) {
    into.insert(into.end(), {uint8_t(value), uint8_t(value >> 8),
                             uint8_t(value >> 16), uint8_t(value >> 24)});
}

static Bytes chunk(const char* tag, const Bytes& body) {
    Bytes result(tag, tag + 4);
    appendLE32(result, uint32_t(body.size()));
    append(result, body);
    return result;
}

static Bytes record(uint8_t type, uint32_t object, const Bytes& payload) {
    Bytes result{type};
    appendLE32(result, uint32_t(4 + payload.size()));
    appendLE32(result, object);
    append(result, payload);
    return result;
}

static Bytes bank(const std::vector<Bytes>& records, uint32_t version = 150) {
    Bytes header, hierarchy;
    appendLE32(header, version);
    appendLE32(header, 23);
    appendLE32(hierarchy, uint32_t(records.size()));
    for (const auto& object : records) append(hierarchy, object);
    Bytes result = chunk("BKHD", header);
    append(result, chunk("HIRC", hierarchy));
    append(result, chunk("STID", {7, 9, 11}));
    return result;
}

int main() {
    static constexpr uint8_t iosA[]{1, 2}, pcA[]{9, 8, 7};
    static constexpr uint8_t iosB[]{3, 4, 5}, pcB[]{6};
    constexpr SyntheticReplacement rules[]{
        {23, 5, 2, iosA, sizeof(iosA), pcA, sizeof(pcA)},
        {23, 6, 3, iosB, sizeof(iosB), pcB, sizeof(pcB)},
    };
    const auto first = record(2, 5, {1, 2});
    const auto second = record(3, 6, {3, 4, 5});
    const auto unrelated = record(7, 5, {82, 43});
    const auto input = bank({first, unrelated, second});
    const auto expected = bank({record(2, 5, {9, 8, 7}), unrelated, record(3, 6, {6})});
    const auto convert = [&](const Bytes& bytes) {
        return ufrpcbank::detail::transform(bytes.data(), bytes.size(), std::begin(rules), std::end(rules));
    };
    const auto converted = convert(input);
    check(converted.valid && converted.changes == 2 && converted.bytes == expected,
          "only exact records change, with correct chunk lengths and preserved unrelated bytes");
    check(input == bank({first, unrelated, second}), "input bytes stay intact");
    const auto already = convert(expected);
    check(already.valid && already.changes == 0 && already.bytes.empty(), "already converted input is idempotent");
    const auto reject = [&](const Bytes& bytes) {
        const auto result = convert(bytes);
        check(!result.valid && result.changes == 0 && result.bytes.empty(), "invalid target bank rejected atomically");
    };
    reject(bank({first, second}, 149));
    reject(bank({first}));
    reject(bank({first, first, second}));
    reject(bank({first, record(3, 6, {3, 4, 0})}));
    auto embedded = input;
    append(embedded, chunk("DATA", {1, 1}));
    reject(embedded);
    embedded = input;
    append(embedded, chunk("DIDX", {}));
    reject(embedded);
    auto duplicateHierarchy = input;
    append(duplicateHierarchy, chunk("HIRC", {0, 0, 0, 0}));
    reject(duplicateHierarchy);
    constexpr size_t trailingChunkBytes = 11;
    const auto noTrailing = convert(Bytes(input.begin(), input.end() - trailingChunkBytes));
    check(noTrailing.valid && noTrailing.changes == 2 &&
          noTrailing.bytes == Bytes(expected.begin(), expected.end() - trailingChunkBytes),
          "optional STID may be absent");
    for (size_t cut = 0; cut < input.size(); ++cut) {
        // A complete target bank without the optional trailing STID is valid.
        if (cut != input.size() - trailingChunkBytes) reject(Bytes(input.begin(), input.begin() + cut));
    }
    std::puts("PASS: public synthetic target-bank transforms and atomic rejects");
}
