// Dibuja la imagen de las teclas del pad numerico con el estilo de OwnWave Setup (es / en).
// Uso: numpad_render <salida.png> [en]
// Reusa el pintor del menu (fondo con manchas, degrade del logo, la onda).
#include "../menu_render.cpp"

#include <cstdio>

using namespace card;

namespace {

struct Key {
    int col, row, w, h;   // en celdas
    const wchar_t* big;   // numero o simbolo
    const wchar_t* es;    // que hace
    const wchar_t* en;
    int look;             // 0 normal, 1 destacada (degrade), 2 apagada, 3 Bloq Num
};

const Key kKeys[] = {
    {0, 0, 1, 1, L"Bloq Num", L"prendelo", L"turn on", 3},
    {1, 0, 1, 1, L"/", L"menú", L"menu", 1},
    {2, 0, 1, 1, L"*", L"", L"", 2},
    {3, 0, 1, 1, L"\x2212", L"bajar vol.", L"vol. down", 0},
    {0, 1, 1, 1, L"7", L"repetir", L"repeat", 0},
    {1, 1, 1, 1, L"8", L"reproductor", L"player", 0},
    {2, 1, 1, 1, L"9", L"aleatorio", L"shuffle", 0},
    {3, 1, 1, 2, L"+", L"subir vol.", L"vol. up", 0},
    {0, 2, 1, 1, L"4", L"radio anterior", L"prev. radio", 0},
    {1, 2, 1, 1, L"5", L"play / pausa", L"play / pause", 0},
    {2, 2, 1, 1, L"6", L"radio siguiente", L"next radio", 0},
    {0, 3, 1, 1, L"1", L"tema anterior", L"prev. song", 0},
    {1, 3, 1, 1, L"2", L"", L"", 2},
    {2, 3, 1, 1, L"3", L"tema siguiente", L"next song", 0},
    {3, 3, 1, 2, L"Enter", L"", L"", 2},
    {0, 4, 2, 1, L"0", L"prender / apagar", L"on / off", 1},
    {2, 4, 1, 1, L".", L"", L"", 2},
};

struct Line {
    const wchar_t* key;
    const wchar_t* es;
    const wchar_t* en;
};

const Line kLines[] = {
    {L"Num /", L"Abre el menú del mod (radios, opciones, teclas)", L"Opens the mod menu (radios, options, keys)"},
    {L"Num 0", L"Prende o apaga la radio del mod", L"Turns the mod radio on or off"},
    {L"Num 4 / 6", L"Radio anterior / siguiente", L"Previous / next radio"},
    {L"Num 1 / 3", L"Tema anterior / siguiente", L"Previous / next song"},
    {L"Num 5", L"Play / pausa", L"Play / pause"},
    {L"Num \x2212 / +", L"Bajar / subir volumen", L"Volume down / up"},
    {L"Num 7", L"Repetir (lista o tema)", L"Repeat (list or song)"},
    {L"Num 9", L"Aleatorio sí / no", L"Shuffle on / off"},
    {L"Num 8", L"Deja el reproductor fijo en pantalla", L"Pins the player on screen"},
};

void Glass(Painter& p, D2D1_RECT_F r, float rad) {
    D2D1_ROUNDED_RECT rr{r, rad, rad};
    p.rt->FillRoundedRectangle(rr, p.Solid(Rgb(27, 24, 40, 0.62f)));
    D2D1_GRADIENT_STOP st[2] = {{0.0f, D2D1::ColorF(1, 1, 1, 0.05f)}, {1.0f, D2D1::ColorF(1, 1, 1, 0.0f)}};
    ComPtr<ID2D1GradientStopCollection> col;
    ComPtr<ID2D1LinearGradientBrush> br;
    if (SUCCEEDED(p.rt->CreateGradientStopCollection(st, 2, &col)) &&
        SUCCEEDED(p.rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, r.top}, {0, r.top + 160}), col.Get(), &br)))
        p.rt->FillRoundedRectangle(rr, br.Get());
    p.rt->DrawRoundedRectangle(rr, p.Solid(D2D1::ColorF(1, 1, 1, 0.10f)), 1.2f);
}

bool SavePng(IWICImagingFactory* wic, IWICBitmap* bmp, const std::wstring& path) {
    ComPtr<IWICStream> st;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> fr;
    if (FAILED(wic->CreateStream(&st)) || FAILED(st->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) || FAILED(enc->Initialize(st.Get(), WICBitmapEncoderNoCache)))
        return false;
    if (FAILED(enc->CreateNewFrame(&fr, nullptr)) || FAILED(fr->Initialize(nullptr))) return false;
    UINT w, h;
    bmp->GetSize(&w, &h);
    fr->SetSize(w, h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppPBGRA;
    fr->SetPixelFormat(&fmt);
    if (FAILED(fr->WriteSource(bmp, nullptr))) return false;
    return SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 1;
    const bool en = argc > 2 && std::wstring(argv[2]) == L"en";
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Factories& f = F();
    if (!f.ok) return 2;
    const int W = 1800, H = 1100;
    ComPtr<IWICBitmap> bmp;
    if (FAILED(f.wic->CreateBitmap(W, H, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp))) return 3;
    D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(f.d2d->CreateWicBitmapRenderTarget(bmp.Get(), rp, &rt))) return 4;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    Painter p{rt.Get(), f, 1.0f};
    const D2D1_COLOR_F text = Rgb(240, 240, 248), dim = Rgb(165, 162, 190), faint = Rgb(105, 102, 128);
    auto T = [en](const wchar_t* es, const wchar_t* e) { return std::wstring(en ? e : es); };

    rt->BeginDraw();
    // Fondo estilo Mica: base oscura con manchas de los colores del logo.
    D2D1_ROUNDED_RECT all{D2D1::RectF(0, 0, (float)W, (float)H), 0, 0};
    rt->FillRoundedRectangle(all, p.Solid(Rgb(14, 13, 22)));
    p.Blob(all, 160, 40, 820, 560, kPink, 0.34f);
    p.Blob(all, 1700, 140, 760, 560, kBlue, 0.32f);
    p.Blob(all, 1050, 1180, 980, 560, kViolet, 0.26f);
    p.Blob(all, 0, 1100, 560, 460, kPurple, 0.20f);

    // Encabezado: el icono con la onda, el nombre y para que es la imagen.
    {
        const float ic = 92, x = 90, y = 52;
        D2D1_ROUNDED_RECT box{D2D1::RectF(x, y, x + ic, y + ic), 22, 22};
        D2D1_GRADIENT_STOP st[2] = {{0.0f, Rgb(33, 30, 50)}, {1.0f, Rgb(12, 11, 19)}};
        ComPtr<ID2D1GradientStopCollection> col;
        ComPtr<ID2D1LinearGradientBrush> br;
        if (SUCCEEDED(rt->CreateGradientStopCollection(st, 2, &col)) &&
            SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, y}, {0, y + ic}), col.Get(), &br)))
            rt->FillRoundedRectangle(box, br.Get());
        rt->DrawRoundedRectangle(box, p.Solid(D2D1::ColorF(1, 1, 1, 0.14f)), 1.5f);
        p.Wave(x + ic / 2, y + ic / 2 + 2, ic * 0.92f);
        auto title = p.Format(54, DWRITE_FONT_WEIGHT_BOLD, true);
        auto sub = p.Format(17, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        auto what = p.Format(22, DWRITE_FONT_WEIGHT_NORMAL, false, DWRITE_TEXT_ALIGNMENT_TRAILING);
        const float tx = x + ic + 26;
        p.Text(L"OwnWave", title.Get(), D2D1::RectF(tx, y - 8, 900, y + 62), text, -0.8f);
        float sw = p.Width(L"CUSTOM RADIO FOR GTA VI", sub.Get(), 3.0f);
        p.Text(L"CUSTOM RADIO FOR GTA VI", sub.Get(), D2D1::RectF(tx + 2, y + 60, tx + 2 + sw + 10, y + 90), dim, 3.0f);
        p.Text(T(L"Teclas del pad numérico  ·  con Bloq Num prendido", L"Numpad keys  ·  with Num Lock on"), what.Get(),
               D2D1::RectF(1000, y + 20, 1710, y + 74), text);
        // alineado a la derecha
    }
    {
        auto br = p.Brand({90, 0}, {1710, 0}, 0.95f);
        if (br) rt->FillRoundedRectangle({D2D1::RectF(90, 176, 1710, 179), 1.5f, 1.5f}, br.Get());
    }

    // Teclado.
    const D2D1_RECT_F left = D2D1::RectF(90, 214, 776, 1046);
    Glass(p, left, 26);
    {
        const float cell = 150, gap = 14, ox = left.left + (left.right - left.left - (4 * cell + 3 * gap)) / 2,
                    oy = left.top + (left.bottom - left.top - (5 * cell + 4 * gap)) / 2;
        auto big = p.Format(44, DWRITE_FONT_WEIGHT_SEMI_BOLD, true, DWRITE_TEXT_ALIGNMENT_CENTER);
        auto word = p.Format(22, DWRITE_FONT_WEIGHT_SEMI_BOLD, true, DWRITE_TEXT_ALIGNMENT_CENTER);
        auto lab = p.Format(17, DWRITE_FONT_WEIGHT_NORMAL, false, DWRITE_TEXT_ALIGNMENT_CENTER);
        for (const Key& k : kKeys) {
            D2D1_RECT_F r = D2D1::RectF(ox + k.col * (cell + gap), oy + k.row * (cell + gap),
                                        ox + k.col * (cell + gap) + k.w * cell + (k.w - 1) * gap,
                                        oy + k.row * (cell + gap) + k.h * cell + (k.h - 1) * gap);
            D2D1_ROUNDED_RECT rr{r, 18, 18};
            const bool off = k.look == 2;
            const std::wstring what = en ? k.en : k.es;
            if (k.look == 1) {
                auto glow = p.Brand({r.left, 0}, {r.right, 0}, 0.25f);
                D2D1_ROUNDED_RECT halo{D2D1::RectF(r.left - 4, r.top - 4, r.right + 4, r.bottom + 4), 22, 22};
                if (glow) rt->FillRoundedRectangle(halo, glow.Get());
                auto fill = p.Brand({r.left, r.top}, {r.right, r.bottom}, 0.92f);
                if (fill) rt->FillRoundedRectangle(rr, fill.Get());
                rt->DrawRoundedRectangle(rr, p.Solid(D2D1::ColorF(1, 1, 1, 0.25f)), 1.2f);
            } else if (off) {
                rt->FillRoundedRectangle(rr, p.Solid(D2D1::ColorF(1, 1, 1, 0.025f)));
                rt->DrawRoundedRectangle(rr, p.Solid(D2D1::ColorF(1, 1, 1, 0.06f)), 1.0f);
            } else {
                rt->FillRoundedRectangle(rr, p.Solid(Rgb(34, 31, 50, 0.92f)));
                D2D1_GRADIENT_STOP st[2] = {{0.0f, D2D1::ColorF(1, 1, 1, 0.07f)}, {1.0f, D2D1::ColorF(1, 1, 1, 0.0f)}};
                ComPtr<ID2D1GradientStopCollection> col;
                ComPtr<ID2D1LinearGradientBrush> br;
                if (SUCCEEDED(rt->CreateGradientStopCollection(st, 2, &col)) &&
                    SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, r.top}, {0, r.top + 70}), col.Get(), &br)))
                    rt->FillRoundedRectangle(rr, br.Get());
                if (k.look == 3) {
                    rt->DrawRoundedRectangle(rr, p.Solid(Rgb(90, 210, 150, 0.85f)), 2.0f);
                } else {
                    rt->DrawRoundedRectangle(rr, p.Solid(D2D1::ColorF(1, 1, 1, 0.12f)), 1.2f);
                }
            }
            const bool isWord = std::wstring(k.big).size() > 1;
            const D2D1_COLOR_F bc = off ? faint : D2D1::ColorF(1, 1, 1);
            const float cy = (r.top + r.bottom) / 2;
            if (what.empty()) {
                p.Text(k.big, isWord ? word.Get() : big.Get(), D2D1::RectF(r.left, cy - 40, r.right, cy + 40), bc);
            } else {
                const float by = k.h > 1 ? cy - 70 : cy - 22;
                p.Text(k.big, isWord ? word.Get() : big.Get(), D2D1::RectF(r.left, by - 34, r.right, by + 26), bc);
                const D2D1_COLOR_F lc = k.look == 1 ? D2D1::ColorF(1, 1, 1, 0.95f) : k.look == 3 ? Rgb(110, 225, 165) : dim;
                p.Text(what, lab.Get(), D2D1::RectF(r.left + 6, by + 30, r.right - 6, by + 64), lc);
            }
        }
    }

    // Lista de teclas.
    const D2D1_RECT_F right = D2D1::RectF(824, 214, 1710, 1046);
    Glass(p, right, 26);
    {
        auto keyFmt = p.Format(19, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, DWRITE_TEXT_ALIGNMENT_CENTER);
        auto desc = p.Format(23, DWRITE_FONT_WEIGHT_NORMAL);
        const float x = right.left + 42, pw = 150, ph = 44, step = 62;
        float y = right.top + 40;
        for (const Line& l : kLines) {
            D2D1_ROUNDED_RECT pill{D2D1::RectF(x, y, x + pw, y + ph), 12, 12};
            rt->FillRoundedRectangle(pill, p.Solid(Rgb(34, 31, 50, 0.95f)));
            auto br = p.Brand({x, 0}, {x + pw, 0}, 0.9f);
            if (br) rt->DrawRoundedRectangle(pill, br.Get(), 1.6f);
            p.Text(l.key, keyFmt.Get(), pill.rect, text);
            p.Text(en ? l.en : l.es, desc.Get(), D2D1::RectF(x + pw + 30, y, right.right - 30, y + ph), text);
            y += step;
        }
        y += 6;
        rt->FillRectangle(D2D1::RectF(x, y, right.right - 42, y + 1), p.Solid(D2D1::ColorF(1, 1, 1, 0.10f)));
        y += 26;
        auto head = p.Format(15, DWRITE_FONT_WEIGHT_BOLD);
        p.Text(T(L"CON EL MENÚ ABIERTO", L"WITH THE MENU OPEN"), head.Get(), D2D1::RectF(x, y, right.right - 42, y + 26),
               Rgb(240, 120, 190), 2.0f);
        y += 38;
        // Las teclas del menu, como pildoras chicas.
        auto pillFmt = p.Format(19, DWRITE_FONT_WEIGHT_SEMI_BOLD, false, DWRITE_TEXT_ALIGNMENT_CENTER);
        auto what = p.Format(21, DWRITE_FONT_WEIGHT_NORMAL);
        struct Pair { const wchar_t* k; std::wstring t; };
        Pair pairs[] = {{L"8 2 4 6", T(L"mueven", L"move")}, {L"5", T(L"elige", L"selects")}, {L"0", T(L"vuelve", L"goes back")}};
        float cx = x;
        for (const Pair& pr : pairs) {
            float kw = std::max(44.0f, p.Width(pr.k, pillFmt.Get()) + 26);
            D2D1_ROUNDED_RECT pill{D2D1::RectF(cx, y, cx + kw, y + 40), 10, 10};
            rt->FillRoundedRectangle(pill, p.Solid(D2D1::ColorF(1, 1, 1, 0.07f)));
            rt->DrawRoundedRectangle(pill, p.Solid(D2D1::ColorF(1, 1, 1, 0.16f)), 1.2f);
            p.Text(pr.k, pillFmt.Get(), pill.rect, text);
            float tw = p.Width(pr.t, what.Get());
            p.Text(pr.t, what.Get(), D2D1::RectF(cx + kw + 12, y, cx + kw + 12 + tw + 4, y + 40), dim);
            cx += kw + 12 + tw + 34;
        }
        y += 62;
        auto note = p.Format(16.5f, DWRITE_FONT_WEIGHT_NORMAL);
        p.Text(T(L"Las teclas apagadas no hacen nada. Se cambian en OwnWave Setup  >  Teclas, o en el menú.",
                 L"Dimmed keys do nothing. Change keys in OwnWave Setup  >  Keys, or in the menu."),
               note.Get(), D2D1::RectF(x, y, right.right - 42, y + 28), faint);
    }

    if (FAILED(rt->EndDraw())) return 5;
    rt.Reset();
    if (!SavePng(f.wic.Get(), bmp.Get(), argv[1])) return 6;
    std::printf("ok\n");
    return 0;
}
