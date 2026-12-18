// The Direct3D 11 sprite renderer: one device for every window, the art baked once into a texture atlas by
// Direct2D, and each frame one instance upload and one instanced draw.
#pragma once

#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "core/style.h"

namespace fv::win {

using Microsoft::WRL::ComPtr;

// Where art that is not embedded comes from: names like "scene:<id>:<picture>" (scene_library.h).
using ArtSource = bool (*)(const char* name, const void*& data, size_t& size);
void set_art_source(ArtSource source);
// How many sprites the last Renderer::bake could not read or draw.
int art_failures();

class Renderer {
public:
    // A place to draw: a window's swap chain, or an off-screen texture for snapshots.
    struct Target {
        ComPtr<IDXGISwapChain2> swap_chain;
        ComPtr<ID3D11Texture2D> texture; // off-screen only
        ComPtr<ID3D11RenderTargetView> view;
        HANDLE waitable = nullptr;
        UINT width = 0, height = 0;
    };

    bool create();
    // Lets go of the device and everything made with it (release every target first), ready to create() again.
    void reset();
    // Draws every sprite the style describes into the atlas, at `scale` pixels per sprite unit.
    bool bake(const fv_style_info& info, float scale);
    bool attach(Target& target, HWND window, UINT width, UINT height);
    bool resize(Target& target, UINT width, UINT height);
    bool create_offscreen(Target& target, UINT width, UINT height);
    void release(Target& target);

    void wait(const Target& target) const;
    void draw(Target& target, const fv_frame& frame);
    bool present(Target& target); // false when the device was lost
    // Shows plain black. Before a swap chain is let go: Windows keeps showing its last frame, and GDI can't paint over it.
    void present_black(Target& target);
    bool save_png(Target& target, const wchar_t* path); // off-screen targets only
    bool encode_png(Target& target, std::string& png);  // the same, into memory

    bool ready() const { return atlas_ != nullptr; }
    float atlas_scale() const { return scale_; }
    UINT atlas_width() const { return atlas_width_; }
    UINT atlas_height() const { return atlas_height_; }

private:
    struct SpriteSlot {
        float local[4];
        float uv[4];
    };
    struct GpuInstance {
        float m_abcd[4];
        float m_ef[4];
        float local[4];
        float uv[4];
        float tint[4];
        float shape[8];
    };

    bool ensure_instance_buffer(UINT count);
    bool write_png(Target& target, IStream* out);

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGIFactory2> factory_;
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11InputLayout> layout_;
    ComPtr<ID3D11Buffer> instances_;
    ComPtr<ID3D11Buffer> screen_;
    ComPtr<ID3D11SamplerState> sampler_;
    ComPtr<ID3D11BlendState> blend_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<ID3D11ShaderResourceView> atlas_;
    std::vector<SpriteSlot> slots_;
    UINT instance_capacity_ = 0;
    UINT atlas_width_ = 0, atlas_height_ = 0;
    float scale_ = 0;
    float background_[4] = {0, 0, 0, 1};
};

} // namespace fv::win
