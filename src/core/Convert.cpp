// The bot formats of matcool's gd-macro-converter (MIT License, Copyright (c) 2021 mat), ported to C++.
//
// MIT License
//
// Copyright (c) 2021 mat
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// Only FRAME based macros can be read: an x-position cannot be turned into a tick without playing the level, so those are refused.
#include <algorithm>
#include <cstring>

#include "Formats.hpp"
#include "Json.hpp"
#include "Readers.hpp"
#include "Session.hpp"

namespace gdfwr {
namespace {

constexpr size_t kMaxInputs = 2'000'000;
constexpr uint64_t kMaxFrame = 1'000'000'000'000;

// ---- bytes, little endian ------------------------------------------------------------------
uint32_t u32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
float f32(const uint8_t* p) { const uint32_t v = u32(p); float f; std::memcpy(&f, &v, 4); return f; }
using Bytes = std::vector<uint8_t>;
void put8(Bytes& o, uint32_t v) { o.push_back(uint8_t(v)); }
void put16(Bytes& o, uint32_t v) { put8(o, v); put8(o, v >> 8); }
void put32(Bytes& o, uint32_t v) { put16(o, v); put16(o, v >> 16); }
void putF(Bytes& o, float f) { uint32_t v; std::memcpy(&v, &f, 4); put32(o, v); }
void putS(Bytes& o, const std::string& s) { o.insert(o.end(), s.begin(), s.end()); }

std::string_view view(const uint8_t* d, size_t n) {
    std::string_view s(reinterpret_cast<const char*>(d), n);
    if (s.starts_with("\xEF\xBB\xBF")) s.remove_prefix(3);
    return s;
}
bool jsonWith(const uint8_t* d, size_t n, std::string_view key) {
    const auto s = view(d, n);
    const size_t first = s.find_first_not_of(" \t\r\n");
    return first != std::string_view::npos && s[first] == '{' && s.find(key) != std::string_view::npos;
}

// ---- common parse results ------------------------------------------------------------------
ParseResult damaged(const std::string& what) {
    ParseResult r;
    r.errorCode = std::string(code::ImportFileDamaged);
    r.errorText = what;
    return r;
}
ParseResult xPosition(const std::string& name) {
    ParseResult r;
    r.errorCode = std::string(code::ImportUnknownFormat);
    r.errorText = name + ": this macro stores x-positions, not frames. Record or convert it as a FRAME macro in the bot.";
    return r;
}
ParseResult finish(const std::string& name, double fps, std::vector<SourceInput> inputs) {
    // FPS stored as a float or as a delta (1/240) is off by a few millionths: snap it, or the 240 / FPS test refuses it
    if (std::isfinite(fps) && std::fabs(fps - std::round(fps)) < 0.01) fps = std::round(fps);
    if (!std::isfinite(fps) || fps <= 0 || fps > 1e6) return damaged(name + ": bad FPS.");
    if (inputs.size() > kMaxInputs) return damaged(name + ": too many inputs.");
    ParseResult r;
    r.ok = true;
    r.macro.formatName = name;
    r.macro.formatVersion = "1";
    r.macro.fps = fps;
    r.macro.inputs = std::move(inputs);
    return r;
}
SourceInput input(uint64_t frame, bool down, bool p2) { return {frame, kJump, p2, down}; }

// fixed size records after a header
template <class F>
ParseResult records(const std::string& name, const uint8_t* d, size_t n, size_t header, size_t size, double fps, F one) {
    if (n < header || (n - header) % size != 0 || (n - header) / size > kMaxInputs) return damaged(name + " file is cut off or damaged.");
    std::vector<SourceInput> in;
    in.reserve((n - header) / size);
    for (size_t i = header; i < n; i += size) in.push_back(one(d + i));
    return finish(name, fps, std::move(in));
}

class Reader : public IFormatReader {
public:
    Reader(const char* name, std::vector<std::string> ext) : m_name(name), m_ext(std::move(ext)) {}
    bool detect(const uint8_t*, size_t) const override { return false; }  // no magic: chosen by the extension
    FormatInfo info() const override { return {m_name, m_ext, "Frame macros only.", true, true}; }
protected:
    std::string m_name;
    std::vector<std::string> m_ext;
};

// ---- ReplayBot, and the Universal format that the converter also saves as .replay ------------
class ReplayReader final : public Reader {
public:
    ReplayReader() : Reader("ReplayBot", {".replay"}) {}
    bool detect(const uint8_t* d, size_t n) const override { return n >= 4 && std::memcmp(d, "RPLY", 4) == 0; }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (detect(d, n)) {
            if (n < 10 || (d[4] != 1 && d[4] != 2)) return damaged("Unsupported ReplayBot version.");
            if (d[4] == 1 || d[5] != 1) return xPosition(m_name);
            return records(m_name, d, n, 10, 5, f32(d + 6), [](const uint8_t* p) { return input(u32(p), p[4] & 1, (p[4] >> 1) != 0); });
        }
        // Universal: f32 fps, u8 type (1 = frames, 2 = x and frames), then records. An old ReplayBot file fails these tests.
        const size_t size = n >= 5 && d[4] == 2 ? 9 : 5;
        if (n < 10 || (d[4] != 1 && d[4] != 2) || (n - 5) % size != 0) return xPosition(m_name);
        uint64_t last = 0;
        for (size_t i = 5; i < n; i += size) {
            const uint64_t frame = u32(d + i + size - 4);
            if (d[i] > 3 || frame < last) return xPosition(m_name);
            last = frame;
        }
        return records("Universal Replay", d, n, 5, size, f32(d), [size](const uint8_t* p) { return input(u32(p + size - 4), p[0] & 1, (p[0] >> 1) != 0); });
    }
};

class ZbfReader final : public Reader {
public:
    ZbfReader() : Reader("zBot frame", {".zbf"}) {}
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (n < 8) return damaged("zBot file is cut off.");
        const double step = double(f32(d)) * double(f32(d + 4));  // delta * speedhack
        if (!(step > 0)) return damaged("zBot header is damaged.");
        return records(m_name, d, n, 8, 6, 1.0 / step, [](const uint8_t* p) { return input(u32(p), p[4] == 0x31, p[5] != 0x31); });
    }
};

class KdReader final : public Reader {
public:
    KdReader() : Reader("KD-BOT", {".kd"}) {}
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (n < 4) return damaged("KD-BOT file is cut off.");
        return records(m_name, d, n, 4, 6, f32(d), [](const uint8_t* p) { return input(u32(p), p[4] != 0, p[5] != 0); });
    }
};

class RushReader final : public Reader {
public:
    RushReader() : Reader("Rush", {".rsh"}) {}
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (n < 2) return damaged("Rush file is cut off.");
        return records(m_name, d, n, 2, 5, double(d[0] | d[1] << 8), [](const uint8_t* p) { return input(u32(p), p[4] & 1, (p[4] >> 1) != 0); });
    }
};

class YBotReader final : public Reader {
public:
    YBotReader() : Reader("yBot frame", {".dat"}) {}
    bool detect(const uint8_t* d, size_t n) const override { return n >= 4 && std::memcmp(d, "ybot", 4) == 0; }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        if (!detect(d, n) || n < 12 || u32(d + 8) > kMaxInputs || n != 12 + size_t(u32(d + 8)) * 8) return damaged("yBot file is damaged or another version.");
        return records(m_name, d, n, 12, 8, f32(d + 4), [](const uint8_t* p) { return input(u32(p), (u32(p + 4) & 2) != 0, (u32(p + 4) & 1) != 0); });
    }
};

// ---- text ----------------------------------------------------------------------------------
std::vector<std::string_view> words(std::string_view& s) {  // the words of the next line
    const size_t nl = s.find('\n');
    std::string_view line = s.substr(0, nl);
    s.remove_prefix(nl == std::string_view::npos ? s.size() : nl + 1);
    std::vector<std::string_view> out;
    for (size_t i = 0; (i = line.find_first_not_of(" \t\r", i)) != std::string_view::npos;) {
        const size_t e = std::min(line.find_first_of(" \t\r", i), line.size());
        out.push_back(line.substr(i, e - i));
        i = e;
    }
    return out;
}
bool integer(std::string_view w, uint64_t& v) {
    if (w.empty()) return false;
    v = 0;
    for (char c : w) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + uint64_t(c - '0');
        if (v > kMaxFrame) return false;
    }
    return true;
}
bool decimal(std::string_view w, double& v) {
    JsonParser p{w.data(), w.data() + w.size()};
    return p.number(v) && p.p == p.end;
}

class XBotReader final : public Reader {
public:
    XBotReader() : Reader("xBot", {".xbot"}) {}
    bool detect(const uint8_t* d, size_t n) const override { return view(d, n).starts_with("fps:"); }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        auto s = view(d, n);
        const auto first = words(s);
        double fps = 0;
        if (first.size() != 2 || first[0] != "fps:" || !decimal(first[1], fps)) return damaged("xBot header is damaged.");
        const auto mode = words(s);
        if (mode.size() == 1 && mode[0] == "pro_plus") return xPosition(m_name);
        if (mode.size() != 1 || mode[0] != "frames") return damaged("xBot header is damaged.");
        std::vector<SourceInput> in;
        while (!s.empty()) {
            const auto w = words(s);
            if (w.empty()) continue;
            uint64_t state = 0, frame = 0;
            if (w.size() != 2 || !integer(w[0], state) || !integer(w[1], frame) || state > 3 || in.size() >= kMaxInputs) return damaged("An xBot line is damaged.");
            in.push_back(input(frame, state & 1, state >= 2));
        }
        return finish(m_name, fps, std::move(in));
    }
};

class TextReader final : public Reader {
public:
    TextReader() : Reader("Plain text", {".txt"}) {}
    ParseResult parse(const uint8_t* d, size_t n) const override {
        auto s = view(d, n);
        const auto first = words(s);
        double fps = 0;
        if (first.size() != 1 || !decimal(first[0], fps)) return damaged("The first line must be the FPS.");
        std::vector<SourceInput> in;
        while (!s.empty()) {
            const auto w = words(s);
            if (w.empty()) continue;
            uint64_t frame = 0;
            if (w.size() != 3 || (w[1] != "0" && w[1] != "1") || (w[2] != "0" && w[2] != "1") || in.size() >= kMaxInputs)
                return damaged("A line must be: frame hold(0/1) player2(0/1).");
            if (!integer(w[0], frame)) return xPosition(m_name);
            in.push_back(input(frame, w[1] == "1", w[2] == "1"));
        }
        return finish(m_name, fps, std::move(in));
    }
};

// ---- JSON formats --------------------------------------------------------------------------
class JsonReader : public Reader {
public:
    JsonReader(const char* name, std::vector<std::string> ext, const char* key, const char* list, const char* fps)
        : Reader(name, std::move(ext)), m_key(key), m_list(list), m_fps(fps) {}
    bool detect(const uint8_t* d, size_t n) const override { return jsonWith(d, n, m_key); }
    ParseResult parse(const uint8_t* d, size_t n) const override {
        const auto s = view(d, n);
        JsonParser jp{s.data(), s.data() + s.size()};
        Json root;
        if (!jp.value(root, 0) || root.type != Json::Object) return damaged(m_name + ": the JSON cannot be parsed.");
        const Json* list = root.get(m_list);
        if (!list || list->type != Json::Array || list->items.size() > kMaxInputs) return damaged(m_name + ": no usable input list.");
        std::vector<SourceInput> in;
        for (const Json& item : list->items)
            if (!one(root, item, in)) return damaged(m_name + ": an input is damaged.");
        // an x-position macro of these formats has every frame at 0
        if (in.size() > 2 && std::all_of(in.begin(), in.end(), [](const SourceInput& i) { return i.frame == 0; })) return xPosition(m_name);
        return finish(m_name, fps(root), std::move(in));
    }
protected:
    virtual bool one(const Json& root, const Json& item, std::vector<SourceInput>& in) const = 0;
    virtual double fps(const Json& root) const { return numberOr(root.get(m_fps), 0); }
    const char *m_key, *m_list, *m_fps;
};

class MhrReader final : public JsonReader {
public:
    MhrReader() : JsonReader("Mega Hack Replay", {".mhr.json"}, "\"events\"", "events", "fps") {}
protected:
    double fps(const Json& root) const override {
        const Json* meta = root.get("meta");
        return meta ? numberOr(meta->get("fps"), 0) : 0;
    }
    bool one(const Json&, const Json& item, std::vector<SourceInput>& in) const override {
        const Json* down = item.get("down");
        if (!down) return true;  // a physics-only frame
        const double frame = numberOr(item.get("frame"), -1);
        if (!whole(frame, double(kMaxFrame))) return false;
        in.push_back(input(uint64_t(frame), numberOr(down, 0) != 0, numberOr(item.get("p2"), 0) != 0));
        return true;
    }
};

class TasbotReader final : public JsonReader {
public:
    TasbotReader() : JsonReader("TASbot", {}, "\"player_1", "macro", "fps") {}
protected:
    bool one(const Json&, const Json& item, std::vector<SourceInput>& in) const override {
        const double frame = numberOr(item.get("frame"), -1);
        if (!whole(frame, double(kMaxFrame))) return false;
        for (int p = 0; p < 2; p++) {
            const std::string key = p == 0 ? "player_1" : "player_2";
            const Json* player = item.get(key.c_str());
            const Json* click = player ? player->get("click") : nullptr;
            if (!click) click = item.get((key + "_click").c_str());
            const double state = numberOr(click, 0);  // 0 nothing, 1 press, 2 release
            if (state == 1 || state == 2) in.push_back(input(uint64_t(frame), state == 1, p == 1));
        }
        return true;
    }
};

class EchoReader final : public JsonReader {
public:
    EchoReader() : JsonReader("Echo", {".echo"}, "\"Echo Replay\"", "Echo Replay", "FPS") {}
protected:
    bool one(const Json& root, const Json& item, std::vector<SourceInput>& in) const override {
        const Json* hold = item.get("Hold");
        const double local = numberOr(item.get("Frame"), -1), start = numberOr(root.get("Starting Frame"), 0);
        if (!hold || !whole(local, double(kMaxFrame)) || !whole(start, double(kMaxFrame))) return false;
        in.push_back(input(uint64_t(local + start), numberOr(hold, 0) != 0, numberOr(item.get("Player 2"), 0) != 0));
        return true;
    }
};

// ---- recognised, never importable ----------------------------------------------------------
class XPositionReader final : public Reader {
public:
    XPositionReader() : Reader("zBot / DDHOR / yBot x-position", {".zbot", ".ddhor"}) {}
    bool detect(const uint8_t* d, size_t n) const override {
        return (n >= 4 && std::memcmp(d, "DDHR", 4) == 0) || jsonWith(d, n, "\"inputsP1\"") || jsonWith(d, n, "\"delta_override\"");
    }
    FormatInfo info() const override { return {m_name, m_ext, "Recognised only: x-position macros.", false, true}; }
    ParseResult parse(const uint8_t*, size_t) const override { return xPosition(m_name); }
};

}  // namespace

const std::vector<const IFormatReader*>& convertReaders() {
    static const ReplayReader replay;
    static const ZbfReader zbf;
    static const XBotReader xbot;
    static const KdReader kd;
    static const YBotReader ybot;
    static const RushReader rush;
    static const MhrReader mhr;
    static const TasbotReader tasbot;
    static const EchoReader echo;
    static const TextReader text;
    static const XPositionReader xpos;
    static const std::vector<const IFormatReader*> v{&replay, &zbf, &xbot, &kd, &ybot, &rush, &mhr, &tasbot, &echo, &text, &xpos};
    return v;
}

// ---- export --------------------------------------------------------------------------------
const std::vector<ExportInfo>& exportFormats() {
    using F = ExportFormat;
    static const std::vector<ExportInfo> v{
        {F::Gdr2, "GDR2", ".gdr2"},          {F::ReplayBot, "ReplayBot", ".replay"}, {F::ZBot, "zBot frame", ".zbf"},
        {F::XBot, "xBot frame", ".xbot"},    {F::KdBot, "KD-BOT", ".kd"},            {F::YBot, "yBot frame", ".dat"},
        {F::Rush, "Rush", ".rsh"},           {F::MegaHack, "Mega Hack", ".mhr.json"}, {F::TasBot, "TASbot", ".json"},
        {F::Echo, "Echo", ".echo"},          {F::Universal, "Universal", ".replay"}, {F::PlainText, "Plain text", ".txt"},
    };
    return v;
}

std::vector<uint8_t> exportMacro(const GdfwrFile& f, ExportFormat format, int offset) {
    if (format == ExportFormat::Gdr2) return exportGdr2(f, offset);
    struct E { uint32_t frame; bool down, p2; };
    std::vector<E> ev;
    for (const auto& e : finalRunEvents(f.macro))
        ev.push_back({uint32_t(std::max<int64_t>(0, int64_t(e.editedTick) - offset)), e.type == EventType::Press, (e.player & 1) != 0});
    const auto state = [](const E& e) { return uint32_t(e.down) | uint32_t(e.p2) << 1; };
    const std::string fps = std::to_string(int(kTps));
    Bytes o;
    std::string list;  // the input list of the JSON formats
    const auto add = [&list](const std::string& item) { if (!list.empty()) list += ",\n"; list += item; };
    const auto flag = [](bool b) { return std::string(b ? "true" : "false"); };
    switch (format) {
        case ExportFormat::Gdr2: break;
        case ExportFormat::ReplayBot:
            putS(o, "RPLY"); put8(o, 2); put8(o, 1); putF(o, float(kTps));
            for (const auto& e : ev) { put32(o, e.frame); put8(o, state(e)); }
            break;
        case ExportFormat::ZBot:
            putF(o, 1.f / float(kTps)); putF(o, 1.f);
            for (const auto& e : ev) { put32(o, e.frame); put8(o, e.down ? 0x31 : 0x30); put8(o, e.p2 ? 0x30 : 0x31); }  // second byte = player 1
            break;
        case ExportFormat::XBot:
            putS(o, "fps: " + fps + "\r\nframes\r\n");
            for (const auto& e : ev) putS(o, std::to_string(state(e)) + " " + std::to_string(e.frame) + "\r\n");
            break;
        case ExportFormat::KdBot:
            putF(o, float(kTps));
            for (const auto& e : ev) { put32(o, e.frame); put8(o, e.down); put8(o, e.p2); }
            break;
        case ExportFormat::YBot:
            putS(o, "ybot"); putF(o, float(kTps)); put32(o, uint32_t(ev.size()));
            // little endian, as the converter READS it (its writer used big endian, so its own files did not read back)
            for (const auto& e : ev) { put32(o, e.frame); put32(o, uint32_t(e.p2) | uint32_t(e.down) << 1); }
            break;
        case ExportFormat::Rush:
            put16(o, uint32_t(kTps));
            for (const auto& e : ev) { put32(o, e.frame); put8(o, state(e)); }
            break;
        case ExportFormat::Universal:
            putF(o, float(kTps)); put8(o, 1);
            for (const auto& e : ev) { put8(o, state(e)); put32(o, e.frame); }
            break;
        case ExportFormat::PlainText:
            putS(o, fps + "\n");
            for (const auto& e : ev) putS(o, std::to_string(e.frame) + " " + (e.down ? "1 " : "0 ") + (e.p2 ? "1\n" : "0\n"));
            break;
        case ExportFormat::MegaHack:
            for (const auto& e : ev)
                add("{\"a\":0,\"down\":" + flag(e.down) + ",\"frame\":" + std::to_string(e.frame) + (e.p2 ? ",\"p2\":true" : "") + ",\"r\":0,\"x\":0,\"y\":0}");
            putS(o, "{\"_\":\"exported by GDFWR\",\"events\":[\n" + list + "\n],\"meta\":{\"fps\":" + fps + "}}\n");
            break;
        case ExportFormat::TasBot:
            for (const auto& e : ev) {
                const std::string click = e.down ? "1" : "2";
                add("{\"frame\":" + std::to_string(e.frame) + ",\"player_1\":{\"click\":" + (e.p2 ? "0" : click) +
                    ",\"x_position\":0},\"player_2\":{\"click\":" + (e.p2 ? click : "0") + ",\"x_position\":0}}");
            }
            putS(o, "{\"fps\":" + fps + ",\"macro\":[\n" + list + "\n]}\n");
            break;
        case ExportFormat::Echo:
            for (const auto& e : ev)
                add("{\"Hold\":" + flag(e.down) + ",\"Player 2\":" + flag(e.p2) + ",\"Frame\":" + std::to_string(e.frame) + ",\"X Position\":0}");
            putS(o, "{\"FPS\":" + fps + ",\"Starting Frame\":0,\"Echo Replay\":[\n" + list + "\n]}\n");
            break;
    }
    return o;
}

}  // namespace gdfwr
