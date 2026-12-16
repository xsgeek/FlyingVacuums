#include "json.h"

#include <charconv>
#include <cmath>
#include <cstdlib>

namespace fv::json {

const Value* Value::find(const std::string& key) const {
    if (kind != Kind::object) return nullptr;
    for (const auto& [k, v] : members)
        if (k == key) return &v;
    return nullptr;
}

Value& Value::at(const std::string& key) {
    if (kind != Kind::object) *this = object();
    for (auto& [k, v] : members)
        if (k == key) return v;
    members.emplace_back(key, Value{});
    return members.back().second;
}

namespace {

constexpr int max_depth = 64;

struct Reader {
    const char* p;
    const char* end;

    void skip() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool take(char c) {
        skip();
        if (p < end && *p == c) {
            ++p;
            return true;
        }
        return false;
    }
    bool word(const char* w) {
        const char* q = p;
        for (; *w; ++w, ++q)
            if (q >= end || *q != *w) return false;
        p = q;
        return true;
    }

    static void put_utf8(std::string& out, unsigned c) {
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }

    bool hex4(unsigned& c) {
        if (end - p < 4) return false;
        c = 0;
        for (int i = 0; i < 4; ++i, ++p) {
            const char h = *p;
            c <<= 4;
            if (h >= '0' && h <= '9') c |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') c |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') c |= static_cast<unsigned>(h - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool string(std::string& out) {
        if (p >= end || *p != '"') return false;
        ++p;
        while (p < end && *p != '"') {
            const unsigned char ch = static_cast<unsigned char>(*p);
            if (ch < 0x20) return false;
            if (ch != '\\') {
                out += static_cast<char>(ch);
                ++p;
                continue;
            }
            if (++p >= end) return false;
            const char e = *p++;
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned c = 0;
                if (!hex4(c)) return false;
                if (c >= 0xD800 && c < 0xDC00) { // a surrogate pair
                    unsigned low = 0;
                    if (!word("\\u") || !hex4(low) || low < 0xDC00 || low >= 0xE000) return false;
                    c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                } else if (c >= 0xDC00 && c < 0xE000) {
                    return false;
                }
                put_utf8(out, c);
                break;
            }
            default: return false;
            }
        }
        if (p >= end) return false;
        ++p;
        return true;
    }

    bool number(double& out) {
        const char* start = p;
        if (p < end && *p == '-') ++p;
        if (p >= end || *p < '0' || *p > '9') return false;
        if (*p == '0') ++p;
        else
            while (p < end && *p >= '0' && *p <= '9') ++p;
        if (p < end && *p == '.') {
            ++p;
            if (p >= end || *p < '0' || *p > '9') return false;
            while (p < end && *p >= '0' && *p <= '9') ++p;
        }
        if (p < end && (*p == 'e' || *p == 'E')) {
            ++p;
            if (p < end && (*p == '+' || *p == '-')) ++p;
            if (p >= end || *p < '0' || *p > '9') return false;
            while (p < end && *p >= '0' && *p <= '9') ++p;
        }
        const auto result = std::from_chars(start, p, out);
        return result.ec == std::errc() && result.ptr == p && std::isfinite(out);
    }

    bool value(Value& v, int depth) {
        if (depth > max_depth) return false;
        skip();
        if (p >= end) return false;
        if (*p == '{') {
            ++p;
            v = Value::object();
            if (take('}')) return true;
            do {
                skip();
                std::string key;
                if (!string(key) || !take(':')) return false;
                Value item;
                if (!value(item, depth + 1)) return false;
                bool replaced = false;
                for (auto& [k, existing] : v.members)
                    if (k == key) {
                        existing = std::move(item); // a repeated key: the last one wins
                        replaced = true;
                        break;
                    }
                if (!replaced) v.members.emplace_back(std::move(key), std::move(item));
            } while (take(','));
            return take('}');
        }
        if (*p == '[') {
            ++p;
            v = Value{};
            v.kind = Value::Kind::array;
            if (take(']')) return true;
            do {
                Value item;
                if (!value(item, depth + 1)) return false;
                v.items.push_back(std::move(item));
            } while (take(','));
            return take(']');
        }
        if (*p == '"') {
            v = Value{};
            v.kind = Value::Kind::string;
            return string(v.text);
        }
        if (word("true") || word("false")) {
            v = Value{};
            v.kind = Value::Kind::boolean;
            v.boolean = p[-1] == 'e' && p[-2] == 'u'; // "true" ends in "ue", "false" in "se"
            return true;
        }
        if (word("null")) {
            v = Value{};
            return true;
        }
        v = Value{};
        v.kind = Value::Kind::number;
        return number(v.number);
    }
};

void write_string(std::string& out, const std::string& s) {
    out += '"';
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                static const char digits[] = "0123456789abcdef";
                out += "\\u00";
                out += digits[c >> 4];
                out += digits[c & 15];
            } else {
                out += ch;
            }
        }
    }
    out += '"';
}

// indent < 0 writes everything on one line.
void write(std::string& out, const Value& v, int indent) {
    const bool line = indent < 0;
    const std::string pad(line ? 0 : static_cast<size_t>(indent) * 2, ' '),
        inner(line ? 0 : static_cast<size_t>(indent + 1) * 2, ' ');
    const int next = line ? -1 : indent + 1;
    const char* const open_array = line ? "[" : "[\n";
    const char* const open_object = line ? "{" : "{\n";
    const char* const comma = line ? "," : ",\n";
    const char* const last = line ? "" : "\n";
    switch (v.kind) {
    case Value::Kind::null: out += "null"; break;
    case Value::Kind::boolean: out += v.boolean ? "true" : "false"; break;
    case Value::Kind::number: {
        if (!std::isfinite(v.number)) { // JSON has no infinity or NaN
            out += "null";
            break;
        }
        char buffer[32];
        const auto result = std::to_chars(buffer, buffer + sizeof buffer, v.number);
        out.append(buffer, result.ptr);
        break;
    }
    case Value::Kind::string: write_string(out, v.text); break;
    case Value::Kind::array:
        if (v.items.empty()) {
            out += "[]";
            break;
        }
        out += open_array;
        for (size_t i = 0; i < v.items.size(); ++i) {
            out += inner;
            write(out, v.items[i], next);
            out += i + 1 < v.items.size() ? comma : last;
        }
        out += pad + "]";
        break;
    case Value::Kind::object:
        if (v.members.empty()) {
            out += "{}";
            break;
        }
        out += open_object;
        for (size_t i = 0; i < v.members.size(); ++i) {
            out += inner;
            write_string(out, v.members[i].first);
            out += line ? ":" : ": ";
            write(out, v.members[i].second, next);
            out += i + 1 < v.members.size() ? comma : last;
        }
        out += pad + "}";
        break;
    }
}

} // namespace

bool parse(const std::string& text, Value& value) {
    Reader r{text.data(), text.data() + text.size()};
    if (r.end - r.p >= 3 && static_cast<unsigned char>(r.p[0]) == 0xEF && static_cast<unsigned char>(r.p[1]) == 0xBB &&
        static_cast<unsigned char>(r.p[2]) == 0xBF)
        r.p += 3; // a UTF-8 byte order mark, as some editors write
    Value v;
    if (!r.value(v, 0)) return false;
    r.skip();
    if (r.p != r.end) return false;
    value = std::move(v);
    return true;
}

std::string dump(const Value& value) {
    std::string out;
    write(out, value, 0);
    out += '\n';
    return out;
}

std::string dump_line(const Value& value) {
    std::string out;
    write(out, value, -1);
    return out;
}

} // namespace fv::json
