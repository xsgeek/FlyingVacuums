#include "module_list.h"

#include <cstdlib>

#include "settings_model.h"

namespace fv {
namespace {

// A float option value as the short number people wrote (0.05, not 0.05000000074505806).
json::Value number(float value) { return json::Value::of(std::strtod(settings::format_number(value).c_str(), nullptr)); }

} // namespace

json::Value module_list(const fv_style_api* const* modules, std::size_t count, const char* default_id) {
    json::Value doc = json::Value::object();
    doc.at("version") = json::Value::of(1.0);
    doc.at("default") = json::Value::of(std::string(default_id));
    json::Value& list = doc.at("modules") = json::Value::array();
    for (std::size_t i = 0; i < count; ++i) {
        const fv_style_info& info = *modules[i]->describe();
        json::Value m = json::Value::object();
        m.at("id") = json::Value::of(std::string(info.id));
        m.at("name") = json::Value::of(std::string(info.name));
        m.at("description") = json::Value::of(std::string(info.description));
        json::Value& options = m.at("options") = json::Value::array();
        for (uint32_t k = 0; k < info.option_count; ++k) {
            const fv_option& o = info.options[k];
            json::Value option = json::Value::object();
            option.at("key") = json::Value::of(std::string(o.key));
            option.at("label") = json::Value::of(std::string(o.label));
            if (o.kind == FV_OPTION_CHOICE) {
                option.at("kind") = json::Value::of(std::string("choice"));
                option.at("default") = json::Value::of(settings::default_text(o));
                const auto values = settings::split_choices(o.choices);
                const auto labels = settings::split_choices(o.choice_labels);
                json::Value& choices = option.at("choices") = json::Value::array();
                for (size_t c = 0; c < values.size(); ++c) {
                    json::Value choice = json::Value::object();
                    choice.at("value") = json::Value::of(values[c]);
                    choice.at("label") = json::Value::of(c < labels.size() ? labels[c] : values[c]);
                    choices.items.push_back(std::move(choice));
                }
            } else {
                option.at("kind") = json::Value::of(std::string("number"));
                option.at("default") = number(o.initial);
                option.at("min") = number(o.min);
                option.at("max") = number(o.max);
                option.at("step") = number(o.step);
            }
            options.items.push_back(std::move(option));
        }
        list.items.push_back(std::move(m));
    }
    return doc;
}

std::string base64(const std::string& bytes) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const unsigned n = static_cast<unsigned char>(bytes[i]) << 16 | static_cast<unsigned char>(bytes[i + 1]) << 8 |
                           static_cast<unsigned char>(bytes[i + 2]);
        out += digits[n >> 18];
        out += digits[n >> 12 & 63];
        out += digits[n >> 6 & 63];
        out += digits[n & 63];
    }
    if (i < bytes.size()) {
        const bool two = i + 1 < bytes.size();
        const unsigned n = static_cast<unsigned char>(bytes[i]) << 16 | (two ? static_cast<unsigned char>(bytes[i + 1]) << 8 : 0);
        out += digits[n >> 18];
        out += digits[n >> 12 & 63];
        out += two ? digits[n >> 6 & 63] : '=';
        out += '=';
    }
    return out;
}

} // namespace fv
