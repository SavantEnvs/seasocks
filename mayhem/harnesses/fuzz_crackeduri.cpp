// seasocks::CrackedUri (public header seasocks/util/CrackedUri.h): path splitting, query
// parsing, percent-decoding, shift().
#include "seasocks/util/CrackedUri.h"

#include <cstdint>
#include <stdexcept>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string in(reinterpret_cast<const char*>(data), size);
    try {
        seasocks::CrackedUri uri(in);
        size_t n = uri.path().size();
        for (const auto& kv : uri.queryParams()) {
            uri.hasParam(kv.first);
            uri.queryParam(kv.first, "def");
            n += uri.allQueryParams(kv.first).size();
        }
        auto u = uri;
        for (int i = 0; i < 8; i++)
            u = u.shift();
        (void) n;
    } catch (const std::exception&) {
        // CrackedUri throws std::runtime_error on malformed input by contract.
    }
    return 0;
}
