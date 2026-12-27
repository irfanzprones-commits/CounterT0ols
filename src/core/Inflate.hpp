// A small gzip (RFC 1952 / 1951) decoder, so that core/ needs no library. Checks the CRC and the length.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gdfwr {

// false = damaged data, or more than maxOut bytes
bool gunzip(const uint8_t* d, size_t n, std::vector<uint8_t>& out, size_t maxOut);

}  // namespace gdfwr
