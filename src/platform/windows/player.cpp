#include "player.h"

#include <algorithm>

#include "core/settings_model.h"
#include "log.h"
#include "styles/registry.h"
#include "styles/rotation.h"

namespace fv::win {

ModuleChoice choose_module(const json::Value& saved, const std::string& id) {
    std::vector<std::string> ids;
    std::size_t count = 0;
    const fv_style_api* const* modules = fv::styles::choices(count);
    for (std::size_t i = 0; i < count; ++i) ids.push_back(modules[i]->describe()->id);
    const std::string chosen = id.empty() ? settings::module_id(saved, ids, fv::styles::default_style()->describe()->id) : id;
    ModuleChoice choice;
    choice.api = fv::styles::find_choice(chosen.c_str());
    if (choice.api) choice.options = settings::options_for(saved, *choice.api->describe());
    return choice;
}

float rotation_minutes(const Options& options) {
    float minutes = fv::styles::default_rotation_minutes;
    fv::styles::Rotation check;
    for (const auto& [key, value] : options)
        if (key == fv::styles::rotation_minutes_key && check.set_minutes(value.c_str())) minutes = check.minutes();
    return minutes;
}

float bake_scale(const fv_style_info& info, long tallest) {
    return std::clamp(info.bake_scale_per_height * static_cast<float>(std::max(1L, tallest)), 0.1f, 1.0f);
}

bool Player::start(Renderer& renderer, const fv_style_api* api, const Options& options, HWND window, UINT width,
                   UINT height, uint32_t seed) {
    api_ = api;
    window_ = window;
    const fv_style_info* info = api->describe();
    items_.resize(info->max_instances);
    frame_ = {items_.data(), 0, info->max_instances, static_cast<float>(width), static_cast<float>(height)};
    style_ = api->create(seed);
    if (!style_) return false;
    api->resize(style_, static_cast<float>(width), static_cast<float>(height));
    for (const auto& [key, value] : options) apply(key, value);
    return window ? renderer.attach(target_, window, width, height) : renderer.create_offscreen(target_, width, height);
}

bool Player::restart(const fv_style_api* api, const Options& options, uint32_t seed) {
    if (style_) api_->destroy(style_);
    api_ = api;
    const fv_style_info* info = api->describe();
    items_.assign(info->max_instances, fv_instance{});
    frame_.items = items_.data();
    frame_.capacity = info->max_instances;
    frame_.count = 0;
    style_ = api->create(seed);
    if (!style_) return false;
    api->resize(style_, frame_.width, frame_.height);
    for (const auto& [key, value] : options) apply(key, value);
    return true;
}

void Player::stop(Renderer& renderer) {
    if (style_) api_->destroy(style_);
    style_ = nullptr;
    renderer.release(target_);
}

bool Player::apply(const std::string& key, const std::string& value) {
    if (!style_) return false;
    if (api_->apply(style_, key.c_str(), value.c_str())) return true;
    log_line(L"%hs does not take %hs=%hs", api_->describe()->id, key.c_str(), value.c_str());
    return false;
}

void Player::step(Renderer& renderer, float dt) {
    if (resized_ && window_) {
        RECT r;
        GetClientRect(window_, &r);
        const UINT w = static_cast<UINT>(std::max(1L, r.right)), h = static_cast<UINT>(std::max(1L, r.bottom));
        if (w != target_.width || h != target_.height) {
            renderer.resize(target_, w, h);
            api_->resize(style_, static_cast<float>(w), static_cast<float>(h));
            frame_.width = static_cast<float>(w);
            frame_.height = static_cast<float>(h);
        }
    }
    resized_ = false;
    api_->update(style_, dt);
    frame_.count = 0;
    api_->emit(style_, &frame_);
    renderer.wait(target_);
    renderer.draw(target_, frame_);
}

bool Player::snapshot_png(Renderer& renderer, std::string& png) {
    if (!style_) return false;
    Renderer::Target picture;
    const UINT w = static_cast<UINT>(frame_.width), h = static_cast<UINT>(frame_.height);
    bool ok = renderer.create_offscreen(picture, std::max(1u, w), std::max(1u, h));
    if (ok) {
        frame_.count = 0;
        api_->emit(style_, &frame_);
        renderer.draw(picture, frame_);
        ok = renderer.encode_png(picture, png);
    }
    renderer.release(picture);
    return ok;
}

bool Player::reattach(Renderer& renderer) {
    RECT r;
    GetClientRect(window_, &r);
    resized_ = true;
    return renderer.attach(target_, window_, static_cast<UINT>(std::max(1L, r.right)), static_cast<UINT>(std::max(1L, r.bottom)));
}

} // namespace fv::win
