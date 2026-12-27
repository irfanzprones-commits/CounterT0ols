#include "Readers.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <string_view>

#include "Inflate.hpp"
#include "Util.hpp"

namespace gdfwr {
namespace {

constexpr size_t kMaxInputs = 2'000'000;

ParseResult damaged(const std::string& what) {
    ParseResult r;
    r.errorCode = std::string(code::ImportFileDamaged);
    r.errorText = what;
    return r;
}
ParseResult refused(const std::string& what) {
    ParseResult r;
    r.errorCode = std::string(code::ImportUnknownFormat);
    r.errorText = what;
    return r;
}
uint64_t readLe(const uint8_t* p, size_t k) {
    uint64_t v = 0;
    for (size_t i = 0; i < k; i++) v |= uint64_t(p[i]) << (8 * i);
    return v;
}
double asDouble(uint64_t bits) { double d; std::memcpy(&d, &bits, 8); return d; }
float asFloat(uint32_t bits) { float f; std::memcpy(&f, &bits, 4); return f; }
bool goodFps(double f) { return std::isfinite(f) && f > 0 && f <= 1e6; }

// ---- GDR 1 JSON ----------------------------------------------------------------------------
struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    double num = 0;
    std::string str;
    std::vector<Json> items;
    std::map<std::string, Json> fields;
    const Json* get(const char* k) const {
        auto it = fields.find(k);
        return it == fields.end() ? nullptr : &it->second;
    }
};

struct JsonParser {
    const char* p;
    const char* end;
    size_t values = 0;
    void space() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    bool eat(char c) { space(); if (p < end && *p == c) { p++; return true; } return false; }
    bool word(std::string_view w) {
        if (size_t(end - p) < w.size() || std::string_view(p, w.size()) != w) return false;
        p += w.size();
        return true;
    }
    bool text(std::string& s) {
        if (!eat('"')) return false;
        while (p < end && *p != '"') {
            char c = *p++;
            if (c != '\\') { s.push_back(c); continue; }
            if (p >= end) return false;
            char e = *p++;
            if (e == 'n') s.push_back('\n');
            else if (e == 't') s.push_back('\t');
            else if (e == 'r') s.push_back('\r');
            else if (e == 'b') s.push_back('\b');
            else if (e == 'f') s.push_back('\f');
            else if (e == 'u') {  // only used in names: ASCII is kept, anything else becomes '?'
                if (end - p < 4) return false;
                unsigned v = 0;
                for (int i = 0; i < 4; i++) {
                    char h = *p++;
                    int d = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
                    if (d < 0) return false;
                    v = v * 16 + unsigned(d);
                }
                s.push_back(v < 0x80 ? char(v) : '?');
            } else s.push_back(e);
        }
        return p < end && *p++ == '"';
    }
    // by hand: std::from_chars for double is missing on some targets and strtod follows the locale
    bool number(double& out) {
        const bool neg = p < end && *p == '-';
        if (neg) p++;
        double v = 0;
        bool any = false;
        auto digit = [&] { return p < end && *p >= '0' && *p <= '9'; };
        while (digit()) { v = v * 10 + (*p++ - '0'); any = true; }
        int scale = 0;
        if (p < end && *p == '.') { p++; while (digit()) { v = v * 10 + (*p++ - '0'); scale--; } }
        if (p < end && (*p == 'e' || *p == 'E')) {
            p++;
            bool down = false;
            if (p < end && (*p == '+' || *p == '-')) down = *p++ == '-';
            int e = 0;
            while (digit()) { e = e * 10 + (*p++ - '0'); if (e > 400) return false; }
            scale += down ? -e : e;
        }
        out = (neg ? -v : v) * std::pow(10.0, scale);
        return any;
    }
    bool value(Json& v, int depth) {
        space();
        if (p >= end || depth > 32 || ++values > 16'000'000) return false;
        if (*p == '{') {
            p++;
            v.type = Json::Object;
            if (eat('}')) return true;
            do {
                std::string k;
                if (!text(k) || !eat(':') || !value(v.fields[k], depth + 1)) return false;
            } while (eat(','));
            return eat('}');
        }
        if (*p == '[') {
            p++;
            v.type = Json::Array;
            if (eat(']')) return true;
            do {
                v.items.emplace_back();
                if (!value(v.items.back(), depth + 1)) return false;
            } while (eat(','));
            return eat(']');
        }
        if (*p == '"') { v.type = Json::String; return text(v.str); }
        if (word("true")) { v.type = Json::Bool; v.num = 1; return true; }
        if (word("false")) { v.type = Json::Bool; return true; }
        if (word("null")) return true;
        v.type = Json::Number;
        return number(v.num);
    }
};

double numberOr(const Json* j, double def) { return j && (j->type == Json::Number || j->type == Json::Bool) ? j->num : def; }
bool whole(double v, double max) { return std::isfinite(v) && v >= 0 && v <= max && v == std::floor(v); }

class GdrJsonReader final : public IFormatReader {
public:
    bool detect(const uint8_t* d, size_t n) const override {
        std::string_view s(reinterpret_cast<const char*>(d), n);
        if (s.starts_with("\xEF\xBB\xBF")) s.remove_prefix(3);
        const size_t first = s.find_first_not_of(" \t\r\n");
        return first != std::string_view::npos && s[first] == '{' && s.find("\"inputs\"") != std::string_view::npos;
    }
    FormatInfo info() const override { return {"GDR JSON", {".json"}, "GDReplayFormat 1 as JSON (not the MessagePack form).", false, true}; }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        const char* begin = reinterpret_cast<const char*>(d);
        if (n >= 3 && std::string_view(begin, 3) == "\xEF\xBB\xBF") { begin += 3; n -= 3; }
        JsonParser jp{begin, begin + n};
        Json root;
        if (!jp.value(root, 0) || root.type != Json::Object) return damaged("The JSON cannot be parsed.");
        const Json* inputs = root.get("inputs");
        if (!inputs || inputs->type != Json::Array || inputs->items.size() > kMaxInputs) return damaged("The JSON has no usable \"inputs\" list.");
        ParseResult r;
        SourceMacro& m = r.macro;
        m.formatName = "GDR JSON";
        m.formatVersion = "1";
        m.fps = numberOr(root.get("framerate"), 240);
        if (!goodFps(m.fps)) return damaged("Bad framerate.");
        const double seed = numberOr(root.get("seed"), -1);
        if (whole(seed, 9e15)) m.seed = int64_t(seed);
        const double gv = numberOr(root.get("gameVersion"), 0);
        if (std::isfinite(gv) && gv >= 0 && gv < 1e6) m.gameVersion = int(gv);
        if (const Json* level = root.get("level")) {
            const double id = numberOr(level->get("id"), 0);
            if (whole(id, 9e15) && id > 0) m.levelId = int64_t(id);
            if (const Json* name = level->get("name")) m.levelName = name->str;
        }
        if (const Json* bot = root.get("bot"))
            if (const Json* name = bot->get("name")) m.botName = name->str;
        for (const Json& in : inputs->items) {
            const double frame = numberOr(in.get("frame"), -1), button = numberOr(in.get("btn"), -1);
            const Json* down = in.get("down");
            if (!whole(frame, 1e12) || !whole(button, 255) || !down) return damaged("An input has no valid frame, btn or down.");
            m.inputs.push_back({uint64_t(frame), uint8_t(button), numberOr(in.get("2p"), 0) != 0, numberOr(down, 0) != 0});
        }
        r.ok = true;
        return r;
    }
};

// ---- Silicate 3 ----------------------------------------------------------------------------
// "SLC3RPLY", u16 metadata size (64), f64 tps, u64 seed, ... ; then atoms (u32 id, u64 size) and one footer byte.
// The action atom (id 1) is a u64 count followed by sections. Layout from the slc_oxide library.
class Slc3Reader final : public IFormatReader {
public:
    bool detect(const uint8_t* d, size_t n) const override { return n >= 8 && std::memcmp(d, "SLC3RPLY", 8) == 0; }
    FormatInfo info() const override { return {"Silicate 3", {".slc"}, "Version 3 only; no TPS changes, deaths or restarts.", false, true}; }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (!detect(d, n)) return refused("Only Silicate 3 .slc files are supported (not version 1 or 2).");
        if (n < 74 || readLe(d + 8, 2) != 64) return damaged("Silicate header is damaged.");
        ParseResult r;
        SourceMacro& m = r.macro;
        m.formatName = "Silicate";
        m.formatVersion = "3";
        m.fps = asDouble(readLe(d + 10, 8));
        if (!goodFps(m.fps)) return damaged("Bad TPS.");
        m.seed = int64_t(readLe(d + 18, 8));
        size_t i = 74;
        bool haveActions = false;
        while (n - i >= 12) {
            const uint32_t id = uint32_t(readLe(d + i, 4));
            const uint64_t size = readLe(d + i + 4, 8);
            i += 12;
            if (id != 1) {
                if (size > n - i) return damaged("Silicate file is cut off.");
                i += size_t(size);
                continue;
            }
            if (haveActions || n - i < 8) return damaged("Silicate action block is damaged.");
            haveActions = true;
            const uint64_t count = readLe(d + i, 8);
            i += 8;
            if (count > kMaxInputs) return damaged("Too many inputs.");
            uint64_t frame = 0, actions = 0;
            while (actions < count) {
                if (n - i < 2) return damaged("Silicate file is cut off.");
                const unsigned head = unsigned(readLe(d + i, 2));
                i += 2;
                const unsigned type = head >> 14;
                if (type == 2) return refused("The macro contains a restart, death or TPS change. That is not supported.");
                if (type > 2) return damaged("Unknown Silicate section.");
                const size_t bytes = size_t(1) << ((head >> 12) & 3);
                const size_t length = size_t(1) << ((head >> 8) & 15);
                const uint64_t repeats = type == 1 ? uint64_t(1) << ((head >> 3) & 31) : 1;
                if (length > (n - i) / bytes) return damaged("Silicate file is cut off.");
                for (uint64_t k = 0; k < repeats; k++) {
                    for (size_t j = 0; j < length; j++) {
                        const uint64_t state = readLe(d + i + j * bytes, bytes);
                        const uint8_t button = (state >> 2) & 3;
                        const bool p2 = state & 2;
                        frame += state >> 4;
                        if (frame > uint64_t(1e12)) return damaged("A frame number is too large.");
                        actions += button ? 1 : 2;  // button 0 = "swift": press and release on the same frame
                        if (actions > count) return damaged("More inputs than the header says.");
                        if (button) m.inputs.push_back({frame, button, p2, bool(state & 1)});
                        else {
                            m.inputs.push_back({frame, kJump, p2, true});
                            m.inputs.push_back({frame, kJump, p2, false});
                        }
                    }
                }
                i += length * bytes;
            }
        }
        // Silicate writes 0xCC at the end; some converters write 0x00
        if (!haveActions || n - i != 1 || (d[i] != 0xCC && d[i] != 0x00)) return damaged("Silicate file is damaged or cut off.");
        r.ok = true;
        return r;
    }
};

// ---- xdBot compressed (.cml), version 7 ----------------------------------------------------
// magic, varint version, varint size, gzip. The payload is a bit stream (MSB first).
struct CmlBits {
    const uint8_t* p;
    size_t n;
    bool scrambled;
    size_t pos = 0;  // in bits
    bool ok = true;
    uint64_t bits(int k) {
        uint64_t v = 0;
        for (int i = 0; i < k; i++, pos++) {
            if (pos / 8 >= n) { ok = false; return 0; }
            v = (v << 1) | ((p[pos / 8] >> (7 - pos % 8)) & 1);
        }
        return v;
    }
    uint64_t varint() {
        uint64_t v = 0;
        for (int s = 0; s < 64; s += 7) {
            const bool more = bits(1) != 0;
            v |= bits(7) << s;
            if (!more || !ok) return v;
        }
        ok = false;
        return 0;
    }
    int64_t signedInt() {
        const uint64_t u = varint();
        return int64_t(u >> 1) ^ -int64_t(u & 1);
    }
    std::string text() {
        const uint64_t len = varint();
        std::string s;
        if (len > 65535) ok = false;
        for (size_t i = 0; ok && i < len; i++) {
            uint8_t c = uint8_t(bits(8));
            if (scrambled) c ^= uint8_t(i * 0x3D + 0xA7 + (i >> 1) * 0x11);
            s.push_back(char(c));
        }
        return s;
    }
};

class CmlReader final : public IFormatReader {
public:
    bool detect(const uint8_t* d, size_t n) const override {
        static constexpr uint8_t magic[4] = {0xD7, 0x8A, 0x3E, 0x91};
        return n >= 6 && (std::memcmp(d, magic, 4) == 0 || std::memcmp(d, "CML\0", 4) == 0);
    }
    FormatInfo info() const override { return {"xdBot CML", {".cml"}, "Version 7 only; sub-frame timing is refused.", false, true}; }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (!detect(d, n)) return damaged("Not a CML file.");
        size_t i = 4;
        auto varint = [&](uint64_t& v) {
            v = 0;
            for (int s = 0; s < 64 && i < n; s += 7) {
                const uint8_t b = d[i++];
                v |= uint64_t(b & 0x7F) << s;
                if (!(b & 0x80)) return true;
            }
            return false;
        };
        uint64_t version = 0, size = 0;
        if (!varint(version)) return damaged("CML header is damaged.");
        if (version != 7) return refused("CML version " + std::to_string(version) + " is not supported (only version 7).");
        std::vector<uint8_t> data;
        if (!varint(size) || size > 64u << 20 || !gunzip(d + i, n - i, data, size_t(size)) || data.size() != size)
            return damaged("CML compressed data is damaged.");

        CmlBits b{data.data(), data.size(), d[0] == 0xD7};
        ParseResult r;
        SourceMacro& m = r.macro;
        m.formatName = "xdBot CML";
        m.formatVersion = "7";
        b.text();  // author
        b.text();  // description
        b.bits(32);  // accuracy
        b.bits(32);  // duration
        b.bits(32);  // speedhack
        m.fps = asFloat(uint32_t(b.bits(32)));
        b.signedInt();
        b.signedInt();
        b.bits(1);
        b.signedInt();  // last frame
        m.botName = b.text();
        b.text();  // bot version
        const uint64_t level = b.varint();  // the level ID in the sample (other readers label this field "seed")
        if (level) m.levelId = int64_t(level);
        m.levelName = b.text();
        const uint64_t count = b.varint();
        if (!b.ok || !goodFps(m.fps) || count > kMaxInputs) return damaged("CML metadata is damaged.");
        constexpr int64_t kSubtick = 1'000'000;  // times are in millionths of a frame
        int64_t time = 0;
        for (uint64_t k = 0; k < count; k++) {
            const int64_t delta = b.bits(1) ? kSubtick : b.signedInt();
            const uint8_t flags = uint8_t(b.bits(8));
            if (!b.ok || delta < -kSubtick * 100'000'000 || delta > kSubtick * 100'000'000) return damaged("CML inputs are damaged.");
            time += delta;
            if (time < 0 || time > kSubtick * 100'000'000) return damaged("A CML frame number is out of range.");
            if (time % kSubtick) return refused("The macro has sub-frame timing. It is refused, not rounded.");
            m.inputs.push_back({uint64_t(time / kSubtick), uint8_t((flags >> 2) & 15), bool(flags & 2), bool(flags & 1)});
        }
        // the frame fixes that follow are position corrections, not inputs: not read
        r.ok = true;
        return r;
    }
};

// ---- AML -----------------------------------------------------------------------------------
class AmlReader final : public IFormatReader {
public:
    bool detect(const uint8_t* d, size_t n) const override { return n >= 8 && std::memcmp(d, "AML", 3) == 0; }
    FormatInfo info() const override { return {"AML", {".aml"}, "Recognised only: the input data cannot be decoded.", false, true}; }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (!detect(d, n)) return damaged("Not an AML file.");
        if (uint32_t(readLe(d + n - 4, 4)) != crc32(d, n - 4)) return damaged("AML checksum does not match.");
        return refused("AML import is not supported: the file is intact, but how its inputs are encoded is unknown.");
    }
};

}  // namespace

const IFormatReader& gdrJsonReader() { static const GdrJsonReader r; return r; }
const IFormatReader& slc3Reader() { static const Slc3Reader r; return r; }
const IFormatReader& cmlReader() { static const CmlReader r; return r; }
const IFormatReader& amlReader() { static const AmlReader r; return r; }

}  // namespace gdfwr
