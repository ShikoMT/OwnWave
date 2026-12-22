// Ver card_render.h.
//
// Vidrio:  translucido y esmerilado (Mica / glassmorphism): la tapa desenfocada de fondo, tinte azul,
//          brillo arriba y borde claro.
// Spotify: oscuro, con el color de la tapa que se va a negro y acento verde.
#include "card_render.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace card {
namespace {

std::atomic<uint64_t> g_ids{1ull << 40};  // aparte de otros ids de imagen

struct Factories {
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dw;
    ComPtr<IWICImagingFactory> wic;
    std::wstring family = L"Segoe UI";
    bool ok = false;

    Factories() {
        ok = SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())) &&
             SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           reinterpret_cast<IUnknown**>(dw.GetAddressOf()))) &&
             SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
        if (!ok) return;
        // Windows 11 trae Segoe UI Variable, mas moderna; si no esta, Segoe UI.
        ComPtr<IDWriteFontCollection> fonts;
        if (SUCCEEDED(dw->GetSystemFontCollection(&fonts))) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (SUCCEEDED(fonts->FindFamilyName(L"Segoe UI Variable Display", &index, &exists)) && exists)
                family = L"Segoe UI Variable Display";
        }
    }
};

Factories& F() {
    thread_local Factories f;  // D2D de un solo hilo: uno por hilo
    return f;
}

// Imagen chica premultiplicada (PBGRA).
struct Px {
    int w = 0, h = 0;
    std::vector<uint8_t> p;
};

// Recorta al centro con la proporcion pedida y achica promediando (queda nitida al tamano final).
Px Fit(const Image& img, int w, int h) {
    Px o;
    if (img.id == 0 || img.w <= 0 || img.h <= 0 || w <= 0 || h <= 0) return o;
    o.w = w;
    o.h = h;
    o.p.assign(static_cast<size_t>(w) * h * 4, 0);
    double want = static_cast<double>(w) / h, have = static_cast<double>(img.w) / img.h;
    double cw = img.w, ch = img.h;
    if (have > want) cw = img.h * want; else ch = img.w / want;
    double ox = (img.w - cw) / 2, oy = (img.h - ch) / 2;
    for (int y = 0; y < h; ++y) {
        int y0 = static_cast<int>(oy + ch * y / h), y1 = std::max(y0 + 1, static_cast<int>(oy + ch * (y + 1) / h));
        for (int x = 0; x < w; ++x) {
            int x0 = static_cast<int>(ox + cw * x / w), x1 = std::max(x0 + 1, static_cast<int>(ox + cw * (x + 1) / w));
            double s[4] = {};
            int n = 0;
            for (int yy = y0; yy < std::min(y1, img.h); ++yy)
                for (int xx = x0; xx < std::min(x1, img.w); ++xx) {
                    const uint8_t* q = &img.bgra[(static_cast<size_t>(yy) * img.w + xx) * 4];
                    double a = q[3] / 255.0;
                    s[0] += q[0] * a;
                    s[1] += q[1] * a;
                    s[2] += q[2] * a;
                    s[3] += q[3];
                    ++n;
                }
            uint8_t* d = &o.p[(static_cast<size_t>(y) * w + x) * 4];
            for (int c = 0; c < 4; ++c) d[c] = static_cast<uint8_t>(n ? std::clamp(s[c] / n, 0.0, 255.0) : 0);
        }
    }
    return o;
}

// Desenfoque de caja, 3 pasadas por eje (se parece mucho a un gaussiano).
void Blur(Px& img, int r) {
    std::vector<uint8_t> tmp(img.p.size());
    auto pass = [&](bool horiz) {
        int len = horiz ? img.w : img.h, lines = horiz ? img.h : img.w;
        for (int l = 0; l < lines; ++l)
            for (int i = 0; i < len; ++i) {
                int s[4] = {}, n = 0;
                for (int k = -r; k <= r; ++k) {
                    int j = std::clamp(i + k, 0, len - 1);
                    int x = horiz ? j : l, y = horiz ? l : j;
                    const uint8_t* q = &img.p[(static_cast<size_t>(y) * img.w + x) * 4];
                    for (int c = 0; c < 4; ++c) s[c] += q[c];
                    ++n;
                }
                int x = horiz ? i : l, y = horiz ? l : i;
                uint8_t* d = &tmp[(static_cast<size_t>(y) * img.w + x) * 4];
                for (int c = 0; c < 4; ++c) d[c] = static_cast<uint8_t>(s[c] / n);
            }
        img.p.swap(tmp);
    };
    for (int i = 0; i < 3; ++i) {
        pass(true);
        pass(false);
    }
}

D2D1_COLOR_F Rgb(int r, int g, int b, float a = 1.0f) { return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a); }

ComPtr<ID2D1Bitmap> ToBitmap(ID2D1RenderTarget* rt, const Px& px) {
    ComPtr<ID2D1Bitmap> bmp;
    if (px.w <= 0) return bmp;
    D2D1_BITMAP_PROPERTIES bp = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    rt->CreateBitmap(D2D1::SizeU(px.w, px.h), px.p.data(), px.w * 4, bp, &bmp);
    return bmp;
}

// Pinta un rectangulo redondeado con una imagen estirada para cubrirlo.
void FillWithBitmap(ID2D1RenderTarget* rt, ID2D1Bitmap* bmp, const D2D1_ROUNDED_RECT& rr, float opacity) {
    if (!bmp) return;
    ComPtr<ID2D1BitmapBrush> brush;
    if (FAILED(rt->CreateBitmapBrush(bmp, &brush))) return;
    D2D1_SIZE_F s = bmp->GetSize();
    float w = rr.rect.right - rr.rect.left, h = rr.rect.bottom - rr.rect.top;
    brush->SetTransform(D2D1::Matrix3x2F::Scale(w / s.width, h / s.height) *
                        D2D1::Matrix3x2F::Translation(rr.rect.left, rr.rect.top));
    brush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    brush->SetOpacity(opacity);
    rt->FillRoundedRectangle(rr, brush.Get());
}

ComPtr<IDWriteTextFormat> Format(DWRITE_FONT_WEIGHT weight, float size) {
    Factories& f = F();
    ComPtr<IDWriteTextFormat> tf;
    if (FAILED(f.dw->CreateTextFormat(f.family.c_str(), nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                      DWRITE_FONT_STRETCH_NORMAL, size, L"es-ar", &tf)))
        return tf;
    tf->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    tf->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    ComPtr<IDWriteInlineObject> dots;
    if (SUCCEEDED(f.dw->CreateEllipsisTrimmingSign(tf.Get(), &dots))) {
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        tf->SetTrimming(&trim, dots.Get());
    }
    return tf;
}

void Text(ID2D1RenderTarget* rt, const std::wstring& s, IDWriteTextFormat* tf, const D2D1_RECT_F& r, D2D1_COLOR_F c) {
    if (s.empty() || !tf) return;
    ComPtr<ID2D1SolidColorBrush> b;
    rt->CreateSolidColorBrush(c, &b);
    rt->DrawText(s.c_str(), static_cast<UINT32>(s.size()), tf, r, b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// Poligono relleno (para los iconos de los controles).
void Poly(ID2D1RenderTarget* rt, std::initializer_list<D2D1_POINT_2F> pts, ID2D1Brush* b) {
    ComPtr<ID2D1PathGeometry> g;
    if (FAILED(F().d2d->CreatePathGeometry(&g))) return;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(g->Open(&sink))) return;
    auto it = pts.begin();
    sink->BeginFigure(*it, D2D1_FIGURE_BEGIN_FILLED);
    for (++it; it != pts.end(); ++it) sink->AddLine(*it);
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    rt->FillGeometry(g.Get(), b);
}

// Fila de controles centrada en (cx, cy): aleatorio, anterior, play/pausa, siguiente, repetir.
void Controls(ID2D1RenderTarget* rt, const Content& c, float cx, float cy, float s, bool glass, D2D1_COLOR_F accent) {
    ComPtr<ID2D1SolidColorBrush> on, off, white, dark;
    rt->CreateSolidColorBrush(accent, &on);
    rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.45f), &off);
    rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.95f), &white);
    rt->CreateSolidColorBrush(D2D1::ColorF(0.07f, 0.07f, 0.07f, 1), &dark);
    ComPtr<ID2D1StrokeStyle> round;
    F().d2d->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                          D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                               nullptr, 0, &round);
    auto P = [&](float x, float y) { return D2D1::Point2F(x, y); };
    const float gap = 50 * s, sw = 2 * s;

    // Punto debajo de un control prendido (como en Spotify).
    auto dot = [&](float x, ID2D1Brush* b) { rt->FillEllipse(D2D1::Ellipse(P(x, cy + 13 * s), 1.8f * s, 1.8f * s), b); };

    // Aleatorio: dos lineas cruzadas con flecha.
    {
        float x = cx - 2 * gap;
        ID2D1Brush* b = c.shuffle ? on.Get() : off.Get();
        rt->DrawLine(P(x - 9 * s, cy - 6 * s), P(x + 6 * s, cy + 6 * s), b, sw, round.Get());
        rt->DrawLine(P(x - 9 * s, cy + 6 * s), P(x + 6 * s, cy - 6 * s), b, sw, round.Get());
        Poly(rt, {P(x + 10 * s, cy - 6 * s), P(x + 4 * s, cy - 10 * s), P(x + 4 * s, cy - 2 * s)}, b);
        Poly(rt, {P(x + 10 * s, cy + 6 * s), P(x + 4 * s, cy + 2 * s), P(x + 4 * s, cy + 10 * s)}, b);
        if (c.shuffle) dot(x, on.Get());
    }
    // Anterior / siguiente: triangulo y barra.
    for (int dir : {-1, 1}) {
        float x = cx + dir * gap, d = static_cast<float>(dir);
        Poly(rt, {P(x - d * 6 * s, cy - 8 * s), P(x + d * 6 * s, cy), P(x - d * 6 * s, cy + 8 * s)}, white.Get());
        float bx = x + d * 7 * s;
        rt->FillRectangle(D2D1::RectF(std::min(bx, bx + d * 2.5f * s), cy - 8 * s, std::max(bx, bx + d * 2.5f * s), cy + 8 * s),
                          white.Get());
    }
    // Play / pausa: circulo lleno con el icono oscuro.
    {
        float r = 15 * s;
        rt->FillEllipse(D2D1::Ellipse(P(cx, cy), r, r), glass ? white.Get() : white.Get());
        if (c.playing) {  // se esta escuchando: boton de pausa
            rt->FillRoundedRectangle({D2D1::RectF(cx - 6 * s, cy - 7 * s, cx - 2 * s, cy + 7 * s), 1 * s, 1 * s}, dark.Get());
            rt->FillRoundedRectangle({D2D1::RectF(cx + 2 * s, cy - 7 * s, cx + 6 * s, cy + 7 * s), 1 * s, 1 * s}, dark.Get());
        } else {
            Poly(rt, {P(cx - 4.5f * s, cy - 8 * s), P(cx + 8 * s, cy), P(cx - 4.5f * s, cy + 8 * s)}, dark.Get());
        }
    }
    // Repetir: rectangulo redondeado con flecha; "1" si repite el tema.
    {
        float x = cx + 2 * gap;
        ID2D1Brush* b = c.repeat ? on.Get() : off.Get();
        rt->DrawRoundedRectangle({D2D1::RectF(x - 9 * s, cy - 6 * s, x + 9 * s, cy + 6 * s), 4 * s, 4 * s}, b, sw, round.Get());
        Poly(rt, {P(x + 2 * s, cy - 10.5f * s), P(x + 7 * s, cy - 6 * s), P(x + 2 * s, cy - 1.5f * s)}, b);
        if (c.repeat == 2) {
            auto tf = Format(DWRITE_FONT_WEIGHT_BOLD, 8.5f * s);
            if (tf) {
                tf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                std::wstring one = L"1";
                rt->DrawText(one.c_str(), 1, tf.Get(), D2D1::RectF(x - 6 * s, cy - 6 * s, x + 6 * s, cy + 6 * s), b);
            }
        }
        if (c.repeat) dot(x, on.Get());
    }
}

}  // namespace


Image Render(const Content& c, Style style, float scale) {
    Image out;
    Factories& f = F();
    if (!f.ok) return out;
    const float s = std::clamp(scale, 0.4f, 3.0f);
    const bool glass = style == kGlass;
    const bool hasCover = c.cover.id != 0;
    const bool hasBar = c.progress >= 0;

    // Medidas (px a 1080p * s).
    const float M = std::round(20 * s);        // margen para la sombra
    const float W = std::round(440 * s), Hb = std::round(hasBar ? 128 * s : 112 * s);
    const float H = c.controls ? Hb + std::round(38 * s) : Hb;  // con controles, una fila mas abajo
    const float R = (glass ? 20 : 12) * s;     // esquinas de la tarjeta
    const float pad = 16 * s;
    const float cov = Hb - 2 * pad;            // tapa cuadrada
    const int iw = static_cast<int>(W + 2 * M), ih = static_cast<int>(H + 2 * M);

    ComPtr<IWICBitmap> wbmp;
    if (FAILED(f.wic->CreateBitmap(iw, ih, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wbmp))) return out;
    D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(f.d2d->CreateWicBitmapRenderTarget(wbmp.Get(), rp, &rt))) return out;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    // Color promedio de la tapa, llevado a un brillo parejo (ni negro ni chillon). RGB.
    Px tiny = Fit(c.cover, 24, 24);
    int avg[3] = {60, 110, 170};
    if (tiny.w) {
        double sum[3] = {}, alpha = 0;
        for (size_t i = 0; i < tiny.p.size(); i += 4) {
            for (int k = 0; k < 3; ++k) sum[k] += tiny.p[i + k];
            alpha += tiny.p[i + 3] / 255.0;
        }
        if (alpha > 1) {
            double r = sum[2] / alpha, g = sum[1] / alpha, b = sum[0] / alpha;
            double k = 150.0 / std::max({r, g, b, 1.0});
            avg[0] = static_cast<int>(std::min(255.0, r * k));
            avg[1] = static_cast<int>(std::min(255.0, g * k));
            avg[2] = static_cast<int>(std::min(255.0, b * k));
        }
    }

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    D2D1_ROUNDED_RECT card{D2D1::RectF(M, M, M + W, M + H), R, R};
    ComPtr<ID2D1SolidColorBrush> brush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), &brush);
    auto fill = [&](const D2D1_ROUNDED_RECT& r, D2D1_COLOR_F col) {
        brush->SetColor(col);
        rt->FillRoundedRectangle(r, brush.Get());
    };
    auto gradient = [&](D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_COLOR_F ca, D2D1_COLOR_F cb) {
        ComPtr<ID2D1LinearGradientBrush> g;
        D2D1_GRADIENT_STOP gs[2] = {{0.0f, ca}, {1.0f, cb}};
        ComPtr<ID2D1GradientStopCollection> col;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &col)))
            rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a, b), col.Get(), &g);
        return g;
    };

    // Sombra suave: capas que se agrandan y se apagan.
    for (int i = 10; i >= 1; --i) {
        float e = M * i / 10.0f * 0.85f;
        fill({D2D1::RectF(M - e, M - e + 5 * s, M + W + e, M + H + e + 5 * s), R + e, R + e},
             D2D1::ColorF(0, 0, 0, glass ? 0.035f : 0.045f));
    }

    // Fondo.
    if (glass) {
        // Vidrio: tinte con el color de la tapa (o azul), la tapa muy desenfocada y un velo claro.
        fill(card, Rgb(avg[0] / 3 + 20, avg[1] / 3 + 40, avg[2] / 3 + 70, 0.42f));
        if (hasCover) {
            Px frost = Fit(c.cover, 44, 13);
            Blur(frost, 3);
            auto bmp = ToBitmap(rt.Get(), frost);
            FillWithBitmap(rt.Get(), bmp.Get(), card, 0.30f);
        }
        if (auto g = gradient(D2D1::Point2F(M, M), D2D1::Point2F(M + W * 0.7f, M + H),
                              D2D1::ColorF(1, 1, 1, 0.20f), D2D1::ColorF(1, 1, 1, 0.04f)))
            rt->FillRoundedRectangle(card, g.Get());
        // Brillo de arriba.
        if (auto g = gradient(D2D1::Point2F(0, M), D2D1::Point2F(0, M + H * 0.5f),
                              D2D1::ColorF(1, 1, 1, 0.10f), D2D1::ColorF(1, 1, 1, 0.0f)))
            rt->FillRoundedRectangle(card, g.Get());
    } else {
        if (auto g = gradient(D2D1::Point2F(M, M), D2D1::Point2F(M + W * 0.85f, M + H),
                              Rgb(avg[0] * 2 / 3, avg[1] * 2 / 3, avg[2] * 2 / 3, 0.97f), Rgb(18, 18, 18, 0.97f)))
            rt->FillRoundedRectangle(card, g.Get());
    }

    // Borde: en vidrio, claro arriba y mas tenue abajo.
    {
        D2D1_ROUNDED_RECT e = card;
        float hw = std::max(1.0f, s) / 2;
        e.rect.left += hw; e.rect.top += hw; e.rect.right -= hw; e.rect.bottom -= hw;
        if (glass) {
            if (auto g = gradient(D2D1::Point2F(0, M), D2D1::Point2F(0, M + H), D2D1::ColorF(1, 1, 1, 0.55f),
                                  D2D1::ColorF(1, 1, 1, 0.18f)))
                rt->DrawRoundedRectangle(e, g.Get(), std::max(1.0f, s));
        } else {
            brush->SetColor(D2D1::ColorF(1, 1, 1, 0.07f));
            rt->DrawRoundedRectangle(e, brush.Get(), std::max(1.0f, s));
        }
    }

    // Tapa.
    float tx = M + pad + 4 * s;
    if (hasCover) {
        float cr = (glass ? 12 : 6) * s;
        D2D1_ROUNDED_RECT r{D2D1::RectF(M + pad, M + pad, M + pad + cov, M + pad + cov), cr, cr};
        D2D1_ROUNDED_RECT sr = r;
        sr.rect.top += 2 * s; sr.rect.bottom += 4 * s;
        fill(sr, D2D1::ColorF(0, 0, 0, 0.30f));
        Px fitted = Fit(c.cover, static_cast<int>(cov), static_cast<int>(cov));
        auto bmp = ToBitmap(rt.Get(), fitted);
        FillWithBitmap(rt.Get(), bmp.Get(), r, 1.0f);
        if (glass) {  // borde de vidrio tambien en la tapa
            brush->SetColor(D2D1::ColorF(1, 1, 1, 0.28f));
            rt->DrawRoundedRectangle(r, brush.Get(), std::max(1.0f, s));
        }
        tx = M + pad + cov + 16 * s;
    }

    const D2D1_COLOR_F accent = glass ? D2D1::ColorF(1, 1, 1, 0.95f) : Rgb(30, 215, 96);
    const float right = M + W - pad;

    // Barritas de ecualizador arriba a la derecha.
    {
        const float bw = 3 * s, gap = 2.5f * s, base = M + pad + 13 * s;
        const float hs[4] = {7, 13, 9, 5};
        float bx = right - 4 * bw - 3 * gap;
        for (int i = 0; i < 4; ++i) {
            float h = hs[i] * s;
            fill({D2D1::RectF(bx, base - h, bx + bw, base), bw / 2, bw / 2}, glass ? D2D1::ColorF(1, 1, 1, 0.8f) : accent);
            bx += bw + gap;
        }
    }

    // Textos.
    auto kf = Format(DWRITE_FONT_WEIGHT_SEMI_BOLD, 10.5f * s);
    auto tf = Format(DWRITE_FONT_WEIGHT_BOLD, 19.5f * s);
    auto sf = Format(DWRITE_FONT_WEIGHT_NORMAL, 14 * s);
    const float top = M + pad;
    Text(rt.Get(), c.kicker, kf.Get(), D2D1::RectF(tx, top - 1 * s, right - 30 * s, top + 15 * s),
         glass ? D2D1::ColorF(1, 1, 1, 0.70f) : accent);
    Text(rt.Get(), c.title, tf.Get(), D2D1::RectF(tx, top + 16 * s, right, top + 45 * s), D2D1::ColorF(1, 1, 1, 1));
    Text(rt.Get(), c.subtitle, sf.Get(), D2D1::RectF(tx, top + 45 * s, right, top + 66 * s),
         glass ? D2D1::ColorF(1, 1, 1, 0.75f) : Rgb(179, 179, 179));

    // Barra de progreso y tiempo.
    if (hasBar) {
        const float by = M + Hb - pad - 6 * s, bh = 4 * s;
        auto tmf = Format(DWRITE_FONT_WEIGHT_NORMAL, 11 * s);
        float timeW = c.time.empty() ? 0 : 74 * s;
        float bx0 = tx, bx1 = right - timeW;
        float p = std::clamp(c.progress, 0.0f, 1.0f);
        fill({D2D1::RectF(bx0, by - bh / 2, bx1, by + bh / 2), bh / 2, bh / 2}, D2D1::ColorF(1, 1, 1, glass ? 0.25f : 0.20f));
        float px = bx0 + (bx1 - bx0) * p;
        if (p > 0) fill({D2D1::RectF(bx0, by - bh / 2, px, by + bh / 2), bh / 2, bh / 2}, accent);
        float kr = 5 * s;  // perilla
        brush->SetColor(D2D1::ColorF(1, 1, 1, 1));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, by), kr, kr), brush.Get());
        if (tmf && !c.time.empty()) {
            tmf->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            Text(rt.Get(), c.time, tmf.Get(), D2D1::RectF(bx1, by - 9 * s, right, by + 9 * s),
                 D2D1::ColorF(1, 1, 1, glass ? 0.75f : 0.6f));
        }
    }

    // Controles del reproductor fijo, centrados abajo.
    if (c.controls) Controls(rt.Get(), c, M + W / 2, M + Hb + 12 * s, s, glass, accent);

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

namespace {

// Icono de un aviso, centrado en (cx, cy).
void NoticeGlyph(ID2D1RenderTarget* rt, int icon, int value, float cx, float cy, float s, ID2D1Brush* b) {
    auto P = [&](float x, float y) { return D2D1::Point2F(cx + x * s, cy + y * s); };
    ComPtr<ID2D1StrokeStyle> round;
    F().d2d->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                          D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                               nullptr, 0, &round);
    const float sw = 1.8f * s;
    switch (icon) {
    case kVolume: {
        Poly(rt, {P(-9, -3), P(-5.5f, -3), P(-1, -7), P(-1, 7), P(-5.5f, 3), P(-9, 3)}, b);
        auto wave = [&](float r) {
            ComPtr<ID2D1PathGeometry> g;
            ComPtr<ID2D1GeometrySink> k;
            if (FAILED(F().d2d->CreatePathGeometry(&g)) || FAILED(g->Open(&k))) return;
            k->BeginFigure(P(1.5f + r * 0.35f, -r * 0.8f), D2D1_FIGURE_BEGIN_HOLLOW);
            k->AddArc(D2D1::ArcSegment(P(1.5f + r * 0.35f, r * 0.8f), D2D1::SizeF(r * s, r * s), 0,
                                       D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            k->EndFigure(D2D1_FIGURE_END_OPEN);
            k->Close();
            rt->DrawGeometry(g.Get(), b, sw, round.Get());
        };
        if (value == 0) {
            rt->DrawLine(P(3, -3.5f), P(9, 3.5f), b, sw, round.Get());
            rt->DrawLine(P(3, 3.5f), P(9, -3.5f), b, sw, round.Get());
        } else {
            wave(4);
            if (value > 50) wave(8);
        }
        break;
    }
    case kShuffle:
        rt->DrawLine(P(-8, -5), P(5, 5), b, sw, round.Get());
        rt->DrawLine(P(-8, 5), P(5, -5), b, sw, round.Get());
        Poly(rt, {P(9, -5), P(3.5f, -8.5f), P(3.5f, -1.5f)}, b);
        Poly(rt, {P(9, 5), P(3.5f, 1.5f), P(3.5f, 8.5f)}, b);
        break;
    case kRepeat:
    case kRepeatOne: {
        const auto a = P(-8, -5), c = P(8, 5);
        rt->DrawRoundedRectangle({D2D1::RectF(a.x, a.y, c.x, c.y), 4 * s, 4 * s}, b, sw, round.Get());
        Poly(rt, {P(1.5f, -9), P(6.5f, -5), P(1.5f, -1)}, b);
        if (icon == kRepeatOne) rt->FillEllipse(D2D1::Ellipse(P(0, 1.5f), 2 * s, 2 * s), b);
        break;
    }
    case kPlay: Poly(rt, {P(-5, -8), P(8, 0), P(-5, 8)}, b); break;
    case kPause:
        for (float x : {-6.0f, 2.0f}) {
            const auto a = P(x, -7), c = P(x + 4, 7);
            rt->FillRoundedRectangle({D2D1::RectF(a.x, a.y, c.x, c.y), s, s}, b);
        }
        break;
    default: {  // las barritas de OwnWave
        const float hs[4] = {8, 15, 11, 6};
        for (int i = 0; i < 4; ++i) {
            const auto a = P(-9.0f + 5 * i, 7.5f - hs[i]), c = P(-6.0f + 5 * i, 7.5f);
            rt->FillRoundedRectangle({D2D1::RectF(a.x, a.y, c.x, c.y), 1.5f * s, 1.5f * s}, b);
        }
    }
    }
}

}  // namespace

Image RenderNotice(const Notice& n, Style style, float scale) {
    Image out;
    Factories& f = F();
    if (!f.ok) return out;
    const float s = std::clamp(scale, 0.4f, 3.0f);
    const bool glass = style == kGlass, bar = n.value >= 0;
    // Mismo ancho, margen y esquinas que la tarjeta, para que queden alineados.
    const float M = std::round(20 * s), W = std::round(440 * s), pad = 14 * s, R = (glass ? 20 : 12) * s;
    const float ir = 18 * s;
    const float tx = M + pad + 2 * ir + 14 * s, right = M + W - pad - 4 * s;

    auto tf = Format(DWRITE_FONT_WEIGHT_SEMI_BOLD, 15.5f * s);
    if (!tf) return out;
    float textH = 0;
    if (!bar) {
        tf->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        ComPtr<IDWriteTextLayout> tl;
        DWRITE_TEXT_METRICS tm{};
        if (SUCCEEDED(f.dw->CreateTextLayout(n.text.c_str(), static_cast<UINT32>(n.text.size()), tf.Get(), right - tx, 1000, &tl)))
            tl->GetMetrics(&tm);
        textH = tm.height;
    }
    const float H = std::round(std::max(2 * ir + 2 * pad, textH + 2 * pad));
    const int iw = static_cast<int>(W + 2 * M), ih = static_cast<int>(H + 2 * M);

    ComPtr<IWICBitmap> wbmp;
    if (FAILED(f.wic->CreateBitmap(iw, ih, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wbmp))) return out;
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(f.d2d->CreateWicBitmapRenderTarget(
            wbmp.Get(), D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                     D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            &rt)))
        return out;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    int avg[3] = {60, 110, 170};
    if (Px one = Fit(n.cover, 1, 1); one.w && one.p[3] > 40) {
        const double k = 150.0 / std::max({static_cast<double>(one.p[0]), static_cast<double>(one.p[1]), static_cast<double>(one.p[2]), 1.0});
        for (int i = 0; i < 3; ++i) avg[i] = static_cast<int>(std::min(255.0, one.p[2 - i] * k));
    }

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    ComPtr<ID2D1SolidColorBrush> brush;
    rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), &brush);
    auto fill = [&](const D2D1_ROUNDED_RECT& r, D2D1_COLOR_F col) {
        brush->SetColor(col);
        rt->FillRoundedRectangle(r, brush.Get());
    };
    auto gradient = [&](D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_COLOR_F ca, D2D1_COLOR_F cb) {
        ComPtr<ID2D1LinearGradientBrush> g;
        D2D1_GRADIENT_STOP gs[2] = {{0.0f, ca}, {1.0f, cb}};
        ComPtr<ID2D1GradientStopCollection> col;
        if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &col)))
            rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a, b), col.Get(), &g);
        return g;
    };
    const D2D1_ROUNDED_RECT box{D2D1::RectF(M, M, M + W, M + H), R, R};
    for (int i = 10; i >= 1; --i) {
        const float e = M * i / 10.0f * 0.85f;
        fill({D2D1::RectF(M - e, M - e + 4 * s, M + W + e, M + H + e + 4 * s), R + e, R + e},
             D2D1::ColorF(0, 0, 0, glass ? 0.035f : 0.045f));
    }
    if (glass) {
        fill(box, Rgb(avg[0] / 3 + 20, avg[1] / 3 + 40, avg[2] / 3 + 70, 0.55f));
        if (auto g = gradient(D2D1::Point2F(M, M), D2D1::Point2F(M + W * 0.7f, M + H), D2D1::ColorF(1, 1, 1, 0.20f), D2D1::ColorF(1, 1, 1, 0.05f)))
            rt->FillRoundedRectangle(box, g.Get());
    } else if (auto g = gradient(D2D1::Point2F(M, M), D2D1::Point2F(M + W * 0.85f, M + H),
                                 Rgb(avg[0] / 2, avg[1] / 2, avg[2] / 2, 0.97f), Rgb(18, 18, 18, 0.97f))) {
        rt->FillRoundedRectangle(box, g.Get());
    }
    {
        const float hw = std::max(1.0f, s) / 2;
        const D2D1_ROUNDED_RECT e{D2D1::RectF(M + hw, M + hw, M + W - hw, M + H - hw), R, R};
        if (auto g = gradient(D2D1::Point2F(0, M), D2D1::Point2F(0, M + H), D2D1::ColorF(1, 1, 1, glass ? 0.55f : 0.09f),
                              D2D1::ColorF(1, 1, 1, glass ? 0.18f : 0.05f)))
            rt->DrawRoundedRectangle(e, g.Get(), std::max(1.0f, s));
    }

    const D2D1_COLOR_F accent = glass ? D2D1::ColorF(1, 1, 1, 0.95f) : Rgb(30, 215, 96);
    const float cx = M + pad + ir, cy = M + H / 2;
    brush->SetColor(D2D1::ColorF(1, 1, 1, glass ? 0.16f : 0.09f));
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), ir, ir), brush.Get());
    brush->SetColor(n.off ? D2D1::ColorF(1, 1, 1, 0.40f) : accent);
    NoticeGlyph(rt.Get(), n.icon, n.value, cx, cy, s, brush.Get());

    if (bar) {
        auto num = Format(DWRITE_FONT_WEIGHT_BOLD, 17 * s);
        if (num) num->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        Text(rt.Get(), n.text, tf.Get(), D2D1::RectF(tx, cy - 20 * s, right - 50 * s, cy + 1 * s), D2D1::ColorF(1, 1, 1, 0.92f));
        Text(rt.Get(), std::to_wstring(n.value), num.Get(), D2D1::RectF(right - 50 * s, cy - 20 * s, right, cy + 1 * s), D2D1::ColorF(1, 1, 1, 1));
        const float by = cy + 11 * s, bh = 5 * s, px = tx + (right - tx) * std::clamp(n.value, 0, 100) / 100.0f;
        fill({D2D1::RectF(tx, by - bh / 2, right, by + bh / 2), bh / 2, bh / 2}, D2D1::ColorF(1, 1, 1, glass ? 0.25f : 0.20f));
        if (n.value > 0) fill({D2D1::RectF(tx, by - bh / 2, px, by + bh / 2), bh / 2, bh / 2}, accent);
        // Marca del medio: el nivel de las radios del juego.
        const float mid = (tx + right) / 2;
        fill({D2D1::RectF(mid - s, by - 7 * s, mid + s, by + 7 * s), s, s}, D2D1::ColorF(1, 1, 1, 0.55f));
        brush->SetColor(D2D1::ColorF(1, 1, 1, 1));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(px, by), 5.5f * s, 5.5f * s), brush.Get());
    } else {
        Text(rt.Get(), n.text, tf.Get(), D2D1::RectF(tx, M, right, M + H), D2D1::ColorF(1, 1, 1, 0.96f));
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
        std::memcpy(&out.bgra[static_cast<size_t>(y) * iw * 4], data + static_cast<size_t>(y) * stride, static_cast<size_t>(iw) * 4);
    out.id = g_ids++;
    return out;
}

}  // namespace card
