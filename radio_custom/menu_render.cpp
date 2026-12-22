// Ver menu_render.h. Colores y formas copiados de OwnWave Setup (Theme / Brand en setup\).
#include "menu_render.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwrite_1.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace card {

std::wstring MenuView::Key() const {
    std::wstring k = caption + L'\x1' + count + L'\x1' + hint + L'\x1' + std::to_wstring(first) + L'/' +
                     std::to_wstring(total) + L'/' + std::to_wstring(visible);
    for (const auto& r : rows) {
        k += L'\x2';
        k += static_cast<wchar_t>(L'0' + r.kind);
        k += r.selected ? L'S' : L's';
        k += r.dim ? L'D' : L'd';
        k += r.on ? L'O' : L'o';
        k += r.label + L'\x1' + r.value + L'\x1' + r.tag + L'\x1' + std::to_wstring(r.tagRgba);
    }
    return k;
}

namespace {

std::atomic<uint64_t> g_ids{1ull << 44};  // aparte de las imagenes de la tarjeta

struct Factories {
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dw;
    ComPtr<IWICImagingFactory> wic;
    std::wstring display = L"Segoe UI", text = L"Segoe UI";
    bool ok = false;

    Factories() {
        ok = SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())) &&
             SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           reinterpret_cast<IUnknown**>(dw.GetAddressOf()))) &&
             SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
        if (!ok) return;
        ComPtr<IDWriteFontCollection> fonts;
        if (SUCCEEDED(dw->GetSystemFontCollection(&fonts))) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (SUCCEEDED(fonts->FindFamilyName(L"Segoe UI Variable Display", &index, &exists)) && exists)
                display = L"Segoe UI Variable Display";
            exists = FALSE;
            if (SUCCEEDED(fonts->FindFamilyName(L"Segoe UI Variable Text", &index, &exists)) && exists)
                text = L"Segoe UI Variable Text";
        }
    }
};

Factories& F() {
    thread_local Factories f;  // D2D de un solo hilo: uno por hilo
    return f;
}

D2D1_COLOR_F Rgb(int r, int g, int b, float a = 1.0f) { return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a); }

// Los colores del logo (Brand en el Setup).
const int kPink[3] = {236, 47, 134}, kPurple[3] = {177, 58, 214}, kViolet[3] = {125, 68, 224}, kBlue[3] = {79, 79, 224};

struct Painter {
    ID2D1RenderTarget* rt;
    Factories& f;
    float s;
    ComPtr<ID2D1SolidColorBrush> solid;
    ComPtr<ID2D1StrokeStyle> round;

    ID2D1SolidColorBrush* Solid(D2D1_COLOR_F c) {
        if (!solid) rt->CreateSolidColorBrush(c, &solid);
        else solid->SetColor(c);
        return solid.Get();
    }

    // Degrade rosa -> violeta -> azul entre dos puntos.
    ComPtr<ID2D1LinearGradientBrush> Brand(D2D1_POINT_2F a, D2D1_POINT_2F b, float alpha) {
        D2D1_GRADIENT_STOP st[4] = {
            {0.0f, Rgb(kPink[0], kPink[1], kPink[2], alpha)},
            {0.45f, Rgb(kPurple[0], kPurple[1], kPurple[2], alpha)},
            {0.75f, Rgb(kViolet[0], kViolet[1], kViolet[2], alpha)},
            {1.0f, Rgb(kBlue[0], kBlue[1], kBlue[2], alpha)},
        };
        ComPtr<ID2D1GradientStopCollection> col;
        ComPtr<ID2D1LinearGradientBrush> br;
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, 4, &col)))
            rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a, b), col.Get(), &br);
        return br;
    }

    // Mancha de color que se desvanece (fondo estilo Mica).
    void Blob(const D2D1_ROUNDED_RECT& clip, float cx, float cy, float rx, float ry, const int* c, float alpha) {
        D2D1_GRADIENT_STOP st[3] = {
            {0.0f, Rgb(c[0], c[1], c[2], alpha)},
            {0.55f, Rgb(c[0], c[1], c[2], alpha * 0.35f)},
            {1.0f, Rgb(c[0], c[1], c[2], 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> col;
        ComPtr<ID2D1RadialGradientBrush> br;
        if (FAILED(rt->CreateGradientStopCollection(st, 3, &col))) return;
        if (FAILED(rt->CreateRadialGradientBrush(
                D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), rx, ry), col.Get(), &br)))
            return;
        rt->FillRoundedRectangle(clip, br.Get());
    }

    ComPtr<IDWriteTextFormat> Format(float px, DWRITE_FONT_WEIGHT weight, bool display = false,
                                     DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        ComPtr<IDWriteTextFormat> fmt;
        if (FAILED(f.dw->CreateTextFormat((display ? f.display : f.text).c_str(), nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                          DWRITE_FONT_STRETCH_NORMAL, px * s, L"es-ar", &fmt)))
            return fmt;
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetTextAlignment(align);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> dots;
        if (SUCCEEDED(f.dw->CreateEllipsisTrimmingSign(fmt.Get(), &dots))) fmt->SetTrimming(&trim, dots.Get());
        return fmt;
    }

    // Texto en una caja (centrado en alto, con "..." si no entra). spacing = espacio extra entre letras (px).
    void Text(const std::wstring& t, IDWriteTextFormat* fmt, D2D1_RECT_F r, D2D1_COLOR_F c, float spacing = 0) {
        if (t.empty() || !fmt || r.right <= r.left) return;
        ComPtr<IDWriteTextLayout> lay;
        if (FAILED(f.dw->CreateTextLayout(t.c_str(), static_cast<UINT32>(t.size()), fmt, r.right - r.left, r.bottom - r.top, &lay)))
            return;
        if (spacing != 0) {
            ComPtr<IDWriteTextLayout1> lay1;
            if (SUCCEEDED(lay.As(&lay1))) lay1->SetCharacterSpacing(0, spacing * s, 0, {0, static_cast<UINT32>(t.size())});
        }
        rt->DrawTextLayout(D2D1::Point2F(r.left, r.top), lay.Get(), Solid(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    float Width(const std::wstring& t, IDWriteTextFormat* fmt, float spacing = 0) {
        if (t.empty() || !fmt) return 0;
        ComPtr<IDWriteTextLayout> lay;
        if (FAILED(f.dw->CreateTextLayout(t.c_str(), static_cast<UINT32>(t.size()), fmt, 10000, 1000, &lay))) return 0;
        if (spacing != 0) {
            ComPtr<IDWriteTextLayout1> lay1;
            if (SUCCEEDED(lay.As(&lay1))) lay1->SetCharacterSpacing(0, spacing * s, 0, {0, static_cast<UINT32>(t.size())});
        }
        DWRITE_TEXT_METRICS m{};
        lay->GetMetrics(&m);
        return m.widthIncludingTrailingWhitespace;
    }

    ID2D1StrokeStyle* Round() {
        if (!round) {
            D2D1_STROKE_STYLE_PROPERTIES p = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                          D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            f.d2d->CreateStrokeStyle(p, nullptr, 0, &round);
        }
        return round.Get();
    }

    // Flechita: dir +1 hacia la derecha, -1 hacia la izquierda.
    void Chevron(float cx, float cy, int dir, D2D1_COLOR_F c) {
        float w = 3.6f * s * dir, h = 5.2f * s;
        ID2D1SolidColorBrush* b = Solid(c);
        rt->DrawLine(D2D1::Point2F(cx - w, cy - h), D2D1::Point2F(cx + w, cy), b, 1.8f * s, Round());
        rt->DrawLine(D2D1::Point2F(cx + w, cy), D2D1::Point2F(cx - w, cy + h), b, 1.8f * s, Round());
    }

    ComPtr<ID2D1PathGeometry> Curve(D2D1_POINT_2F start, std::initializer_list<float> pts) {
        ComPtr<ID2D1PathGeometry> geo;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(f.d2d->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) return nullptr;
        sink->BeginFigure(start, D2D1_FIGURE_BEGIN_HOLLOW);
        const float* p = pts.begin();
        for (size_t i = 0; i + 6 <= pts.size(); i += 6)
            sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(p[i], p[i + 1]), D2D1::Point2F(p[i + 2], p[i + 3]),
                                                D2D1::Point2F(p[i + 4], p[i + 5])));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        sink->Close();
        return geo;
    }

    // La onda del logo (los mismos trazos que setup\logo\ownwave_logo.svg), centrada en cx, cy.
    void Wave(float cx, float cy, float width) {
        const float k = width / 746.0f;
        D2D1_MATRIX_3X2_F old;
        rt->GetTransform(&old);
        rt->SetTransform(D2D1::Matrix3x2F::Translation(-512, -358) * D2D1::Matrix3x2F::Scale(k, k) *
                         D2D1::Matrix3x2F::Translation(cx, cy) * old);
        auto main = Curve({160, 384}, {232, 384, 248, 446, 304, 446, 404, 446, 430, 268, 512, 268, 594, 268, 620, 448, 722,
                                       448, 778, 448, 794, 384, 864, 384});
        auto back1 = Curve({200, 400}, {270, 360, 330, 312, 420, 318, 520, 324, 560, 420, 660, 432, 740, 442, 790, 400, 850, 392});
        auto back2 = Curve({220, 418}, {300, 370, 360, 330, 450, 344, 540, 358, 580, 440, 670, 446, 750, 452, 800, 410, 846, 402});
        auto shine = Curve({176, 380}, {240, 382, 256, 434, 306, 434, 400, 434, 432, 280, 512, 280, 592, 280, 624, 436, 720,
                                        436, 772, 436, 792, 382, 848, 380});
        auto ribbon = Brand({150, 0}, {874, 0}, 1.0f);
        auto ribbonSoft = Brand({150, 0}, {874, 0}, 0.22f);
        if (main && ribbon) {
            rt->DrawGeometry(main.Get(), ribbonSoft.Get(), 84, Round());  // brillo detras
            if (back1) { ribbon->SetOpacity(0.5f); rt->DrawGeometry(back1.Get(), ribbon.Get(), 26, Round()); }
            if (back2) { ribbon->SetOpacity(0.28f); rt->DrawGeometry(back2.Get(), ribbon.Get(), 20, Round()); }
            ribbon->SetOpacity(1.0f);
            rt->DrawGeometry(main.Get(), ribbon.Get(), 42, Round());
        }
        if (shine) {
            D2D1_GRADIENT_STOP st[5] = {
                {0.0f, D2D1::ColorF(1, 1, 1, 0.15f)}, {0.25f, D2D1::ColorF(1, 1, 1, 0.95f)}, {0.5f, D2D1::ColorF(1, 1, 1, 1)},
                {0.8f, D2D1::ColorF(1, 1, 1, 0.9f)},  {1.0f, D2D1::ColorF(1, 1, 1, 0.1f)},
            };
            ComPtr<ID2D1GradientStopCollection> col;
            ComPtr<ID2D1LinearGradientBrush> br;
            if (SUCCEEDED(rt->CreateGradientStopCollection(st, 5, &col)) &&
                SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({150, 0}, {874, 0}), col.Get(), &br)))
                rt->DrawGeometry(shine.Get(), br.Get(), 13, Round());
        }
        rt->SetTransform(old);
    }
};

}  // namespace

Image RenderMenu(const MenuView& v, float scale) {
    Image out;
    Factories& f = F();
    if (!f.ok) return out;
    const float s = std::clamp(scale, 0.4f, 3.0f);

    // Medidas (px a 1080p * s).
    const float M = std::round(24 * s);  // margen para la sombra
    const float W = std::round(430 * s);
    const float headH = std::round(86 * s), subH = std::round(34 * s), rowH = std::round(40 * s);
    const float footH = std::round(44 * s), listPadTop = std::round(2 * s), listPadBottom = std::round(8 * s);
    const int rows = static_cast<int>(v.rows.size());
    const float H = headH + subH + listPadTop + rows * rowH + listPadBottom + footH;
    const float R = 16 * s;
    const int iw = static_cast<int>(W + 2 * M), ih = static_cast<int>(H + 2 * M);

    ComPtr<IWICBitmap> wbmp;
    if (FAILED(f.wic->CreateBitmap(iw, ih, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wbmp))) return out;
    D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(f.d2d->CreateWicBitmapRenderTarget(wbmp.Get(), rp, &rt))) return out;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    Painter p{rt.Get(), f, s};
    const D2D1_COLOR_F text = Rgb(240, 240, 248), dim = Rgb(165, 162, 190), faint = Rgb(118, 114, 142);

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));

    // Sombra suave alrededor.
    for (int i = 6; i >= 1; --i) {
        float g = i * 3.0f * s;
        D2D1_ROUNDED_RECT sh{D2D1::RectF(M - g, M - g + 5 * s, M + W + g, M + H + g + 5 * s), R + g, R + g};
        rt->FillRoundedRectangle(sh, p.Solid(D2D1::ColorF(0, 0, 0, 0.045f)));
    }

    // Fondo: base oscura con manchas de los colores del logo, como la ventana del Setup.
    D2D1_ROUNDED_RECT card{D2D1::RectF(M, M, M + W, M + H), R, R};
    rt->FillRoundedRectangle(card, p.Solid(Rgb(14, 13, 22, 0.95f)));
    p.Blob(card, M + 40 * s, M + 10 * s, 260 * s, 170 * s, kPink, 0.30f);
    p.Blob(card, M + W - 20 * s, M + 40 * s, 230 * s, 170 * s, kBlue, 0.26f);
    p.Blob(card, M + W * 0.55f, M + H + 30 * s, 300 * s, 210 * s, kViolet, 0.20f);
    p.Blob(card, M, M + H, 170 * s, 150 * s, kPurple, 0.14f);
    // Vidrio: brillo apenas arriba y borde claro.
    {
        D2D1_GRADIENT_STOP st[2] = {{0.0f, D2D1::ColorF(1, 1, 1, 0.06f)}, {1.0f, D2D1::ColorF(1, 1, 1, 0.0f)}};
        ComPtr<ID2D1GradientStopCollection> col;
        ComPtr<ID2D1LinearGradientBrush> br;
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, 2, &col)) &&
            SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, M}, {0, M + headH}), col.Get(), &br)))
            rt->FillRoundedRectangle(card, br.Get());
    }
    D2D1_ROUNDED_RECT edge{D2D1::RectF(M + 0.5f * s, M + 0.5f * s, M + W - 0.5f * s, M + H - 0.5f * s), R, R};
    rt->DrawRoundedRectangle(edge, p.Solid(D2D1::ColorF(1, 1, 1, 0.10f)), 1.0f * s);

    // Encabezado: el icono (la onda en un cuadrado redondeado) y el nombre.
    const float ic = 52 * s, icx = M + 18 * s, icy = M + (headH - ic) / 2;
    {
        D2D1_ROUNDED_RECT box{D2D1::RectF(icx, icy, icx + ic, icy + ic), 13 * s, 13 * s};
        D2D1_GRADIENT_STOP st[2] = {{0.0f, Rgb(33, 30, 50)}, {1.0f, Rgb(12, 11, 19)}};
        ComPtr<ID2D1GradientStopCollection> col;
        ComPtr<ID2D1LinearGradientBrush> br;
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, 2, &col)) &&
            SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, icy}, {0, icy + ic}), col.Get(), &br)))
            rt->FillRoundedRectangle(box, br.Get());
        rt->DrawRoundedRectangle(box, p.Solid(D2D1::ColorF(1, 1, 1, 0.12f)), 1.0f * s);
        p.Wave(icx + ic / 2, icy + ic / 2 + 1 * s, ic * 0.92f);
    }
    {
        const float tx = icx + ic + 14 * s;
        auto title = p.Format(28, DWRITE_FONT_WEIGHT_BOLD, true);
        auto tag = p.Format(10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        const float cy = M + headH / 2;
        p.Text(L"OwnWave", title.Get(), D2D1::RectF(tx, cy - 25 * s, M + W - 18 * s, cy + 9 * s), text, -0.4f);
        p.Text(L"CUSTOM RADIO", tag.Get(), D2D1::RectF(tx + 1 * s, cy + 7 * s, M + W - 18 * s, cy + 23 * s), dim, 2.2f);
    }
    // Linea con el degrade bajo el encabezado.
    {
        const float ly = M + headH - 1 * s;
        auto br = p.Brand({M + 18 * s, 0}, {M + W - 18 * s, 0}, 0.9f);
        if (br) rt->FillRoundedRectangle({D2D1::RectF(M + 18 * s, ly, M + W - 18 * s, ly + 2 * s), 1 * s, 1 * s}, br.Get());
    }

    // Donde estas, y la posicion.
    {
        const float y0 = M + headH, y1 = y0 + subH;
        auto cap = p.Format(11.5f, DWRITE_FONT_WEIGHT_BOLD);
        auto cnt = p.Format(12, DWRITE_FONT_WEIGHT_NORMAL, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
        float cw = p.Width(v.count, cnt.Get());
        p.Text(v.count, cnt.Get(), D2D1::RectF(M + W - 22 * s - cw - 4 * s, y0 + 2 * s, M + W - 22 * s, y1), faint);
        p.Text(v.caption, cap.Get(), D2D1::RectF(M + 22 * s, y0 + 2 * s, M + W - 34 * s - cw, y1), dim, 1.3f);
    }

    // Filas.
    const bool scroll = v.total > v.visible && v.visible > 0;
    const float listTop = M + headH + subH + listPadTop;
    const float rx0 = M + 10 * s, rx1 = M + W - (scroll ? 18 : 10) * s;
    auto label = p.Format(15, DWRITE_FONT_WEIGHT_NORMAL);
    auto labelSel = p.Format(15, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    auto value = p.Format(14, DWRITE_FONT_WEIGHT_NORMAL, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
    auto section = p.Format(11, DWRITE_FONT_WEIGHT_BOLD);
    auto tagFmt = p.Format(10, DWRITE_FONT_WEIGHT_BOLD, false, DWRITE_TEXT_ALIGNMENT_CENTER);
    for (int i = 0; i < rows; ++i) {
        const MenuRow& r = v.rows[static_cast<size_t>(i)];
        const float y0 = listTop + i * rowH, y1 = y0 + rowH, cy = (y0 + y1) / 2;
        if (r.kind == MenuRow::Section) {
            const float sp = 1.4f;
            float tw = p.Width(r.label, section.Get(), sp);
            p.Text(r.label, section.Get(), D2D1::RectF(rx0 + 12 * s, y0 + 8 * s, rx1 - 12 * s, y1), Rgb(240, 120, 190), sp);
            float lx = rx0 + 12 * s + tw + 10 * s;
            if (lx < rx1 - 14 * s)
                rt->FillRectangle(D2D1::RectF(lx, cy + 4 * s, rx1 - 12 * s, cy + 5 * s), p.Solid(D2D1::ColorF(1, 1, 1, 0.08f)));
            continue;
        }
        const bool sel = r.selected;
        D2D1_ROUNDED_RECT row{D2D1::RectF(rx0, y0 + 2 * s, rx1, y1 - 2 * s), 10 * s, 10 * s};
        if (sel) {
            auto glow = p.Brand({rx0, 0}, {rx1, 0}, 0.22f);
            D2D1_ROUNDED_RECT halo{D2D1::RectF(rx0 - 2 * s, y0, rx1 + 2 * s, y1), 12 * s, 12 * s};
            if (glow) rt->FillRoundedRectangle(halo, glow.Get());
            auto fill = p.Brand({rx0, 0}, {rx1, 0}, 0.92f);
            if (fill) rt->FillRoundedRectangle(row, fill.Get());
            rt->DrawRoundedRectangle(row, p.Solid(D2D1::ColorF(1, 1, 1, 0.18f)), 1.0f * s);
        }
        const D2D1_COLOR_F tc = sel ? D2D1::ColorF(1, 1, 1) : r.dim ? faint : text;
        float right = rx1 - 14 * s;

        if (r.kind == MenuRow::Toggle) {
            const float tw = 38 * s, th = 21 * s, tx = right - tw, ty = cy - th / 2, kr = 7.5f * s;
            D2D1_ROUNDED_RECT pill{D2D1::RectF(tx, ty, tx + tw, ty + th), th / 2, th / 2};
            const float kx = r.on ? tx + tw - th / 2 : tx + th / 2;
            if (r.on && !sel) {
                auto br = p.Brand({tx, 0}, {tx + tw, 0}, 1.0f);
                if (br) rt->FillRoundedRectangle(pill, br.Get());
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, cy), kr, kr), p.Solid(D2D1::ColorF(1, 1, 1)));
            } else if (r.on) {
                rt->FillRoundedRectangle(pill, p.Solid(D2D1::ColorF(1, 1, 1, 0.95f)));
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, cy), kr, kr), p.Solid(Rgb(kViolet[0], kViolet[1], kViolet[2])));
            } else {
                rt->FillRoundedRectangle(pill, p.Solid(D2D1::ColorF(1, 1, 1, sel ? 0.18f : 0.07f)));
                rt->DrawRoundedRectangle(pill, p.Solid(D2D1::ColorF(1, 1, 1, sel ? 0.5f : 0.22f)), 1.0f * s);
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, cy), kr * 0.85f, kr * 0.85f),
                                p.Solid(sel ? D2D1::ColorF(1, 1, 1) : Rgb(170, 168, 192)));
            }
            right = tx - 10 * s;
        } else if (r.kind == MenuRow::Submenu) {
            p.Chevron(right - 3 * s, cy, +1, sel ? D2D1::ColorF(1, 1, 1) : dim);
            right -= 18 * s;
        } else if (r.kind == MenuRow::Value && !r.value.empty()) {
            const float maxW = (rx1 - rx0) * 0.48f;
            float vw = std::min(maxW, p.Width(r.value, value.Get()) + 2 * s);
            if (sel) {
                p.Chevron(right - 3 * s, cy, +1, D2D1::ColorF(1, 1, 1, 0.95f));
                float ve = right - 14 * s;
                p.Text(r.value, value.Get(), D2D1::RectF(ve - vw, y0, ve, y1), D2D1::ColorF(1, 1, 1));
                p.Chevron(ve - vw - 10 * s, cy, -1, D2D1::ColorF(1, 1, 1, 0.95f));
                right = ve - vw - 22 * s;
            } else {
                p.Text(r.value, value.Get(), D2D1::RectF(right - vw, y0, right, y1), r.dim ? faint : Rgb(200, 197, 222));
                right -= vw + 12 * s;
            }
        }
        if (!r.tag.empty()) {
            float tw = p.Width(r.tag, tagFmt.Get()) + 12 * s, th = 18 * s;
            D2D1_ROUNDED_RECT pill{D2D1::RectF(right - tw, cy - th / 2, right, cy + th / 2), 5 * s, 5 * s};
            uint32_t c = r.tagRgba;
            rt->FillRoundedRectangle(pill, p.Solid(Rgb((c >> 24) & 255, (c >> 16) & 255, (c >> 8) & 255, (c & 255) / 255.0f)));
            p.Text(r.tag, tagFmt.Get(), pill.rect, D2D1::ColorF(1, 1, 1));
            right -= tw + 8 * s;
        }
        p.Text(r.label, sel ? labelSel.Get() : label.Get(), D2D1::RectF(rx0 + 14 * s, y0, right, y1), tc);
    }

    // Barra de desplazamiento.
    const float listBottom = listTop + rows * rowH;
    if (scroll && rows > 0) {
        const float x = M + W - 11 * s, w = 3 * s;
        rt->FillRoundedRectangle({D2D1::RectF(x, listTop + 4 * s, x + w, listBottom - 4 * s), w / 2, w / 2},
                                 p.Solid(D2D1::ColorF(1, 1, 1, 0.07f)));
        const float track = listBottom - listTop - 8 * s;
        const float th = std::max(track * v.visible / v.total, 18 * s);
        const float ty = listTop + 4 * s + (track - th) * v.first / std::max(1, v.total - v.visible);
        auto br = p.Brand({0, ty}, {0, ty + th}, 1.0f);
        if (br) rt->FillRoundedRectangle({D2D1::RectF(x, ty, x + w, ty + th), w / 2, w / 2}, br.Get());
    }

    // Pie: que hace la fila elegida.
    {
        const float y0 = listBottom + listPadBottom;
        rt->FillRectangle(D2D1::RectF(M + 18 * s, y0, M + W - 18 * s, y0 + 1 * s), p.Solid(D2D1::ColorF(1, 1, 1, 0.08f)));
        auto hint = p.Format(12.5f, DWRITE_FONT_WEIGHT_NORMAL);
        p.Text(v.hint, hint.Get(), D2D1::RectF(M + 22 * s, y0 + 1 * s, M + W - 22 * s, y0 + footH), dim);
    }

    if (FAILED(rt->EndDraw())) return out;
    rt.Reset();

    WICRect lr{0, 0, iw, ih};
    ComPtr<IWICBitmapLock> lock;
    if (FAILED(wbmp->Lock(&lr, WICBitmapLockRead, &lock))) return out;
    UINT stride = 0, size = 0;
    BYTE* data = nullptr;
    lock->GetStride(&stride);
    lock->GetDataPointer(&size, &data);
    if (!data) return out;
    out.w = iw;
    out.h = ih;
    out.bgra.resize(static_cast<size_t>(iw) * ih * 4);
    for (int y = 0; y < ih; ++y)
        std::memcpy(&out.bgra[static_cast<size_t>(y) * iw * 4], data + static_cast<size_t>(y) * stride,
                    static_cast<size_t>(iw) * 4);
    out.id = g_ids++;
    return out;
}

}  // namespace card
