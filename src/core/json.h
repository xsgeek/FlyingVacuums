// A small JSON reader and writer for the settings file. Portable C++20, no OS headers, no file I/O.
// Objects keep their keys in order, and keys this program does not know are kept, so other programs that share the
// file (the host) can add their own.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace fv::json {

struct Value {
    enum class Kind { null, boolean, number, string, array, object };
    Kind kind = Kind::null;
    bool boolean = false;
    double number = 0;
    std::string text;
    std::vector<Value> items;                          // array
    std::vector<std::pair<std::string, Value>> members; // object, in order

    static Value object() {
        Value v;
        v.kind = Kind::object;
        return v;
    }
    static Value array() {
        Value v;
        v.kind = Kind::array;
        return v;
    }
    static Value flag(bool b) {
        Value v;
        v.kind = Kind::boolean;
        v.boolean = b;
        return v;
    }
    static Value of(double n) {
        Value v;
        v.kind = Kind::number;
        v.number = n;
        return v;
    }
    static Value of(std::string s) {
        Value v;
        v.kind = Kind::string;
        v.text = std::move(s);
        return v;
    }

    bool is_object() const { return kind == Kind::object; }
    const Value* find(const std::string& key) const; // nullptr if missing or not an object
    Value& at(const std::string& key);               // adds the key (and makes this an object) if needed
};

// Reads text into value. Returns false (and leaves value unchanged) if the text is not valid JSON.
bool parse(const std::string& text, Value& value);

// Writes value as indented JSON with a final newline.
std::string dump(const Value& value);

// Writes value on one line with no spaces and no newline, for messages sent one per line.
std::string dump_line(const Value& value);

} // namespace fv::json
