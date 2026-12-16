#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace lynxion::json {

struct Value;
using Object = std::map<std::string, Value>;
using Array = std::vector<Value>;

struct Value {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
    Storage data{nullptr};

    Value() = default;
    Value(std::nullptr_t) : data(nullptr) {}
    Value(bool b) : data(b) {}
    Value(int i) : data(static_cast<double>(i)) {}
    Value(int64_t i) : data(static_cast<double>(i)) {}
    Value(uint64_t i) : data(static_cast<double>(i)) {}
    Value(double d) : data(d) {}
    Value(const char* s) : data(std::string(s ? s : "")) {}
    Value(std::string s) : data(std::move(s)) {}
    Value(Array a) : data(std::move(a)) {}
    Value(Object o) : data(std::move(o)) {}

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isNumber() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isArray() const { return std::holds_alternative<Array>(data); }
    bool isObject() const { return std::holds_alternative<Object>(data); }

    bool asBool(bool fallback = false) const {
        if (auto* p = std::get_if<bool>(&data)) return *p;
        return fallback;
    }
    double asNumber(double fallback = 0.0) const {
        if (auto* p = std::get_if<double>(&data)) return *p;
        return fallback;
    }
    int64_t asInt(int64_t fallback = 0) const {
        if (auto* p = std::get_if<double>(&data)) return static_cast<int64_t>(*p);
        return fallback;
    }
    std::string asString(const std::string& fallback = {}) const {
        if (auto* p = std::get_if<std::string>(&data)) return *p;
        return fallback;
    }
    const Array& asArray() const {
        static const Array kEmpty;
        if (auto* p = std::get_if<Array>(&data)) return *p;
        return kEmpty;
    }
    Array& asArrayMut() {
        if (!isArray()) data = Array{};
        return std::get<Array>(data);
    }
    const Object& asObject() const {
        static const Object kEmpty;
        if (auto* p = std::get_if<Object>(&data)) return *p;
        return kEmpty;
    }
    Object& asObjectMut() {
        if (!isObject()) data = Object{};
        return std::get<Object>(data);
    }

    const Value* get(const std::string& key) const {
        if (auto* o = std::get_if<Object>(&data)) {
            auto it = o->find(key);
            if (it != o->end()) return &it->second;
        }
        return nullptr;
    }
    Value& operator[](const std::string& key) {
        return asObjectMut()[key];
    }
};

inline void escapeString(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
}

inline void dumpImpl(std::string& out, const Value& v, int indent, int depth) {
    if (v.isNull()) {
        out += "null";
    } else if (v.isBool()) {
        out += v.asBool() ? "true" : "false";
    } else if (v.isNumber()) {
        double d = v.asNumber();
        if (static_cast<double>(static_cast<int64_t>(d)) == d) {
            out += std::to_string(static_cast<int64_t>(d));
        } else {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.10g", d);
            out += buf;
        }
    } else if (v.isString()) {
        escapeString(out, v.asString());
    } else if (v.isArray()) {
        const auto& arr = v.asArray();
        if (arr.empty()) {
            out += "[]";
            return;
        }
        out.push_back('[');
        for (size_t i = 0; i < arr.size(); ++i) {
            if (i > 0) out.push_back(',');
            if (indent > 0) {
                out.push_back('\n');
                out.append(static_cast<size_t>((depth + 1) * indent), ' ');
            }
            dumpImpl(out, arr[i], indent, depth + 1);
        }
        if (indent > 0) {
            out.push_back('\n');
            out.append(static_cast<size_t>(depth * indent), ' ');
        }
        out.push_back(']');
    } else if (v.isObject()) {
        const auto& obj = v.asObject();
        if (obj.empty()) {
            out += "{}";
            return;
        }
        out.push_back('{');
        bool first = true;
        for (const auto& [k, val] : obj) {
            if (!first) out.push_back(',');
            first = false;
            if (indent > 0) {
                out.push_back('\n');
                out.append(static_cast<size_t>((depth + 1) * indent), ' ');
            }
            escapeString(out, k);
            out += (indent > 0) ? ": " : ":";
            dumpImpl(out, val, indent, depth + 1);
        }
        if (indent > 0) {
            out.push_back('\n');
            out.append(static_cast<size_t>(depth * indent), ' ');
        }
        out.push_back('}');
    }
}

inline std::string dump(const Value& v, int indent = 2) {
    std::string out;
    dumpImpl(out, v, indent, 0);
    return out;
}

class Parser {
public:
    explicit Parser(const std::string& src) : m_s(src) {}

    bool parse(Value& out) {
        if (m_s.size() >= 3 &&
            static_cast<unsigned char>(m_s[0]) == 0xEF &&
            static_cast<unsigned char>(m_s[1]) == 0xBB &&
            static_cast<unsigned char>(m_s[2]) == 0xBF) {
            m_pos = 3;
        }
        skipWs();
        if (!parseValue(out)) return false;
        skipWs();
        return m_pos == m_s.size();
    }

private:
    void skipWs() {
        while (m_pos < m_s.size() && std::isspace(static_cast<unsigned char>(m_s[m_pos]))) {
            ++m_pos;
        }
    }

    bool parseValue(Value& out) {
        skipWs();
        if (m_pos >= m_s.size()) return false;
        char c = m_s[m_pos];
        if (c == 'n') return parseLiteral("null", Value(nullptr), out);
        if (c == 't') return parseLiteral("true", Value(true), out);
        if (c == 'f') return parseLiteral("false", Value(false), out);
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return false;
            out = Value(std::move(s));
            return true;
        }
        if (c == '{') return parseObject(out);
        if (c == '[') return parseArray(out);
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parseNumber(out);
        return false;
    }

    bool parseLiteral(const char* lit, Value val, Value& out) {
        size_t len = std::char_traits<char>::length(lit);
        if (m_s.compare(m_pos, len, lit) == 0) {
            m_pos += len;
            out = std::move(val);
            return true;
        }
        return false;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parseString(std::string& out) {
        if (m_pos >= m_s.size() || m_s[m_pos] != '"') return false;
        ++m_pos;
        out.clear();
        while (m_pos < m_s.size()) {
            char c = m_s[m_pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (m_pos >= m_s.size()) return false;
                char esc = m_s[m_pos++];
                switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    if (m_pos + 4 > m_s.size()) return false;
                    uint32_t cp = 0;
                    for (int i = 0; i < 4; ++i) {
                        char h = m_s[m_pos++];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(h - 'A' + 10);
                        else return false;
                    }
                    if (cp >= 0xD800 && cp <= 0xDBFF && m_pos + 6 <= m_s.size() &&
                        m_s[m_pos] == '\\' && m_s[m_pos + 1] == 'u') {
                        uint32_t low = 0;
                        size_t save = m_pos;
                        m_pos += 2;
                        bool ok = true;
                        for (int i = 0; i < 4; ++i) {
                            char h = m_s[m_pos++];
                            low <<= 4;
                            if (h >= '0' && h <= '9') low |= static_cast<uint32_t>(h - '0');
                            else if (h >= 'a' && h <= 'f') low |= static_cast<uint32_t>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') low |= static_cast<uint32_t>(h - 'A' + 10);
                            else { ok = false; break; }
                        }
                        if (ok && low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        } else {
                            m_pos = save;
                        }
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseNumber(Value& out) {
        const char* start = m_s.c_str() + m_pos;
        char* end = nullptr;
        double val = std::strtod(start, &end);
        if (end == start) return false;
        m_pos = static_cast<size_t>(end - m_s.c_str());
        out = Value(val);
        return true;
    }

    bool parseArray(Value& out) {
        ++m_pos; // '['
        Array arr;
        skipWs();
        if (m_pos < m_s.size() && m_s[m_pos] == ']') {
            ++m_pos;
            out = Value(std::move(arr));
            return true;
        }
        while (m_pos < m_s.size()) {
            Value item;
            if (!parseValue(item)) return false;
            arr.push_back(std::move(item));
            skipWs();
            if (m_pos >= m_s.size()) return false;
            if (m_s[m_pos] == ']') {
                ++m_pos;
                out = Value(std::move(arr));
                return true;
            }
            if (m_s[m_pos] != ',') return false;
            ++m_pos;
        }
        return false;
    }

    bool parseObject(Value& out) {
        ++m_pos; // '{'
        Object obj;
        skipWs();
        if (m_pos < m_s.size() && m_s[m_pos] == '}') {
            ++m_pos;
            out = Value(std::move(obj));
            return true;
        }
        while (m_pos < m_s.size()) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (m_pos >= m_s.size() || m_s[m_pos] != ':') return false;
            ++m_pos;
            Value val;
            if (!parseValue(val)) return false;
            obj[std::move(key)] = std::move(val);
            skipWs();
            if (m_pos >= m_s.size()) return false;
            if (m_s[m_pos] == '}') {
                ++m_pos;
                out = Value(std::move(obj));
                return true;
            }
            if (m_s[m_pos] != ',') return false;
            ++m_pos;
        }
        return false;
    }

    const std::string& m_s;
    size_t m_pos = 0;
};

inline bool parse(const std::string& src, Value& out) {
    Parser p(src);
    return p.parse(out);
}

} // namespace lynxion::json
