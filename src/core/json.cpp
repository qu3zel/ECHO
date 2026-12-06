#include "json.h"
#include <cstdlib>
#include <cstring>

namespace echo {

Json& Json::operator[](const std::string& key) {
    if (type_ != Type::Object) { *this = Object(); }
    for (auto& kv : obj_) if (kv.first == key) return kv.second;
    obj_.emplace_back(key, Json());
    return obj_.back().second;
}

const Json& Json::Get(const std::string& key) const {
    if (type_ != Type::Object) return Null();
    for (const auto& kv : obj_) if (kv.first == key) return kv.second;
    return Null();
}

bool Json::Has(const std::string& key) const {
    if (type_ != Type::Object) return false;
    for (const auto& kv : obj_) if (kv.first == key) return true;
    return false;
}

static void EscapeJsonStr(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back((char)c);
                }
        }
    }
    out.push_back('"');
}

void Json::DumpTo(std::string& out, bool pretty, int indent) const {
    auto nl = [&](int n) { if (pretty) { out.push_back('\n'); out.append((size_t)n * 2, ' '); } };
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += (b_ ? "true" : "false"); break;
        case Type::Number: {
            if (!std::isfinite(n_)) { out += "0"; break; }
            double ip = 0;
            if (modf(n_, &ip) == 0.0 && n_ >= -9007199254740991.0 && n_ <= 9007199254740991.0) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%.0f", n_);
                out += buf;
            } else {
                char buf[48];
                snprintf(buf, sizeof(buf), "%.6g", n_);
                out += buf;
            }
            break;
        }
        case Type::String: EscapeJsonStr(out, s_); break;
        case Type::Array: {
            out.push_back('[');
            for (size_t i = 0; i < arr_.size(); ++i) {
                if (i) out.push_back(',');
                if (pretty) nl(indent + 1);
                arr_[i].DumpTo(out, pretty, indent + 1);
            }
            if (!arr_.empty() && pretty) nl(indent);
            out.push_back(']');
            break;
        }
        case Type::Object: {
            out.push_back('{');
            for (size_t i = 0; i < obj_.size(); ++i) {
                if (i) out.push_back(',');
                if (pretty) nl(indent + 1);
                EscapeJsonStr(out, obj_[i].first);
                out += pretty ? ": " : ":";
                obj_[i].second.DumpTo(out, pretty, indent + 1);
            }
            if (!obj_.empty() && pretty) nl(indent);
            out.push_back('}');
            break;
        }
    }
}

std::string Json::Dump(bool pretty) const {
    std::string s;
    s.reserve(256);
    DumpTo(s, pretty, 0);
    return s;
}

namespace {
struct Parser {
    const std::string& src;
    size_t pos = 0;
    std::string err;
    explicit Parser(const std::string& s) : src(s) {}

    void SkipWs() {
        while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' || src[pos] == '\n')) ++pos;
    }
    bool ParseHex4(uint32_t& cp) {
        if (pos + 4 > src.size()) return false;
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src[pos++];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= (uint32_t)(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') cp |= (uint32_t)(10 + c - 'A');
            else return false;
        }
        return true;
    }
    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) out.push_back((char)cp);
        else if (cp < 0x800) {
            out.push_back((char)(0xC0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back((char)(0xE0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            out.push_back((char)(0xF0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }
    bool ParseString(std::string& out) {
        if (pos >= src.size() || src[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < src.size()) {
            unsigned char c = (unsigned char)src[pos++];
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c == '\\') {
                if (pos >= src.size()) return false;
                char e = src[pos++];
                switch (e) {
                    case '"': case '\\': case '/': out.push_back(e); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!ParseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= src.size() && src[pos] == '\\' && src[pos + 1] == 'u') {
                            pos += 2;
                            uint32_t lo = 0;
                            if (!ParseHex4(lo)) return false;
                            if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default: return false;
                }
            } else {
                out.push_back((char)c);
            }
        }
        return false;
    }
    bool ParseValue(Json& out, int depth) {
        if (depth > 64) { err = "Max JSON nesting exceeded"; return false; }
        SkipWs();
        if (pos >= src.size()) return false;
        char c = src[pos];
        if (c == '"') {
            std::string s;
            if (!ParseString(s)) return false;
            out = Json(s);
            return true;
        }
        if (c == '{') {
            ++pos;
            out = Json::Object();
            SkipWs();
            if (pos < src.size() && src[pos] == '}') { ++pos; return true; }
            for (;;) {
                SkipWs();
                std::string k;
                if (!ParseString(k)) return false;
                SkipWs();
                if (pos >= src.size() || src[pos] != ':') return false;
                ++pos;
                Json v;
                if (!ParseValue(v, depth + 1)) return false;
                out[k] = std::move(v);
                SkipWs();
                if (pos >= src.size()) return false;
                if (src[pos] == '}') { ++pos; return true; }
                if (src[pos] != ',') return false;
                ++pos;
            }
        }
        if (c == '[') {
            ++pos;
            out = Json::Array();
            SkipWs();
            if (pos < src.size() && src[pos] == ']') { ++pos; return true; }
            for (;;) {
                Json v;
                if (!ParseValue(v, depth + 1)) return false;
                out.Push(v);
                SkipWs();
                if (pos >= src.size()) return false;
                if (src[pos] == ']') { ++pos; return true; }
                if (src[pos] != ',') return false;
                ++pos;
            }
        }
        if (src.compare(pos, 4, "true") == 0)  { pos += 4; out = Json(true); return true; }
        if (src.compare(pos, 5, "false") == 0) { pos += 5; out = Json(false); return true; }
        if (src.compare(pos, 4, "null") == 0)  { pos += 4; out = Json(); return true; }
        const char* start = src.c_str() + pos;
        char* end = nullptr;
        double d = strtod(start, &end);
        if (end == start || !std::isfinite(d)) return false;
        pos = (size_t)(end - src.c_str());
        out = Json(d);
        return true;
    }
};
} // namespace

bool Json::Parse(const std::string& text, Json& out, std::string* error) {
    Parser p{text};
    if (!p.ParseValue(out, 0)) {
        if (error) *error = p.err.empty() ? "Invalid JSON" : p.err;
        return false;
    }
    p.SkipWs();
    if (p.pos != text.size()) {
        if (error) *error = "Trailing data after JSON";
        return false;
    }
    return true;
}

} // namespace echo
