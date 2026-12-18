// One module playing in one place: a window or an off-screen picture. The screen saver runs one per monitor; the
// settings window runs one in its preview. Several players share one Renderer.
#pragma once

#include <windows.h>

#include <string>
#include <utility>
#include <vector>

#include "core/json.h"
#include "renderer.h"

namespace fv::win {

using Options = std::vector<std::pair<std::string, std::string>>;

// The module to play and its options: from the saved settings, unless id names another module.
struct ModuleChoice {
    const fv_style_api* api = nullptr;
    Options options;
};
// The saved choice (or `id`) and its saved options. It may be Cycle or Random (styles/rotation.h): then
// rotation_minutes() reads its time span from the options, and each module it plays takes its own saved options.
ModuleChoice choose_module(const json::Value& saved, const std::string& id = {});
float rotation_minutes(const Options& options);

// The atlas scale for a module drawn on screens up to `tallest` pixels high.
float bake_scale(const fv_style_info& info, long tallest);

class Player {
public:
    // window may be null for an off-screen picture of width x height.
    bool start(Renderer& renderer, const fv_style_api* api, const Options& options, HWND window, UINT width, UINT height,
               uint32_t seed);
    void stop(Renderer& renderer);
    // Another module (or a fresh start) in the same place, keeping the swap chain. Bake the new module's art first.
    bool restart(const fv_style_api* api, const Options& options, uint32_t seed);
    bool apply(const std::string& key, const std::string& value);
    void set_quality(int quality) { if (style_) api_->set_quality(style_, quality); } // FV_QUALITY_LOW or FV_QUALITY_FULL

    // Follows the window's size, moves time on and draws one frame (not yet presented).
    void step(Renderer& renderer, float dt);
    // Moves time on without drawing.
    void advance(float dt) { api_->update(style_, dt); }
    bool present(Renderer& renderer) { return renderer.present(target_); }
    // Shows plain black (before detach, when this place goes dark).
    void present_black(Renderer& renderer) { renderer.present_black(target_); }
    // Before the renderer is made again: lets go of the swap chain (a window may hold only one).
    void detach(Renderer& renderer) { renderer.release(target_); }
    // After the renderer was made again: a new swap chain for the same window.
    bool reattach(Renderer& renderer);
    bool save_png(Renderer& renderer, const wchar_t* path) { return renderer.save_png(target_, path); }
    // The current frame as a PNG, drawn again off screen at this place's size (a window's back buffer can't be read
    // after it is presented). Moves no time on.
    bool snapshot_png(Renderer& renderer, std::string& png);
    const fv_style_api* api() const { return api_; }

    HWND window() const { return window_; }
    uint32_t instances() const { return frame_.count; }
    void resized() { resized_ = true; }

private:
    const fv_style_api* api_ = nullptr;
    void* style_ = nullptr;
    HWND window_ = nullptr;
    Renderer::Target target_;
    std::vector<fv_instance> items_;
    fv_frame frame_{};
    bool resized_ = false;
};

} // namespace fv::win
