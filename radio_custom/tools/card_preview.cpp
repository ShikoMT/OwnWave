// Genera PNGs de ejemplo de la tarjeta (para ver el diseno sin abrir el juego).
// Uso: card_preview <tapa.jpg|-> <salida_sin_extension>
#include "../card_render.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdio>
#include <string>

using Microsoft::WRL::ComPtr;

card::Image Load(IWICImagingFactory* wic, const wchar_t* path) {
    card::Image img;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(wic->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return img;
    ComPtr<IWICBitmapFrameDecode> frame;
    dec->GetFrame(0, &frame);
    ComPtr<IWICFormatConverter> conv;
    wic->CreateFormatConverter(&conv);
    conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom);
    UINT w, h;
    conv->GetSize(&w, &h);
    img.w = w;
    img.h = h;
    img.bgra.resize(static_cast<size_t>(w) * h * 4);
    conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(img.bgra.size()), img.bgra.data());
    img.id = 1;
    return img;
}

// La tarjeta sobre un fondo tipo juego (degradado), para ver la transparencia.
void Save(IWICImagingFactory* wic, const card::Image& c, const std::wstring& path) {
    int W = c.w + 80, H = c.h + 60;
    std::vector<uint8_t> px(static_cast<size_t>(W) * H * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            uint8_t* d = &px[(static_cast<size_t>(y) * W + x) * 4];
            float t = static_cast<float>(x) / W, u = static_cast<float>(y) / H;
            d[0] = static_cast<uint8_t>(120 + 100 * t);       // B
            d[1] = static_cast<uint8_t>(70 + 90 * u);         // G
            d[2] = static_cast<uint8_t>(40 + 150 * (1 - t));  // R
            d[3] = 255;
        }
    for (int y = 0; y < c.h; ++y)
        for (int x = 0; x < c.w; ++x) {
            const uint8_t* s = &c.bgra[(static_cast<size_t>(y) * c.w + x) * 4];
            uint8_t* d = &px[(static_cast<size_t>(y + 30) * W + x + 40) * 4];
            for (int k = 0; k < 3; ++k) d[k] = static_cast<uint8_t>(s[k] + d[k] * (255 - s[3]) / 255);
        }
    ComPtr<IWICStream> st;
    wic->CreateStream(&st);
    st->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    ComPtr<IWICBitmapEncoder> enc;
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    enc->Initialize(st.Get(), WICBitmapEncoderNoCache);
    ComPtr<IWICBitmapFrameEncode> fr;
    enc->CreateNewFrame(&fr, nullptr);
    fr->Initialize(nullptr);
    fr->SetSize(W, H);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    fr->SetPixelFormat(&fmt);
    fr->WritePixels(H, W * 4, static_cast<UINT>(px.size()), px.data());
    fr->Commit();
    enc->Commit();
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 1;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> wic;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    card::Image cover = std::wstring(argv[1]) == L"-" ? card::Image{} : Load(wic.Get(), argv[1]);
    std::wstring out = argv[2];
    for (int st = 0; st < card::kStyleCount; ++st) {
        card::Content radio{L"RADIO CUSTOM", L"This is Core", L"24 temas", cover};
        card::Content track{L"THIS IS CORE", L"Nombre del tema bastante largo para ver el corte", L"Artista", cover, 0.42f, L"1:37 / 3:52"};
        const wchar_t* name = st == card::kGlass ? L"vidrio" : L"spotify";
        auto a = card::Render(radio, static_cast<card::Style>(st), 1.0f);
        auto b = card::Render(track, static_cast<card::Style>(st), 1.0f);
        if (a.w) Save(wic.Get(), a, out + L"_" + name + L"_radio.png");
        if (b.w) Save(wic.Get(), b, out + L"_" + name + L"_tema.png");
        card::Content fixed = track;
        fixed.controls = true;
        fixed.shuffle = true;
        fixed.repeat = 2;
        auto f = card::Render(fixed, static_cast<card::Style>(st), 1.0f);
        if (f.w) Save(wic.Get(), f, out + L"_" + name + L"_fijo.png");
        fixed.playing = false;
        fixed.shuffle = false;
        fixed.repeat = 0;
        auto g = card::Render(fixed, static_cast<card::Style>(st), 1.0f);
        if (g.w) Save(wic.Get(), g, out + L"_" + name + L"_pausa.png");
        std::printf("%ls: %dx%d\n", name, b.w, b.h);
    }
    return 0;
}
