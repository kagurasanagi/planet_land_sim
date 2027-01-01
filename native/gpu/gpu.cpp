#include "gpu.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstring>
#include <map>
#include <stdexcept>

using Microsoft::WRL::ComPtr;

struct Shader {
    const char* name;
    const unsigned char* code;
    size_t size;
};
extern const Shader SHADERS[];                        // ビルドのときに作る表（CMakeLists.txt）

namespace {
constexpr int SLOTS = 28;                            // 1つの計算に渡せる配列の数
constexpr uint64_t RING = 1 << 20;                   // 計算に渡す数の置き場所
void ok(HRESULT h, const char* what) {
    if (FAILED(h)) {
        char s[200];
        snprintf(s, sizeof s, "GPU: %s に失敗しました (0x%08lx)", what, (unsigned long)h);
        throw std::runtime_error(s);
    }
}
}  // namespace

struct Gpu::Impl {
    ComPtr<ID3D12Device> dev;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12Resource> ring;
    std::map<std::string, ComPtr<ID3D12PipelineState>> pipes;
    std::vector<ComPtr<ID3D12Resource>> keep;        // まだ終わっていない計算が使っているもの
    uint8_t* put = nullptr;
    uint64_t at = 0, turn = 0;
    std::string name;

    ComPtr<ID3D12Resource> make(uint64_t bytes, D3D12_HEAP_TYPE type) {
        D3D12_HEAP_PROPERTIES h{type};
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = (bytes + 255) & ~255ull;
        d.Height = d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (type == D3D12_HEAP_TYPE_DEFAULT) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        auto s = type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON;
        ComPtr<ID3D12Resource> r;
        ok(dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, s, nullptr, IID_PPV_ARGS(&r)), "メモリの確保");
        return r;
    }
    void barrier() {                                 // 前の計算の書きこみが終わってから、次を始める
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        list->ResourceBarrier(1, &b);
    }
    void copy(ID3D12Resource* to, ID3D12Resource* from, ID3D12Resource* gpu, D3D12_RESOURCE_STATES s, uint64_t bytes) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {gpu, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, s};
        list->ResourceBarrier(1, &b);
        list->CopyBufferRegion(to, 0, from, 0, bytes);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
    }
    void wait() {
        ok(list->Close(), "命令の記録");
        ID3D12CommandList* l[] = {list.Get()};
        queue->ExecuteCommandLists(1, l);
        ok(queue->Signal(fence.Get(), ++turn), "合図");
        ok(fence->SetEventOnCompletion(turn, nullptr), "待ち合わせ");
        ok(dev->GetDeviceRemovedReason(), "計算");
        keep.clear();
        at = 0;
        alloc->Reset();
        list->Reset(alloc.Get(), nullptr);
    }
    ID3D12PipelineState* pipe(const std::string& k) {
        auto& p = pipes[k];
        if (p) return p.Get();
        for (const Shader* s = SHADERS; s->name; s++) {
            if (k != s->name) continue;
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
            d.pRootSignature = root.Get();
            d.CS = {s->code, s->size};
            ok(dev->CreateComputePipelineState(&d, IID_PPV_ARGS(&p)), ("計算 " + k + " の用意").c_str());
            return p.Get();
        }
        throw std::runtime_error("GPU: " + k + " がありません");
    }
};

Gpu::Gpu() : m_(new Impl) {
    auto& m = *m_;
    ComPtr<IDXGIFactory6> f;
    ok(CreateDXGIFactory2(0, IID_PPV_ARGS(&f)), "DirectX の準備");
    std::string why = "Direct3D 12 の使える GPU がありません";
    ComPtr<IDXGIAdapter1> a;
    for (UINT i = 0; f->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a)) == S_OK; i++) {
        DXGI_ADAPTER_DESC1 d;
        a->GetDesc1(&d);
        if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        char s[300];
        WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, s, sizeof s, nullptr, nullptr);
        ComPtr<ID3D12Device> dev;
        if (FAILED(D3D12CreateDevice(a.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)))) continue;
        D3D12_FEATURE_DATA_SHADER_MODEL sm{(D3D_SHADER_MODEL)0x66};                    // 64ビット整数の足しこみ（シェーダーモデル 6.6）
        D3D12_FEATURE_DATA_D3D12_OPTIONS o{};
        D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};
        dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof o);
        dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &o1, sizeof o1);
        if (FAILED(dev->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof sm)) || sm.HighestShaderModel < 0x66 || !o.DoublePrecisionFloatShaderOps || !o1.Int64ShaderOps) {
            why = std::string(s) + " は、計算に要る機能（シェーダーモデル 6.6、64ビットの計算）を持っていません";
            continue;
        }
        m.dev = dev, m.name = s;
        break;
    }
    if (!m.dev) throw std::runtime_error("GPU: " + why);
    D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_COMPUTE};
    ok(m.dev->CreateCommandQueue(&q, IID_PPV_ARGS(&m.queue)), "命令の列");
    ok(m.dev->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&m.alloc)), "命令の置き場所");
    ok(m.dev->CreateCommandList(0, q.Type, m.alloc.Get(), nullptr, IID_PPV_ARGS(&m.list)), "命令の一覧");
    ok(m.dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m.fence)), "合図");

    D3D12_ROOT_PARAMETER p[SLOTS + 1]{};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    for (int i = 0; i < SLOTS; i++) p[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, p[i + 1].Descriptor.ShaderRegister = i;
    D3D12_ROOT_SIGNATURE_DESC r{SLOTS + 1, p};
    ComPtr<ID3DBlob> b;
    ok(D3D12SerializeRootSignature(&r, D3D_ROOT_SIGNATURE_VERSION_1, &b, nullptr), "配列の渡し方");
    ok(m.dev->CreateRootSignature(0, b->GetBufferPointer(), b->GetBufferSize(), IID_PPV_ARGS(&m.root)), "配列の渡し方");
    m.ring = m.make(RING, D3D12_HEAP_TYPE_UPLOAD);
    ok(m.ring->Map(0, nullptr, (void**)&m.put), "メモリ");
}
Gpu::~Gpu() {
    if (m_ && m_->list) {
        try {
            m_->wait();
        } catch (...) {
        }
    }
}
std::string Gpu::name() const { return m_->name; }
void Gpu::wait() { m_->wait(); }

static ID3D12Resource* res(const Gpu::Buf& b) { return (ID3D12Resource*)b.hold.get(); }

Gpu::Buf Gpu::buffer(uint64_t bytes, const void* init) {
    auto r = m_->make(std::max<uint64_t>(bytes, 4), D3D12_HEAP_TYPE_DEFAULT);      // 新しいメモリは 0 で埋まっている
    if (init && bytes) {
        auto up = m_->make(bytes, D3D12_HEAP_TYPE_UPLOAD);
        void* p;
        ok(up->Map(0, nullptr, &p), "メモリ");
        memcpy(p, init, bytes);
        up->Unmap(0, nullptr);
        m_->barrier();
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {r.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST};
        m_->list->ResourceBarrier(1, &b);
        m_->list->CopyBufferRegion(r.Get(), 0, up.Get(), 0, bytes);
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST, b.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        m_->list->ResourceBarrier(1, &b);
        m_->keep.push_back(up);
    } else {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {r.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
        m_->list->ResourceBarrier(1, &b);
    }
    m_->keep.push_back(r);
    return {std::shared_ptr<void>(r.Detach(), [](void* p) { ((ID3D12Resource*)p)->Release(); }), bytes};
}

void Gpu::run(const std::string& k, uint32_t n, const std::vector<Buf>& bufs, const std::vector<Num>& nums) {
    auto& m = *m_;
    if ((int)bufs.size() > SLOTS) throw std::runtime_error("GPU: " + k + " の配列が多すぎます");
    if (n > 65535u * 64) throw std::runtime_error("GPU: " + k + " の数が多すぎます");
    uint64_t need = (4 * (nums.size() + 1) + 255) & ~255ull;
    if (m.at + need > RING) m.wait();
    memcpy(m.put + m.at, &n, 4);
    if (!nums.empty()) memcpy(m.put + m.at + 4, nums.data(), 4 * nums.size());
    auto* l = m.list.Get();
    l->SetComputeRootSignature(m.root.Get());
    l->SetPipelineState(m.pipe(k));
    l->SetComputeRootConstantBufferView(0, m.ring->GetGPUVirtualAddress() + m.at);
    m.at += need;
    for (size_t i = 0; i < bufs.size(); i++) {
        l->SetComputeRootUnorderedAccessView((UINT)i + 1, res(bufs[i])->GetGPUVirtualAddress());
        m.keep.push_back(res(bufs[i]));
    }
    l->Dispatch((n + 63) / 64, 1, 1);
    m.barrier();
}

void Gpu::read(const Buf& b, void* out) {
    if (!b.bytes) return;
    auto r = m_->make(b.bytes, D3D12_HEAP_TYPE_READBACK);
    m_->copy(r.Get(), res(b), res(b), D3D12_RESOURCE_STATE_COPY_SOURCE, b.bytes);
    m_->wait();
    void* p;
    ok(r->Map(0, nullptr, &p), "メモリ");
    memcpy(out, p, b.bytes);
    r->Unmap(0, nullptr);
}
