// A small locale-independent JSON reader, shared by the macro readers (Readers.cpp and Convert.cpp).
#pragma once
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace gdfwr {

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

inline double numberOr(const Json* j, double def) { return j && (j->type == Json::Number || j->type == Json::Bool) ? j->num : def; }
inline bool whole(double v, double max) { return std::isfinite(v) && v >= 0 && v <= max && v == std::floor(v); }

}  // namespace gdfwr
