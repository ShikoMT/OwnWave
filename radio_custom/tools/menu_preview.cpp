// Genera PNGs de ejemplo del menu (para ver el diseno sin abrir el juego).
// Uso: menu_preview <fondo.png|-> <salida_sin_extension> [escala]
#include "../menu_render.h"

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

void Save(IWICImagingFactory* wic, const card::Image& c, const card::Image& bg, const std::wstring& path) {
    int W = c.w + 80, H = c.h + 60;
    std::vector<uint8_t> px(static_cast<size_t>(W) * H * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            uint8_t* d = &px[(static_cast<size_t>(y) * W + x) * 4];
            if (bg.w) {
                const uint8_t* s = &bg.bgra[(static_cast<size_t>(y * bg.h / H) * bg.w + x * bg.w / W) * 4];
                for (int k = 0; k < 3; ++k) d[k] = s[k];
            } else {
                float t = static_cast<float>(x) / W, u = static_cast<float>(y) / H;
                d[0] = static_cast<uint8_t>(60 + 60 * t);
                d[1] = static_cast<uint8_t>(80 + 60 * u);
                d[2] = static_cast<uint8_t>(70 + 60 * (1 - t));
            }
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

card::MenuRow Row(card::MenuRow::Kind k, const wchar_t* label, const wchar_t* value = L"", bool on = false) {
    card::MenuRow r;
    r.kind = k;
    r.label = label;
    r.value = value;
    r.on = on;
    return r;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 1;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> wic;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    card::Image bg = std::wstring(argv[1]) == L"-" ? card::Image{} : Load(wic.Get(), argv[1]);
    std::wstring out = argv[2];
    float scale = argc > 3 ? static_cast<float>(_wtof(argv[3])) : 1.0f;
    using R = card::MenuRow;

    card::MenuView root;
    root.caption = L"RADIO";
    root.count = L"1 / 14";
    root.hint = L"Enter  prender / apagar";
    root.total = 14;
    root.visible = 12;
    root.rows = {Row(R::Toggle, L"OwnWave encendido", L"", true), Row(R::Value, L"Radio", L"Rastros"),
                 Row(R::Button, L"Siguiente tema"),             Row(R::Button, L"Tema anterior"),
                 Row(R::Toggle, L"Reproductor fijo"),           Row(R::Button, L"Play / pausa"),
                 Row(R::Button, L"Repetir tema"),               Row(R::Button, L"Aleatorio"),
                 Row(R::Value, L"Volumen", L"30"),              Row(R::Value, L"App de musica", L"Cualquiera que suene"),
                 Row(R::Button, L"Recargar radios"),            Row(R::Submenu, L"Tarjeta en pantalla")};
    root.rows[0].selected = true;
    auto a = card::RenderMenu(root, scale);
    if (a.w) Save(wic.Get(), a, bg, out + L"_raiz.png");

    root.rows[0].selected = false;
    root.rows[1].selected = true;
    root.count = L"2 / 14";
    root.hint = L"Izquierda / derecha  cambiar";
    auto b = card::RenderMenu(root, scale);
    if (b.w) Save(wic.Get(), b, bg, out + L"_valor.png");

    card::MenuView sub;
    sub.caption = L"RADIO  /  TARJETA";
    sub.count = L"3 / 6";
    sub.hint = L"La tarjeta queda en pantalla con play, repetir y aleatorio";
    sub.total = 7;
    sub.visible = 12;
    sub.rows = {Row(R::Toggle, L"Mostrar tarjeta", L"", true), Row(R::Value, L"Estilo", L"Vidrio"),
                Row(R::Section, L"TAMAÑO Y LUGAR"),             Row(R::Value, L"Tamaño", L"Mediana"),
                Row(R::Value, L"Lugar", L"Arriba a la izquierda"), Row(R::Value, L"Segundos", L"6"),
                Row(R::Button, L"Probar tarjeta")};
    sub.rows[3].selected = true;
    sub.rows[6].tag = L"NUEVO";
    sub.rows[6].tagRgba = 0x4F4FE0FF;
    auto c = card::RenderMenu(sub, scale);
    if (c.w) Save(wic.Get(), c, bg, out + L"_sub.png");
    std::printf("menu: %dx%d\n", a.w, a.h);
    return 0;
}
