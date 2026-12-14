// PC Wwise bank transformation entry point.
#pragma once
#include "UFRDualSensePCContent.hpp"
#include "UFRWwisePCBankCore.hpp"

namespace ufrpcbank {
// Apply the exact-match replacement table to one verified bank payload.
inline Result transform(const void* input,size_t size) {
    return detail::transform(input, size, std::begin(ufrpccontent::kReplacements),
                             std::end(ufrpccontent::kReplacements));
}
} // namespace ufrpcbank
