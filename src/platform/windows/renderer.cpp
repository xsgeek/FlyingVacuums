#include "renderer.h"

#include <d2d1_3.h>
#include <shlwapi.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "log.h"
#include "sprite_ps.h"
#include "sprite_vs.h"

namespace fv::win {
namespace {

constexpr UINT atlas_padding = 4;   // keeps neighbours apart in the smaller mip levels
constexpr UINT strip_vertices = 18; // 8 rows, as in sprite.hlsl

ArtSource g_art_source = nullptr;
int g_art_failures = 0;

bool load_resource(const char* name, const void*& data, DWORD& size) {
    if (g_art_source && std::strncmp(name, "scene:", 6) == 0) {
        size_t length = 0;
        if (!g_art_source(name, data, length) || !length || length > 0xffffffffu) return false;
        size = static_cast<DWORD>(length);
        return true;
    }
    HRSRC found = FindResourceA(nullptr, name, MAKEINTRESOURCEA(10)); // RT_RCDATA
    if (!found) return false;
    HGLOBAL loaded = LoadResource(nullptr, found);
    if (!loaded) return false;
    data = LockResource(loaded);
    size = SizeofResource(nullptr, found);
    return data && size;
}

} // namespace

void set_art_source(ArtSource source) { g_art_source = source; }

int art_failures() { return g_art_failures; }

bool Renderer::create() {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                        D3D_FEATURE_LEVEL_10_0};
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, ARRAYSIZE(levels),
                                   D3D11_SDK_VERSION, &device_, nullptr, &context_);
    if (FAILED(hr)) {
        log_line(L"no hardware device (0x%08X); using WARP", static_cast<unsigned>(hr));
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels, ARRAYSIZE(levels),
                               D3D11_SDK_VERSION, &device_, nullptr, &context_);
    }
    if (FAILED(hr)) return false;

    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(device_.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(&factory_))))
        return false;

    if (FAILED(device_->CreateVertexShader(g_vs_main, sizeof g_vs_main, nullptr, &vs_)) ||
        FAILED(device_->CreatePixelShader(g_ps_main, sizeof g_ps_main, nullptr, &ps_)))
        return false;

    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"M", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"M", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"LOCAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"UV", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"TINT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"SHAPE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"SHAPE", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if (FAILED(device_->CreateInputLayout(elements, ARRAYSIZE(elements), g_vs_main, sizeof g_vs_main, &layout_)))
        return false;

    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = 16;
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device_->CreateBuffer(&cb, nullptr, &screen_))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device_->CreateSamplerState(&sd, &sampler_))) return false;

    D3D11_BLEND_DESC bd{};
    auto& rt = bd.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = rt.SrcBlendAlpha = D3D11_BLEND_ONE; // premultiplied alpha
    rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device_->CreateBlendState(&bd, &blend_))) return false;

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE; // mirrored matrices are fine
    rd.DepthClipEnable = TRUE;
    return SUCCEEDED(device_->CreateRasterizerState(&rd, &raster_));
}

void Renderer::reset() {
    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    *this = Renderer{};
}

bool Renderer::bake(const fv_style_info& info, float scale) {
    // Shelf-pack every sprite at this scale; shrink the scale if the atlas would be too big.
    struct Place {
        UINT x, y, w, h;
    };
    std::vector<Place> places(info.sprite_count);
    UINT width = 2048, height = 0;
    for (int attempt = 0; attempt < 8; ++attempt) {
        UINT x = 0, y = 0, row = 0;
        for (uint32_t i = 0; i < info.sprite_count; ++i) {
            const float* vb = info.sprites[i].view_box;
            const UINT w = static_cast<UINT>(std::ceil(vb[2] * scale)) + 2 * atlas_padding;
            const UINT h = static_cast<UINT>(std::ceil(vb[3] * scale)) + 2 * atlas_padding;
            if (x + w > width) {
                x = 0;
                y += row;
                row = 0;
            }
            places[i] = {x, y, w, h};
            x += w;
            row = std::max(row, h);
        }
        height = y + row;
        if (height <= 4096) break;
        scale *= 0.8f;
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 0; // the full chain, made by GenerateMips
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &texture))) return false;

    // Direct2D draws the vector art straight into the top level of the texture.
    ComPtr<ID2D1Factory1> d2d_factory;
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<ID2D1Device> d2d_device;
    ComPtr<ID2D1DeviceContext> dc;
    ComPtr<ID2D1DeviceContext5> dc5;
    ComPtr<IDXGIResource1> resource;
    ComPtr<IDXGISurface2> surface;
    ComPtr<ID2D1Bitmap1> bitmap;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d_factory.GetAddressOf())) ||
        FAILED(device_.As(&dxgi)) || FAILED(d2d_factory->CreateDevice(dxgi.Get(), &d2d_device)) ||
        FAILED(d2d_device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc)) || FAILED(dc.As(&dc5)) ||
        FAILED(texture.As(&resource)) || FAILED(resource->CreateSubresourceSurface(0, &surface))) {
        log_line(L"Direct2D with SVG is not available");
        return false;
    }
    const D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(dc->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &bitmap))) return false;

    dc->SetTarget(bitmap.Get());
    g_art_failures = 0;
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    slots_.assign(info.sprite_count, {});
    for (uint32_t i = 0; i < info.sprite_count; ++i) {
        const fv_sprite_def& sprite = info.sprites[i];
        const float* vb = sprite.view_box;
        const Place& p = places[i];
        SpriteSlot& slot = slots_[i];
        for (int k = 0; k < 4; ++k) slot.local[k] = vb[k];
        slot.uv[0] = static_cast<float>(p.x + atlas_padding) / width;
        slot.uv[1] = static_cast<float>(p.y + atlas_padding) / height;
        slot.uv[2] = vb[2] * scale / width;
        slot.uv[3] = vb[3] * scale / height;

        const void* data = nullptr;
        DWORD size = 0;
        ComPtr<ID2D1SvgDocument> document;
        if (!load_resource(sprite.resource, data, size)) {
            log_line(L"missing art resource %hs", sprite.resource);
            ++g_art_failures;
            continue;
        }
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(static_cast<const BYTE*>(data), size));
        if (!stream || FAILED(dc5->CreateSvgDocument(stream.Get(), D2D1::SizeF(vb[2], vb[3]), &document))) {
            log_line(L"could not read the art %hs", sprite.resource);
            ++g_art_failures;
            continue;
        }
        dc->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                         D2D1::Matrix3x2F::Translation(static_cast<float>(p.x + atlas_padding),
                                                       static_cast<float>(p.y + atlas_padding)));
        dc5->DrawSvgDocument(document.Get());
    }
    const HRESULT drawn = dc->EndDraw();
    dc->SetTarget(nullptr);
    if (FAILED(drawn)) return false;

    atlas_.Reset();
    if (FAILED(device_->CreateShaderResourceView(texture.Get(), nullptr, &atlas_))) return false;
    context_->GenerateMips(atlas_.Get());
    atlas_width_ = width;
    atlas_height_ = height;
    for (int k = 0; k < 3; ++k) background_[k] = info.background[k];
    scale_ = scale;
    return ensure_instance_buffer(info.max_instances);
}

bool Renderer::ensure_instance_buffer(UINT count) {
    if (count <= instance_capacity_) return true;
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(sizeof(GpuInstance) * count);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    instances_.Reset();
    if (FAILED(device_->CreateBuffer(&bd, nullptr, &instances_))) return false;
    instance_capacity_ = count;
    return true;
}

bool Renderer::attach(Target& target, HWND window, UINT width, UINT height) {
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = std::max(width, 1u);
    sd.Height = std::max(height, 1u);
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    ComPtr<IDXGISwapChain1> chain;
    if (FAILED(factory_->CreateSwapChainForHwnd(device_.Get(), window, &sd, nullptr, nullptr, &chain)) ||
        FAILED(chain.As(&target.swap_chain)))
        return false;
    factory_->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    target.swap_chain->SetMaximumFrameLatency(1);
    target.waitable = target.swap_chain->GetFrameLatencyWaitableObject();
    return resize(target, sd.Width, sd.Height);
}

bool Renderer::resize(Target& target, UINT width, UINT height) {
    width = std::max(width, 1u);
    height = std::max(height, 1u);
    target.view.Reset();
    if (target.swap_chain) {
        context_->OMSetRenderTargets(0, nullptr, nullptr);
        if (target.width && FAILED(target.swap_chain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN,
                                                                     DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)))
            return false;
        ComPtr<ID3D11Texture2D> back;
        if (FAILED(target.swap_chain->GetBuffer(0, IID_PPV_ARGS(&back))) ||
            FAILED(device_->CreateRenderTargetView(back.Get(), nullptr, &target.view)))
            return false;
    }
    target.width = width;
    target.height = height;
    return true;
}

bool Renderer::create_offscreen(Target& target, UINT width, UINT height) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &target.texture)) ||
        FAILED(device_->CreateRenderTargetView(target.texture.Get(), nullptr, &target.view)))
        return false;
    target.width = width;
    target.height = height;
    return true;
}

void Renderer::release(Target& target) {
    if (target.swap_chain) target.swap_chain->SetFullscreenState(FALSE, nullptr);
    if (target.waitable) CloseHandle(target.waitable);
    target = Target{};
}

void Renderer::wait(const Target& target) const {
    if (target.waitable) WaitForSingleObjectEx(target.waitable, 100, TRUE);
}

void Renderer::draw(Target& target, const fv_frame& frame) {
    ID3D11RenderTargetView* view = target.view.Get();
    context_->OMSetRenderTargets(1, &view, nullptr);
    context_->ClearRenderTargetView(view, background_);
    const D3D11_VIEWPORT vp = {0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
    context_->RSSetViewports(1, &vp);
    const UINT count = std::min(frame.count, instance_capacity_);
    if (!count || !atlas_) return;

    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(context_->Map(screen_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        float* s = static_cast<float*>(mapped.pData);
        s[0] = 2.0f / target.width;
        s[1] = 2.0f / target.height;
        s[2] = s[3] = 0;
        context_->Unmap(screen_.Get(), 0);
    }
    if (FAILED(context_->Map(instances_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    GpuInstance* out = static_cast<GpuInstance*>(mapped.pData);
    UINT written = 0;
    for (UINT i = 0; i < count; ++i) {
        const fv_instance& n = frame.items[i];
        if (n.sprite >= slots_.size()) continue;
        const SpriteSlot& slot = slots_[n.sprite];
        GpuInstance& g = out[written++];
        g.m_abcd[0] = n.m.a;
        g.m_abcd[1] = n.m.b;
        g.m_abcd[2] = n.m.c;
        g.m_abcd[3] = n.m.d;
        g.m_ef[0] = n.m.e;
        g.m_ef[1] = n.m.f;
        g.m_ef[2] = (n.flags & FV_ADDITIVE) ? 1.0f : 0.0f;
        g.m_ef[3] = (n.flags & FV_CURVE) ? 3.0f : (n.flags & FV_BEND) ? ((n.flags & FV_BEND_ALONG_X) ? 2.0f : 1.0f) : 0.0f;
        for (int k = 0; k < 4; ++k) {
            g.local[k] = slot.local[k];
            g.uv[k] = slot.uv[k];
            g.tint[k] = n.tint[k];
        }
        for (int k = 0; k < 8; ++k) g.shape[k] = n.shape[k];
    }
    context_->Unmap(instances_.Get(), 0);

    const UINT stride = sizeof(GpuInstance), offset = 0;
    ID3D11Buffer* buffer = instances_.Get();
    context_->IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
    context_->IASetInputLayout(layout_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context_->VSSetShader(vs_.Get(), nullptr, 0);
    ID3D11Buffer* cb = screen_.Get();
    context_->VSSetConstantBuffers(0, 1, &cb);
    context_->PSSetShader(ps_.Get(), nullptr, 0);
    ID3D11ShaderResourceView* srv = atlas_.Get();
    context_->PSSetShaderResources(0, 1, &srv);
    ID3D11SamplerState* sampler = sampler_.Get();
    context_->PSSetSamplers(0, 1, &sampler);
    context_->OMSetBlendState(blend_.Get(), nullptr, 0xffffffff);
    context_->RSSetState(raster_.Get());
    context_->DrawInstanced(strip_vertices, written, 0, 0);
}

void Renderer::present_black(Target& target) {
    if (!target.swap_chain || !target.view) return;
    const float black[4] = {0, 0, 0, 1};
    ID3D11RenderTargetView* view = target.view.Get();
    context_->OMSetRenderTargets(1, &view, nullptr);
    context_->ClearRenderTargetView(view, black);
    target.swap_chain->Present(0, 0);
}

bool Renderer::present(Target& target) {
    if (!target.swap_chain) return true;
    const HRESULT hr = target.swap_chain->Present(1, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        log_line(L"the graphics device was lost (0x%08X)", static_cast<unsigned>(device_->GetDeviceRemovedReason()));
        return false;
    }
    return true;
}

bool Renderer::save_png(Target& target, const wchar_t* path) {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
           SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE)) &&
           write_png(target, stream.Get());
}

bool Renderer::encode_png(Target& target, std::string& png) {
    ComPtr<IStream> stream;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !write_png(target, stream.Get())) return false;
    HGLOBAL memory = nullptr;
    STATSTG stat{};
    if (FAILED(GetHGlobalFromStream(stream.Get(), &memory)) || FAILED(stream->Stat(&stat, STATFLAG_NONAME))) return false;
    const void* bytes = GlobalLock(memory);
    if (!bytes) return false;
    png.assign(static_cast<const char*>(bytes), static_cast<size_t>(stat.cbSize.QuadPart));
    GlobalUnlock(memory);
    return true;
}

bool Renderer::write_png(Target& target, IStream* out) {
    if (!target.texture) return false;
    D3D11_TEXTURE2D_DESC td;
    target.texture->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device_->CreateTexture2D(&td, nullptr, &staging))) return false;
    context_->CopyResource(staging.Get(), target.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;

    bool ok = false;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(out, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(td.Width, td.Height))) {
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA; // the PNG encoder may answer with another format
        ok = SUCCEEDED(frame->SetPixelFormat(&format)) && format == GUID_WICPixelFormat32bppBGRA &&
             SUCCEEDED(frame->WritePixels(td.Height, mapped.RowPitch, mapped.RowPitch * td.Height,
                                          static_cast<BYTE*>(mapped.pData))) &&
             SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    }
    context_->Unmap(staging.Get(), 0);
    return ok;
}

} // namespace fv::win
