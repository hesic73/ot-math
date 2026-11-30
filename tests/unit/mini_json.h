// Tiny JSON reader for the golden metric files (arrays of flat objects).
#pragma once

#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace minijson {

struct Value {
    enum class Type { Null, Bool, Number, String } type = Type::Null;
    bool b = false;
    double n = 0;
    std::string s;
};

using Object = std::map<std::string, Value>;

inline void skipWs(const std::string &t, size_t &i)
{
    while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) ++i;
}

inline std::string parseString(const std::string &t, size_t &i)
{
    std::string out;
    ++i;  // opening quote
    while (i < t.size() && t[i] != '"') {
        if (t[i] == '\\' && i + 1 < t.size()) {
            char e = t[++i];
            switch (e) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned cp = std::strtoul(t.substr(i + 1, 4).c_str(), nullptr, 16);
                i += 4;
                if (cp < 0x80) out += static_cast<char>(cp);
                else if (cp < 0x800) {
                    out += static_cast<char>(0xC0 | (cp >> 6));
                    out += static_cast<char>(0x80 | (cp & 0x3F));
                } else {
                    out += static_cast<char>(0xE0 | (cp >> 12));
                    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (cp & 0x3F));
                }
                break;
            }
            default: out += e;
            }
            ++i;
            continue;
        }
        out += t[i++];
    }
    ++i;  // closing quote
    return out;
}

inline std::vector<Object> parseArrayOfObjects(const std::string &t)
{
    std::vector<Object> out;
    size_t i = 0;
    skipWs(t, i);
    if (i >= t.size() || t[i] != '[') return out;
    ++i;
    while (true) {
        skipWs(t, i);
        if (i >= t.size() || t[i] == ']') break;
        if (t[i] == ',') {
            ++i;
            continue;
        }
        if (t[i] != '{') return out;
        ++i;
        Object obj;
        while (true) {
            skipWs(t, i);
            if (i >= t.size()) return out;
            if (t[i] == '}') {
                ++i;
                break;
            }
            if (t[i] == ',') {
                ++i;
                continue;
            }
            std::string key = parseString(t, i);
            skipWs(t, i);
            ++i;  // ':'
            skipWs(t, i);
            Value v;
            if (t[i] == '"') {
                v.type = Value::Type::String;
                v.s = parseString(t, i);
            } else if (t.compare(i, 4, "true") == 0) {
                v.type = Value::Type::Bool;
                v.b = true;
                i += 4;
            } else if (t.compare(i, 5, "false") == 0) {
                v.type = Value::Type::Bool;
                i += 5;
            } else if (t.compare(i, 4, "null") == 0) {
                i += 4;
            } else {
                char *end = nullptr;
                v.type = Value::Type::Number;
                v.n = std::strtod(t.c_str() + i, &end);
                i = static_cast<size_t>(end - t.c_str());
            }
            obj[key] = v;
        }
        out.push_back(std::move(obj));
    }
    return out;
}

}  // namespace minijson
