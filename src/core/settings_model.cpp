#include "settings_model.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace fv::settings {

std::vector<std::string> split_choices(const char* list) {
    std::vector<std::string> out;
    if (!list) return out;
    std::string item;
    for (const char* p = list;; ++p) {
        if (*p == '|' || *p == '\0') {
            out.push_back(item);
            item.clear();
            if (!*p) break;
        } else {
            item += *p;
        }
    }
    return out;
}

std::string format_number(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.4g", static_cast<double>(value));
    return buffer;
}

float snap(const fv_option& option, float value) {
    if (!std::isfinite(value)) value = option.initial;
    if (option.step > 0) value = option.min + std::round((value - option.min) / option.step) * option.step;
    if (value < option.min) value = option.min;
    if (value > option.max) value = option.max;
    return std::round(value * 10000.0f) / 10000.0f; // no 0.30000001 in the file
}

std::string default_text(const fv_option& option) {
    if (option.kind == FV_OPTION_CHOICE) {
        const auto choices = split_choices(option.choices);
        const size_t index = static_cast<size_t>(option.initial);
        return index < choices.size() ? choices[index] : (choices.empty() ? std::string() : choices.front());
    }
    return format_number(snap(option, option.initial));
}

namespace {

const json::Value* saved_value(const json::Value& doc, const char* module, const char* key) {
    const json::Value* modules = doc.find("modules");
    const json::Value* own = modules ? modules->find(module) : nullptr;
    return own ? own->find(key) : nullptr;
}

} // namespace

std::string module_id(const json::Value& doc, const std::vector<std::string>& known_ids, const std::string& fallback) {
    const json::Value* v = doc.find("module");
    if (v && v->kind == json::Value::Kind::string)
        for (const auto& id : known_ids)
            if (id == v->text) return id;
    return fallback;
}

void set_module_id(json::Value& doc, const std::string& id) {
    doc.at("version") = json::Value::of(static_cast<double>(version));
    doc.at("module") = json::Value::of(id);
}

std::string option_text(const json::Value& doc, const char* module, const fv_option& option) {
    const json::Value* v = saved_value(doc, module, option.key);
    if (v && option.kind == FV_OPTION_CHOICE && v->kind == json::Value::Kind::string)
        for (const auto& choice : split_choices(option.choices))
            if (choice == v->text) return choice;
    if (v && option.kind == FV_OPTION_NUMBER && v->kind == json::Value::Kind::number &&
        v->number >= option.min - 1e-6 && v->number <= option.max + 1e-6)
        return format_number(snap(option, static_cast<float>(v->number)));
    return default_text(option);
}

std::vector<std::pair<std::string, std::string>> options_for(const json::Value& doc, const fv_style_info& info) {
    std::vector<std::pair<std::string, std::string>> out;
    for (uint32_t i = 0; i < info.option_count; ++i)
        out.emplace_back(info.options[i].key, option_text(doc, info.id, info.options[i]));
    return out;
}

void set_option(json::Value& doc, const char* module, const fv_option& option, const std::string& text) {
    doc.at("version") = json::Value::of(static_cast<double>(version));
    json::Value& slot = doc.at("modules").at(module).at(option.key);
    if (option.kind == FV_OPTION_CHOICE) {
        slot = json::Value::of(text);
        return;
    }
    char* end = nullptr;
    const float x = std::strtof(text.c_str(), &end);
    // Through text, so the file holds 0.3 and not the float's 0.30000001192092896.
    const std::string snapped = format_number(snap(option, end == text.c_str() ? option.initial : x));
    slot = json::Value::of(std::strtod(snapped.c_str(), nullptr));
}

} // namespace fv::settings
