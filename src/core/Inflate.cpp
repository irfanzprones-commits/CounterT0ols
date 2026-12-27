#include "Inflate.hpp"

#include <array>

#include "Util.hpp"

namespace gdfwr {
namespace {

struct Bits {
    const uint8_t* p;
    size_t n, i = 0;
    uint32_t buf = 0;
    int count = 0;
    bool ok = true;
    uint32_t get(int k) {  // LSB first, k <= 16
        while (count < k) {
            if (i >= n) { ok = false; return 0; }
            buf |= uint32_t(p[i++]) << count;
            count += 8;
        }
        uint32_t v = buf & ((1u << k) - 1);
        buf >>= k;
        count -= k;
        return v;
    }
};

struct Huffman {
    std::array<uint16_t, 16> counts{};
    std::array<uint16_t, 288> symbols{};
    bool build(const uint8_t* len, int num) {
        counts.fill(0);
        for (int s = 0; s < num; s++) counts[len[s]]++;
        int left = 1;
        for (int l = 1; l < 16; l++) {
            left = left * 2 - counts[size_t(l)];
            if (left < 0) return false;  // over-subscribed
        }
        std::array<uint16_t, 16> offs{};
        for (int l = 1; l < 15; l++) offs[size_t(l + 1)] = uint16_t(offs[size_t(l)] + counts[size_t(l)]);
        for (int s = 0; s < num; s++)
            if (len[s]) symbols[offs[len[s]]++] = uint16_t(s);
        return true;
    }
    int decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; l++) {
            code |= int(b.get(1));
            if (!b.ok) return -1;
            int c = counts[size_t(l)];
            if (code - first < c) return symbols[size_t(index + code - first)];
            index += c;
            first = (first + c) * 2;
            code *= 2;
        }
        return -1;
    }
};

bool block(Bits& b, const Huffman& lit, const Huffman& dist, std::vector<uint8_t>& out, size_t maxOut) {
    static constexpr uint16_t lenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static constexpr uint8_t lenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr uint16_t distBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static constexpr uint8_t distExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    while (true) {
        int s = lit.decode(b);
        if (s < 0) return false;
        if (s == 256) return true;
        if (s < 256) {
            if (out.size() >= maxOut) return false;
            out.push_back(uint8_t(s));
            continue;
        }
        s -= 257;
        if (s >= 29) return false;
        size_t len = lenBase[s] + b.get(lenExtra[s]);
        int d = dist.decode(b);
        if (d < 0 || d >= 30) return false;
        size_t back = distBase[d] + b.get(distExtra[d]);
        if (!b.ok || back > out.size() || len > maxOut - out.size()) return false;
        for (size_t k = 0; k < len; k++) out.push_back(out[out.size() - back]);
    }
}

bool inflate(Bits& b, std::vector<uint8_t>& out, size_t maxOut) {
    while (true) {
        const bool last = b.get(1) != 0;
        const uint32_t type = b.get(2);
        if (!b.ok || type == 3) return false;
        if (type == 0) {
            b.buf = 0;
            b.count = 0;  // to the byte boundary (get() never reads ahead a whole byte)
            if (b.n - b.i < 4) return false;
            const size_t len = b.p[b.i] | (size_t(b.p[b.i + 1]) << 8);
            const size_t nlen = b.p[b.i + 2] | (size_t(b.p[b.i + 3]) << 8);
            b.i += 4;
            if ((len ^ 0xFFFF) != nlen || len > b.n - b.i || len > maxOut - out.size()) return false;
            out.insert(out.end(), b.p + b.i, b.p + b.i + len);
            b.i += len;
        } else {
            Huffman lit, dist;
            std::array<uint8_t, 320> len{};
            if (type == 1) {
                for (int s = 0; s < 288; s++) len[size_t(s)] = s < 144 ? 8 : s < 256 ? 9 : s < 280 ? 7 : 8;
                lit.build(len.data(), 288);
                len.fill(5);
                dist.build(len.data(), 30);
            } else {
                const int nlit = int(b.get(5)) + 257, ndist = int(b.get(5)) + 1, ncode = int(b.get(4)) + 4;
                if (nlit > 286 || ndist > 30) return false;
                static constexpr uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                for (int i = 0; i < ncode; i++) len[order[i]] = uint8_t(b.get(3));
                Huffman cl;
                if (!b.ok || !cl.build(len.data(), 19)) return false;
                len.fill(0);
                for (int i = 0; i < nlit + ndist;) {
                    int s = cl.decode(b);
                    if (s < 0) return false;
                    if (s < 16) { len[size_t(i++)] = uint8_t(s); continue; }
                    uint8_t v = 0;
                    int rep;
                    if (s == 16) { if (!i) return false; v = len[size_t(i - 1)]; rep = 3 + int(b.get(2)); }
                    else if (s == 17) rep = 3 + int(b.get(3));
                    else rep = 11 + int(b.get(7));
                    if (i + rep > nlit + ndist) return false;
                    while (rep--) len[size_t(i++)] = v;
                }
                if (!lit.build(len.data(), nlit) || !dist.build(len.data() + nlit, ndist)) return false;
            }
            if (!block(b, lit, dist, out, maxOut)) return false;
        }
        if (last) return true;
    }
}

}  // namespace

bool gunzip(const uint8_t* d, size_t n, std::vector<uint8_t>& out, size_t maxOut) {
    out.clear();
    if (n < 18 || d[0] != 0x1F || d[1] != 0x8B || d[2] != 8 || (d[3] & 0xE0)) return false;
    const uint8_t flags = d[3];
    size_t i = 10;
    if (flags & 4) {  // extra field
        if (i + 2 > n) return false;
        i += 2 + (d[i] | (size_t(d[i + 1]) << 8));
    }
    for (int bit : {8, 16})  // file name, comment
        if (flags & bit) {
            while (i < n && d[i]) i++;
            i++;
        }
    if (flags & 2) i += 2;
    if (i + 8 > n) return false;
    Bits b{d + i, n - i - 8};
    if (!inflate(b, out, maxOut)) return false;
    auto le32 = [&](size_t at) { return uint32_t(d[at]) | (uint32_t(d[at + 1]) << 8) | (uint32_t(d[at + 2]) << 16) | (uint32_t(d[at + 3]) << 24); };
    return le32(n - 8) == crc32(out.data(), out.size()) && le32(n - 4) == uint32_t(out.size());
}

}  // namespace gdfwr
