#pragma once

#include <cctype>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace json_mini {

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::unordered_map<std::string, JsonValue>;

struct JsonValue {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject>;
    Storage data{nullptr};

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_number() const { return std::holds_alternative<double>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_array() const { return std::holds_alternative<JsonArray>(data); }
    bool is_object() const { return std::holds_alternative<JsonObject>(data); }

    bool as_bool(bool fallback = false) const {
        return is_bool() ? std::get<bool>(data) : fallback;
    }
    double as_number(double fallback = 0.0) const {
        return is_number() ? std::get<double>(data) : fallback;
    }
    std::string as_string(const std::string &fallback = "") const {
        return is_string() ? std::get<std::string>(data) : fallback;
    }
    const JsonArray *as_array() const {
        return is_array() ? &std::get<JsonArray>(data) : nullptr;
    }
    const JsonObject *as_object() const {
        return is_object() ? &std::get<JsonObject>(data) : nullptr;
    }
    const JsonValue *get(const std::string &key) const {
        if (!is_object()) return nullptr;
        const auto &obj = std::get<JsonObject>(data);
        auto it = obj.find(key);
        return (it == obj.end()) ? nullptr : &it->second;
    }
};

namespace detail {

struct Parser {
    const char *p;
    const char *end;

    void skip_ws() {
        while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
    }

    bool match(const char *lit) {
        size_t len = 0;
        while (lit[len]) {
            if (p + len >= end || p[len] != lit[len]) return false;
            ++len;
        }
        p += len;
        return true;
    }

    bool parse_hex4(unsigned &out) {
        if (p + 4 > end) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = p[i];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        p += 4;
        return true;
    }

    static void append_utf8(std::string &s, unsigned cp) {
        if (cp <= 0x7F) {
            s.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            s.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            s.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parse_string(std::string &out) {
        if (p >= end || *p != '"') return false;
        ++p;
        out.clear();
        while (p < end) {
            char c = *p++;
            if (c == '"') return true;
            if (c == '\\') {
                if (p >= end) return false;
                char esc = *p++;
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
                        unsigned cp = 0;
                        if (!parse_hex4(cp)) return false;
                        append_utf8(out, cp);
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

    bool parse_number(double &out) {
        const char *start = p;
        if (p < end && *p == '-') ++p;
        if (p >= end || !std::isdigit(static_cast<unsigned char>(*p))) return false;
        while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
        if (p < end && *p == '.') {
            ++p;
            if (p >= end || !std::isdigit(static_cast<unsigned char>(*p))) return false;
            while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
        }
        if (p < end && (*p == 'e' || *p == 'E')) {
            ++p;
            if (p < end && (*p == '+' || *p == '-')) ++p;
            if (p >= end || !std::isdigit(static_cast<unsigned char>(*p))) return false;
            while (p < end && std::isdigit(static_cast<unsigned char>(*p))) ++p;
        }
        std::string num_str(start, p);
        char *ep = nullptr;
        out = std::strtod(num_str.c_str(), &ep);
        return ep == num_str.c_str() + num_str.size();
    }

    bool parse_value(JsonValue &out, int depth = 0) {
        if (depth > 64) return false;
        skip_ws();
        if (p >= end) return false;
        char c = *p;
        if (c == 'n') {
            if (!match("null")) return false;
            out.data = nullptr;
            return true;
        }
        if (c == 't') {
            if (!match("true")) return false;
            out.data = true;
            return true;
        }
        if (c == 'f') {
            if (!match("false")) return false;
            out.data = false;
            return true;
        }
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out.data = std::move(s);
            return true;
        }
        if (c == '[') {
            ++p;
            JsonArray arr;
            skip_ws();
            if (p < end && *p == ']') {
                ++p;
                out.data = std::move(arr);
                return true;
            }
            while (true) {
                JsonValue elem;
                if (!parse_value(elem, depth + 1)) return false;
                arr.push_back(std::move(elem));
                skip_ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; break; }
                return false;
            }
            out.data = std::move(arr);
            return true;
        }
        if (c == '{') {
            ++p;
            JsonObject obj;
            skip_ws();
            if (p < end && *p == '}') {
                ++p;
                out.data = std::move(obj);
                return true;
            }
            while (true) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) return false;
                skip_ws();
                if (p >= end || *p != ':') return false;
                ++p;
                JsonValue val;
                if (!parse_value(val, depth + 1)) return false;
                obj[std::move(key)] = std::move(val);
                skip_ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; break; }
                return false;
            }
            out.data = std::move(obj);
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            double num = 0.0;
            if (!parse_number(num)) return false;
            out.data = num;
            return true;
        }
        return false;
    }
};

} // namespace detail

inline bool parse_json(const std::string &src, JsonValue &out) {
    detail::Parser parser{src.data(), src.data() + src.size()};
    if (!parser.parse_value(out)) return false;
    parser.skip_ws();
    return parser.p == parser.end;
}

} // namespace json_mini
