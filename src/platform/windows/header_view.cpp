#include "header_view.h"

#include <d2d1_1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cmath>
#include <initializer_list>

namespace fv::win {
namespace {

using Microsoft::WRL::ComPtr;

constexpr wchar_t header_class[] = L"FlyingVacuumsHeader";

struct Header {
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> write;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<ID2D1Bitmap> icon;
    ComPtr<IDWriteTextFormat> title, subtitle;
    UINT dpi = 96;
};

D2D1_COLOR_F rgb(UINT32 c, float a = 1) { return D2D1::ColorF(c, a); }

void make_formats(Header& h) {
    h.title.Reset();
    h.subtitle.Reset();
    h.write->CreateTextFormat(L"Segoe UI Variable Display", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                              DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 28, L"en-us", &h.title);
    h.write->CreateTextFormat(L"Segoe UI Variable Text", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                              DWRITE_FONT_STRETCH_NORMAL, 14, L"en-us", &h.subtitle);
    for (IDWriteTextFormat* f : {h.title.Get(), h.subtitle.Get()})
        if (f) f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
}

bool make_target(Header& h, HWND window) {
    if (h.target) return true;
    RECT r;
    GetClientRect(window, &r);
    const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                                    static_cast<float>(h.dpi), static_cast<float>(h.dpi));
    if (FAILED(h.factory->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(r.right, r.bottom)),
                                                 &h.target)))
        return false;
    h.target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    // The icon at the size it is drawn, straight from the .ico, so it stays sharp at every scale.
    const int px = MulDiv(56, static_cast<int>(h.dpi), 96);
    HICON icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, px, px, 0));
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> converter;
    if (icon && h.wic && SUCCEEDED(h.wic->CreateBitmapFromHICON(icon, &bitmap)) &&
        SUCCEEDED(h.wic->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                        WICBitmapPaletteTypeCustom)))
        h.target->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &h.icon);
    if (icon) DestroyIcon(icon);
    return true;
}

// A 1950s starburst: four long rays, four short ones, and a bright middle.
void starburst(ID2D1RenderTarget* t, ID2D1Brush* brush, D2D1_POINT_2F c, float r) {
    for (int i = 0; i < 8; ++i) {
        const float a = 3.14159265f * i / 4, len = i % 2 ? r * 0.45f : r;
        t->DrawLine({c.x - std::cos(a) * len, c.y - std::sin(a) * len}, {c.x + std::cos(a) * len, c.y + std::sin(a) * len},
                    brush, i % 2 ? 1.0f : 1.5f);
    }
    t->FillEllipse(D2D1::Ellipse(c, r * 0.14f, r * 0.14f), brush);
}

void paint(Header& h, HWND window) {
    if (!make_target(h, window)) return;
    ID2D1HwndRenderTarget* t = h.target.Get();
    const D2D1_SIZE_F size = t->GetSize();
    const float w = size.width, height = size.height, band = 6;
    t->BeginDraw();
    t->SetTransform(D2D1::Matrix3x2F::Identity());

    // The night sky.
    ComPtr<ID2D1GradientStopCollection> stops;
    const D2D1_GRADIENT_STOP sky[] = {{0, rgb(0x081428)}, {1, rgb(0x1B2D58)}};
    t->CreateGradientStopCollection(sky, 2, &stops);
    ComPtr<ID2D1LinearGradientBrush> fill;
    t->CreateLinearGradientBrush({{0, 0}, {0, height}}, stops.Get(), &fill);
    t->FillRectangle({0, 0, w, height}, fill.Get());

    // Small stars, the same every time.
    ComPtr<ID2D1SolidColorBrush> brush;
    t->CreateSolidColorBrush(rgb(0xFFFFFF), &brush);
    UINT32 seed = 1950;
    for (int i = 0; i < 46; ++i) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        const float x = static_cast<float>(seed % 1000) / 1000 * w, y = static_cast<float>((seed / 1000) % 1000) / 1000 * (height - band);
        brush->SetOpacity(0.25f + static_cast<float>((seed >> 20) % 60) / 100);
        const float r = (seed >> 26) % 3 == 0 ? 1.1f : 0.7f;
        t->FillEllipse(D2D1::Ellipse({x, y}, r, r), brush.Get());
    }
    brush->SetOpacity(1);

    // Starbursts and an atom, on the right.
    brush->SetColor(rgb(0xF0CF55));
    starburst(t, brush.Get(), {w - 210, 26}, 11);
    starburst(t, brush.Get(), {w - 128, 70}, 7);
    starburst(t, brush.Get(), {w - 300, 62}, 6);
    brush->SetColor(rgb(0xC9D3DC, 0.85f));
    const D2D1_POINT_2F atom = {w - 64, height / 2 - 2};
    for (int i = 0; i < 3; ++i) {
        t->SetTransform(D2D1::Matrix3x2F::Rotation(60.0f * i, atom));
        t->DrawEllipse(D2D1::Ellipse(atom, 30, 10), brush.Get(), 1.4f);
    }
    t->SetTransform(D2D1::Matrix3x2F::Identity());
    brush->SetColor(rgb(0xE0585C));
    t->FillEllipse(D2D1::Ellipse(atom, 4.5f, 4.5f), brush.Get());

    // The icon and the name in chrome.
    const float left = 24;
    if (h.icon) t->DrawBitmap(h.icon.Get(), {left, (height - band - 56) / 2, left + 56, (height - band - 56) / 2 + 56});
    const wchar_t name[] = L"Before Light Flying Vacuums", sub[] = L"Screen saver settings";
    const float tx = left + 56 + 16, ty = 14;
    if (h.title) {
        brush->SetColor(rgb(0x000000, 0.55f));
        t->DrawText(name, ARRAYSIZE(name) - 1, h.title.Get(), {tx + 1, ty + 2, w, ty + 42}, brush.Get());
        const D2D1_GRADIENT_STOP chrome[] = {{0, rgb(0xFFFFFF)}, {0.45f, rgb(0xD9DFE4)}, {0.56f, rgb(0x8A949D)}, {1, rgb(0xF4F7F9)}};
        ComPtr<ID2D1GradientStopCollection> chrome_stops;
        t->CreateGradientStopCollection(chrome, 4, &chrome_stops);
        ComPtr<ID2D1LinearGradientBrush> chrome_brush;
        t->CreateLinearGradientBrush({{0, ty + 6}, {0, ty + 38}}, chrome_stops.Get(), &chrome_brush);
        t->DrawText(name, ARRAYSIZE(name) - 1, h.title.Get(), {tx, ty, w, ty + 42}, chrome_brush.Get());
    }
    if (h.subtitle) {
        brush->SetColor(rgb(0xA9BBD8));
        t->DrawText(sub, ARRAYSIZE(sub) - 1, h.subtitle.Get(), {tx + 2, ty + 42, w, ty + 62}, brush.Get());
    }

    // The tartan edge.
    brush->SetColor(rgb(0xA8222A));
    t->FillRectangle({0, height - band, w, height}, brush.Get());
    for (float x = 0; x < w; x += 24) {
        brush->SetColor(rgb(0x173D2B));
        t->FillRectangle({x, height - band, x + 8, height}, brush.Get());
        brush->SetColor(rgb(0x1B2A4A));
        t->FillRectangle({x + 14, height - band, x + 18, height}, brush.Get());
        brush->SetColor(rgb(0xF0CF55));
        t->FillRectangle({x + 4, height - band, x + 5, height}, brush.Get());
    }
    brush->SetColor(rgb(0x000000, 0.25f));
    t->FillRectangle({0, height - band, w, height - band + 1}, brush.Get());

    if (t->EndDraw() == D2DERR_RECREATE_TARGET) {
        h.target.Reset();
        h.icon.Reset();
    }
}

LRESULT CALLBACK header_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* h = reinterpret_cast<Header*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
    case WM_CREATE: {
        h = new Header;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(h));
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, h->factory.GetAddressOf());
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(h->write.GetAddressOf()));
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&h->wic));
        h->dpi = GetDpiForWindow(window);
        if (!h->factory || !h->write) return -1;
        make_formats(*h);
        return 0;
    }
    case WM_SIZE:
        if (h && h->target) h->target->Resize(D2D1::SizeU(LOWORD(lparam), HIWORD(lparam)));
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_DPICHANGED_AFTERPARENT:
        if (h) {
            h->dpi = GetDpiForWindow(window);
            h->target.Reset();
            h->icon.Reset();
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(window, &ps);
        if (h) paint(*h, window);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_NCDESTROY:
        delete h;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

HWND create_header_view(HWND parent, int id) {
    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = header_proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = header_class;
        registered = RegisterClassExW(&wc) != 0;
    }
    return CreateWindowExW(0, header_class, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
}

} // namespace fv::win
