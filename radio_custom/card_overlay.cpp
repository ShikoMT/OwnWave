// Ver card_overlay.h. Corre en el hilo de present: nada de natives aca.
#include "card_overlay.h"

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>

using Microsoft::WRL::ComPtr;

namespace card {
namespace {

constexpr int kLayers = 3;    // 0 tarjeta, 1 menu, 2 aviso pegado a la tarjeta
constexpr UINT kSlots = 16;   // descriptores por capa

std::mutex g_mutex;
struct Rect {
    bool visible = false;
    float x = 0, y = 0, w = 0, h = 0, alpha = 1;
};
// Lo que pide el script para cada capa.
struct Wanted {
    Image pending;            // la ultima imagen pedida
    bool pendingNew = false;
    Rect rect;
} g_want[kLayers];
std::atomic<float> g_aspect{16.0f / 9.0f};
std::atomic<int> g_screenW{1920}, g_screenH{1080};
std::atomic<bool> g_working{false};

const char* kShader = R"(
cbuffer C : register(b0) { float4 rect; float4 tint; };
Texture2D tex : register(t0);
SamplerState smp : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
    float2 uv = float2(id & 1, id >> 1);
    float2 p = rect.xy + uv * rect.zw;
    V o;
    o.pos = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1);
    o.uv = uv;
    return o;
}
float4 ps(V i) : SV_Target {
    float4 c = tex.Sample(smp, i.uv);
    return c * tint.a;  // la imagen viene premultiplicada
}
)";

struct Layer {
    ComPtr<ID3D12Resource> texture;
    uint64_t textureId = 0;
    int texW = 0, texH = 0;
    UINT slot = 0;  // descriptor en uso dentro de los de la capa (anillo: no pisar uno que la placa todavia lee)
};

struct Gpu {
    ID3D12Device* device = nullptr;  // del juego, no lo liberamos
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso;
    ComPtr<ID3D12DescriptorHeap> heap;
    Layer layer[kLayers];
    // Recursos viejos: se sueltan recien cuando la placa termino el cuadro que los uso (fence propio).
    std::deque<std::pair<uint64_t, ComPtr<ID3D12Resource>>> retired;
    ComPtr<ID3D12Fence> fence;
    uint64_t frame = 0;                         // valor que se senala al empezar cada present
    uint64_t slotFrame[kLayers * kSlots] = {};  // cuando termina de leerse cada descriptor
    bool failed = false;
} g;

UINT SlotOf(int layer, UINT i) { return static_cast<UINT>(layer) * kSlots + i; }

D3D12_CPU_DESCRIPTOR_HANDLE CpuSlot(UINT i) {
    auto h = g.heap->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(i) * g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return h;
}

D3D12_GPU_DESCRIPTOR_HANDLE GpuSlot(UINT i) {
    auto h = g.heap->GetGPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<UINT64>(i) * g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return h;
}

bool CreatePipeline(ID3D12Device* device, DXGI_FORMAT format) {
    g.device = device;
    g.format = format;
    g.pso.Reset();
    if (!g.root) {
        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 1;
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 8;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &range;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rs{};
        rs.NumParameters = 2;
        rs.pParameters = params;
        rs.NumStaticSamplers = 1;
        rs.pStaticSamplers = &sampler;
        ComPtr<ID3DBlob> blob, err;
        if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err))) return false;
        if (FAILED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g.root))))
            return false;

        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = kLayers * kSlots;
        hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.heap)))) return false;
        if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence)))) return false;
        g.frame = 0;
        std::fill(std::begin(g.slotFrame), std::end(g.slotFrame), 0);
    }

    ComPtr<ID3DBlob> vs, ps, err;
    if (FAILED(D3DCompile(kShader, std::strlen(kShader), "card", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, &err)))
        return false;
    if (FAILED(D3DCompile(kShader, std::strlen(kShader), "card", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err)))
        return false;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = g.root.Get();
    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    auto& bt = pd.BlendState.RenderTarget[0];
    bt.BlendEnable = TRUE;
    bt.SrcBlend = D3D12_BLEND_ONE;
    bt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    bt.BlendOp = D3D12_BLEND_OP_ADD;
    bt.SrcBlendAlpha = D3D12_BLEND_ONE;
    bt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    bt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    bt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.DepthStencilState.DepthEnable = FALSE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = format;
    pd.SampleDesc.Count = 1;
    return SUCCEEDED(device->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g.pso)));
}

// Lo grabado en este present termina cuando la placa pasa la senal del present siguiente.
uint64_t DoneAt() { return g.frame + 1; }
bool Done(uint64_t v) { return !g.fence || g.fence->GetCompletedValue() >= v; }

void Retire(ComPtr<ID3D12Resource> r) {
    if (r) g.retired.emplace_back(DoneAt(), std::move(r));
}

// Sube la imagen a una textura nueva, grabando la copia en la lista de comandos del present.
bool Upload(ID3D12GraphicsCommandList* list, Layer& L, int layer, const Image& img) {
    Retire(std::move(L.texture));
    L.textureId = img.id;
    L.texW = img.w;
    L.texH = img.h;
    if (img.id == 0 || img.w <= 0 || img.h <= 0) return true;
    if (img.w > 4096 || img.h > 4096 || img.bgra.size() != static_cast<size_t>(img.w) * img.h * 4) return false;

    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = static_cast<UINT64>(img.w);
    td.Height = static_cast<UINT>(img.h);
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES def{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> tex;
    if (FAILED(g.device->CreateCommittedResource(&def, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, IID_PPV_ARGS(&tex))))
        return false;

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 total = 0;
    g.device->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
    ComPtr<ID3D12Resource> upload;
    if (FAILED(g.device->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                 nullptr, IID_PPV_ARGS(&upload))))
        return false;
    uint8_t* dst = nullptr;
    if (FAILED(upload->Map(0, nullptr, reinterpret_cast<void**>(&dst)))) return false;
    for (int y = 0; y < img.h; ++y)
        std::memcpy(dst + fp.Offset + static_cast<size_t>(y) * fp.Footprint.RowPitch,
                    img.bgra.data() + static_cast<size_t>(y) * img.w * 4, static_cast<size_t>(img.w) * 4);
    upload->Unmap(0, nullptr);

    D3D12_TEXTURE_COPY_LOCATION to{tex.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    to.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION from{upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    from.PlacedFootprint = fp;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = tex.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1, &b);

    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = td.Format;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    L.slot = (L.slot + 1) % kSlots;
    g.device->CreateShaderResourceView(tex.Get(), &sv, CpuSlot(SlotOf(layer, L.slot)));
    g.slotFrame[SlotOf(layer, L.slot)] = DoneAt();

    Retire(std::move(upload));  // la placa lo lee en este cuadro; se suelta despues
    L.texture = std::move(tex);
    return true;
}

}  // namespace

void SetImage(Image img, int layer) {
    if (layer < 0 || layer >= kLayers) return;
    std::lock_guard lock(g_mutex);
    g_want[layer].pending = std::move(img);
    g_want[layer].pendingNew = true;
}

void SetRect(bool visible, float x, float y, float w, float h, float alpha, int layer) {
    if (layer < 0 || layer >= kLayers) return;
    std::lock_guard lock(g_mutex);
    g_want[layer].rect = {visible, x, y, w, h, alpha};
}

float ScreenAspect() { return g_aspect.load(); }
int ScreenWidth() { return g_screenW.load(); }
int ScreenHeight() { return g_screenH.load(); }
bool Working() { return g_working.load(); }

// El script avanza a saltos (con VISE, unas 17 veces por segundo): la tarjeta se acerca a lo pedido en cada cuadro.
void SmoothCard(Rect& want, int layer) {
    static Rect all[kLayers];
    static LARGE_INTEGER lasts[kLayers]{};
    Rect& shown = all[layer];
    LARGE_INTEGER& last = lasts[layer];
    LARGE_INTEGER now{}, freq{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    const float dt = last.QuadPart ? static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(freq.QuadPart) : 1.0f;
    last = now;
    const float k = 1.0f - std::exp(-std::min(dt, 1.0f) / 0.05f);
    if (want.visible) {
        if (!shown.visible) {
            shown = want;
            shown.alpha = 0;
            if (layer == 2) shown.x += want.x > 0.5f ? 0.02f : -0.02f;  // el aviso entra desde el borde
        }
        shown.x += (want.x - shown.x) * k;
        shown.y += (want.y - shown.y) * k;
        shown.w = want.w;
        shown.h = want.h;
        shown.alpha += (want.alpha - shown.alpha) * k;
    } else if (shown.visible) {
        shown.alpha -= shown.alpha * k;
        if (shown.alpha < 0.01f) shown = Rect{};
    }
    want = shown;
}

void OnPresent(const shvi_present_info* info, void*) {
    if (!info || !info->device || !info->command_list || info->width == 0 || info->height == 0) return;
    g_aspect = static_cast<float>(info->width) / static_cast<float>(info->height);
    g_screenW = static_cast<int>(info->width);
    g_screenH = static_cast<int>(info->height);
    if (g.failed) {
        g_working = false;
        return;
    }

    auto* device = static_cast<ID3D12Device*>(info->device);
    auto* list = static_cast<ID3D12GraphicsCommandList*>(info->command_list);
    auto format = static_cast<DXGI_FORMAT>(info->format);
    if (device != g.device || format != g.format || !g.pso) {
        if (device != g.device) {  // otro dispositivo: empezar de cero
            g.root.Reset();
            g.heap.Reset();
            g.fence.Reset();
            for (auto& L : g.layer) L = Layer{};
            g.retired.clear();
        }
        if (!CreatePipeline(device, format)) {
            g.failed = true;  // no insistir cada cuadro
            g_working = false;
            return;
        }
    }
    g_working = true;

    // Senal en la cola del juego: queda despues de lo grabado en el present anterior.
    auto* queue = static_cast<ID3D12CommandQueue*>(info->queue);
    if (!queue || FAILED(queue->Signal(g.fence.Get(), ++g.frame))) return;
    while (!g.retired.empty() && Done(g.retired.front().first)) g.retired.pop_front();
    if (g.retired.size() > 64) return;  // la placa no avanza: no grabar nada mas

    Rect r[kLayers];
    Image img[kLayers];
    bool newImage[kLayers] = {};
    {
        std::lock_guard lock(g_mutex);
        for (int i = 0; i < kLayers; ++i) {
            Wanted& w = g_want[i];
            Layer& L = g.layer[i];
            r[i] = w.rect;
            // Solo si el proximo descriptor ya no lo lee la placa; si no, se reintenta el cuadro siguiente.
            if (w.pendingNew && w.pending.id == L.textureId) {
                w.pendingNew = false;
            } else if (w.pendingNew && Done(g.slotFrame[SlotOf(i, (L.slot + 1) % kSlots)])) {
                img[i] = w.pending;
                newImage[i] = true;
                w.pendingNew = false;
            }
        }
    }

    SmoothCard(r[0], 0);
    SmoothCard(r[2], 2);
    const float fw = static_cast<float>(info->width), fh = static_cast<float>(info->height);
    bool bound = false;
    for (int i = 0; i < kLayers; ++i) {
        Layer& L = g.layer[i];
        if (newImage[i] && !Upload(list, L, i, img[i])) {
            L.textureId = 0;
            L.texture.Reset();
        }
        if (!r[i].visible || !L.texture || r[i].alpha <= 0.0f) continue;

        // Sin ancho pedido: la imagen a su tamano en pixeles (asi no se estira si cambia de tamano).
        const bool native = r[i].w <= 0;
        const float w = native ? L.texW / fw : r[i].w, h = native ? L.texH / fh : r[i].h;
        // Pegado a la grilla de pixeles para que el texto no se vea borroso.
        const float rx = std::round(r[i].x * fw) / fw, ry = std::round(r[i].y * fh) / fh;
        float consts[8] = {rx, ry, w, h, 1, 1, 1, r[i].alpha};
        if (!bound) {
            ID3D12DescriptorHeap* heaps[] = {g.heap.Get()};
            D3D12_VIEWPORT vp{0, 0, fw, fh, 0, 1};
            D3D12_RECT sc{0, 0, static_cast<LONG>(info->width), static_cast<LONG>(info->height)};
            list->SetGraphicsRootSignature(g.root.Get());
            list->SetPipelineState(g.pso.Get());
            list->SetDescriptorHeaps(1, heaps);
            list->RSSetViewports(1, &vp);
            list->RSSetScissorRects(1, &sc);
            list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            bound = true;
        }
        list->SetGraphicsRoot32BitConstants(0, 8, consts, 0);
        list->SetGraphicsRootDescriptorTable(1, GpuSlot(SlotOf(i, L.slot)));
        list->DrawInstanced(4, 1, 0, 0);
        g.slotFrame[SlotOf(i, L.slot)] = DoneAt();
    }
}

}  // namespace card
