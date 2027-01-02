#include "gpu.h"

#include <windows.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>

struct Shader {
    const char* name;
    const uint32_t* code;
    size_t size;
};
extern const Shader SHADERS[];                        // ビルドのときに作る表（CMakeLists.txt）

// vulkan-1.dll は GPU のドライバーと一緒に入る。なくてもアプリが起動できるように、使うときに読みこむ
#define INSTANCE_FUNCS(F) \
    F(vkDestroyInstance) F(vkEnumeratePhysicalDevices) F(vkGetPhysicalDeviceProperties2) F(vkGetPhysicalDeviceFeatures2) F(vkGetPhysicalDeviceMemoryProperties) \
    F(vkGetPhysicalDeviceQueueFamilyProperties) F(vkEnumerateDeviceExtensionProperties) F(vkCreateDevice) F(vkGetDeviceProcAddr)
#define DEVICE_FUNCS(F) \
    F(vkDestroyDevice) F(vkGetDeviceQueue) F(vkCreateCommandPool) F(vkDestroyCommandPool) F(vkResetCommandPool) F(vkAllocateCommandBuffers) F(vkBeginCommandBuffer) F(vkEndCommandBuffer) \
    F(vkCreateFence) F(vkDestroyFence) F(vkResetFences) F(vkWaitForFences) F(vkQueueSubmit) F(vkDeviceWaitIdle) F(vkCreateBuffer) F(vkDestroyBuffer) F(vkGetBufferMemoryRequirements) \
    F(vkAllocateMemory) F(vkFreeMemory) F(vkBindBufferMemory) F(vkMapMemory) F(vkCreateDescriptorSetLayout) F(vkDestroyDescriptorSetLayout) F(vkCreatePipelineLayout) \
    F(vkDestroyPipelineLayout) F(vkCreateShaderModule) F(vkDestroyShaderModule) F(vkCreateComputePipelines) F(vkDestroyPipeline) F(vkCmdBindPipeline) F(vkCmdDispatch) \
    F(vkCmdPipelineBarrier) F(vkCmdCopyBuffer) F(vkCmdFillBuffer) F(vkCmdPushDescriptorSetKHR)

namespace {
constexpr uint32_t SLOTS = 28, NUMS = 31;             // 1つの計算に渡せる配列の数と、数（PARAMS）を受け取る番号（CMakeLists.txt の -fvk-b-shift と同じ）
constexpr uint64_t RING = 1 << 20;                   // 計算に渡す数の置き場所
constexpr uint32_t ROW = 65535;                      // 1列に並べる組（64個ずつ）の数の上限。common.hlsli の TID と同じ
constexpr uint64_t LOAD = 300'000'000;               // これだけの点の計算がたまったら、いちど送る。1回の計算が長いと、Windows が GPU を止めることがある

void ok(VkResult r, const char* what) {
    if (r == VK_SUCCESS) return;
    const char* why = r == VK_ERROR_OUT_OF_DEVICE_MEMORY ? "。GPU のメモリーが足りません" : r == VK_ERROR_DEVICE_LOST ? "。GPU が応答しなくなりました" : "";
    throw std::runtime_error(std::string("GPU: ") + what + " に失敗しました (" + std::to_string(r) + ")" + why);
}
#define F(f) PFN_##f f;
struct Funcs {
    INSTANCE_FUNCS(F) DEVICE_FUNCS(F)
};
#undef F

struct Dev;
struct Mem {                                         // 配列1つ分の GPU のメモリー
    std::shared_ptr<Dev> d;
    VkBuffer buf = nullptr;
    VkDeviceMemory mem = nullptr;
    uint8_t* map = nullptr;
    uint64_t size = 0;
    ~Mem();
};
struct Dev : Funcs {
    HMODULE dll = nullptr;
    VkInstance inst = nullptr;
    VkPhysicalDevice phys = nullptr;
    VkDevice dev = nullptr;
    VkPhysicalDeviceMemoryProperties mp{};
    ~Dev() {
        if (dev) vkDestroyDevice(dev, nullptr);
        if (inst) vkDestroyInstance(inst, nullptr);
        if (dll) FreeLibrary(dll);
    }
};
Mem::~Mem() {
    if (buf) d->vkDestroyBuffer(d->dev, buf, nullptr);
    if (mem) d->vkFreeMemory(d->dev, mem, nullptr);
}

std::shared_ptr<Mem> make(const std::shared_ptr<Dev>& d, uint64_t bytes, VkMemoryPropertyFlags want, VkMemoryPropertyFlags wish = 0) {
    auto m = std::make_shared<Mem>();
    m->d = d, m->size = std::max<uint64_t>((bytes + 3) & ~3ull, 4);
    VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    b.size = m->size;
    b.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    ok(d->vkCreateBuffer(d->dev, &b, nullptr, &m->buf), "配列の用意");
    VkMemoryRequirements r;
    d->vkGetBufferMemoryRequirements(d->dev, m->buf, &r);
    int type = -1;
    for (auto flags : {want | wish, want})
        for (uint32_t i = 0; i < d->mp.memoryTypeCount && type < 0; i++)
            if ((r.memoryTypeBits >> i & 1) && (d->mp.memoryTypes[i].propertyFlags & flags) == flags) type = (int)i;
    if (type < 0) throw std::runtime_error("GPU: 使えるメモリーがありません");
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, (uint32_t)type};
    ok(d->vkAllocateMemory(d->dev, &a, nullptr, &m->mem), "メモリーの確保");
    ok(d->vkBindBufferMemory(d->dev, m->buf, m->mem, 0), "メモリーの割り当て");
    if (want & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) ok(d->vkMapMemory(d->dev, m->mem, 0, VK_WHOLE_SIZE, 0, (void**)&m->map), "メモリーの割り当て");
    return m;
}
constexpr auto HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

// 計算に要る機能。足りないものの名前を返す
std::string lacking(Funcs& f, VkPhysicalDevice p, VkPhysicalDeviceFeatures2& want, VkPhysicalDeviceVulkan12Features& want12) {
    VkPhysicalDeviceProperties2 pr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    f.vkGetPhysicalDeviceProperties2(p, &pr);
    if (pr.properties.apiVersion < VK_API_VERSION_1_2) return "Vulkan 1.2（ドライバーが古い可能性があります）";
    VkPhysicalDeviceVulkan12Features h12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceFeatures2 h{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &h12};
    f.vkGetPhysicalDeviceFeatures2(p, &h);
    if (!h.features.shaderInt64) return "64ビットの整数";
    if (!h.features.shaderFloat64) return "64ビットの小数";
    if (!h12.shaderBufferInt64Atomics) return "64ビットの整数の足しこみ";
    if (!h12.scalarBlockLayout) return "配列の詰めた並び";
    uint32_t n = 0;
    f.vkEnumerateDeviceExtensionProperties(p, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> e(n);
    f.vkEnumerateDeviceExtensionProperties(p, nullptr, &n, e.data());
    if (std::none_of(e.begin(), e.end(), [](auto& x) { return !strcmp(x.extensionName, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME); })) return VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME;
    want = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &want12};
    want12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    want.features.shaderInt64 = want.features.shaderFloat64 = want12.shaderBufferInt64Atomics = want12.scalarBlockLayout = VK_TRUE;
    return "";
}
}  // namespace

struct Gpu::Impl {
    std::shared_ptr<Dev> d = std::make_shared<Dev>();
    VkQueue queue = nullptr;
    VkCommandPool pool = nullptr;
    VkCommandBuffer cmd = nullptr;
    VkFence fence = nullptr;
    VkDescriptorSetLayout set = nullptr;
    VkPipelineLayout layout = nullptr;
    std::map<std::string, VkPipeline> pipes;
    std::vector<std::shared_ptr<void>> keep;         // まだ終わっていない計算が使っているもの
    std::shared_ptr<Mem> ring, back;                 // back は、読み出しの置き場所
    uint64_t at = 0, step = 256, load = 0;
    std::string name;

    ~Impl() {
        if (!d->dev) return;
        d->vkDeviceWaitIdle(d->dev);
        for (auto& [k, p] : pipes) d->vkDestroyPipeline(d->dev, p, nullptr);
        if (layout) d->vkDestroyPipelineLayout(d->dev, layout, nullptr);
        if (set) d->vkDestroyDescriptorSetLayout(d->dev, set, nullptr);
        if (fence) d->vkDestroyFence(d->dev, fence, nullptr);
        if (pool) d->vkDestroyCommandPool(d->dev, pool, nullptr);
    }
    void begin() {
        VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        ok(d->vkBeginCommandBuffer(cmd, &b), "命令の記録");
    }
    void between() {                                 // 計算と次の計算の間。写しも含む barrier より速いので、小さな計算のくり返しに効く
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
        d->vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
    }
    void barrier() {                                 // 前の書きこみが終わってから、次を始める。写しの前と後に使う
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_HOST_READ_BIT};
        auto s = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
        d->vkCmdPipelineBarrier(cmd, s, s | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
    }
    void wait() {
        ok(d->vkEndCommandBuffer(cmd), "命令の記録");
        VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        s.commandBufferCount = 1, s.pCommandBuffers = &cmd;
        ok(d->vkQueueSubmit(queue, 1, &s, fence), "計算の開始");
        ok(d->vkWaitForFences(d->dev, 1, &fence, VK_TRUE, UINT64_MAX), "計算");
        ok(d->vkResetFences(d->dev, 1, &fence), "合図");
        keep.clear();
        at = load = 0;
        ok(d->vkResetCommandPool(d->dev, pool, 0), "命令の置き場所");
        begin();
    }
    VkPipeline pipe(const std::string& k) {
        auto i = pipes.find(k);
        if (i != pipes.end()) return i->second;
        for (const Shader* s = SHADERS; s->name; s++) {
            if (k != s->name) continue;
            VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, s->size, s->code};
            VkShaderModule mod;
            ok(d->vkCreateShaderModule(d->dev, &m, nullptr, &mod), ("計算 " + k + " の用意").c_str());
            VkComputePipelineCreateInfo c{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            c.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main"};
            c.layout = layout;
            VkPipeline p = nullptr;
            VkResult r = d->vkCreateComputePipelines(d->dev, nullptr, 1, &c, nullptr, &p);
            d->vkDestroyShaderModule(d->dev, mod, nullptr);
            ok(r, ("計算 " + k + " の用意").c_str());
            return pipes[k] = p;
        }
        throw std::runtime_error("GPU: " + k + " がありません");
    }
};

Gpu::Gpu() : m_(new Impl) {
    auto& m = *m_;
    Dev& d = *m.d;
    d.dll = LoadLibraryW(L"vulkan-1.dll");
    if (!d.dll) throw std::runtime_error("GPU: Vulkan が見つかりません。GPU のドライバーを入れ直してください");
    auto get = (PFN_vkGetInstanceProcAddr)(void*)GetProcAddress(d.dll, "vkGetInstanceProcAddr");
    auto create = (PFN_vkCreateInstance)get(nullptr, "vkCreateInstance");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ic.pApplicationInfo = &app;
    VkResult r = create(&ic, nullptr, &d.inst);
    if (r == VK_ERROR_INCOMPATIBLE_DRIVER) throw std::runtime_error("GPU: Vulkan の使える GPU がありません。GPU のドライバーを入れ直してください");
    ok(r, "Vulkan の準備");
#define F(f) d.f = (PFN_##f)get(d.inst, #f);
    INSTANCE_FUNCS(F)
#undef F
    uint32_t n = 0;
    d.vkEnumeratePhysicalDevices(d.inst, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    d.vkEnumeratePhysicalDevices(d.inst, &n, all.data());
    std::string why = "Vulkan の使える GPU がありません";
    int best = -1;
    VkPhysicalDeviceFeatures2 want{};
    VkPhysicalDeviceVulkan12Features want12{};
    for (auto p : all) {                             // 別に載った GPU を、CPU に入った GPU より先に選ぶ
        VkPhysicalDeviceProperties2 pr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        d.vkGetPhysicalDeviceProperties2(p, &pr);
        int v = pr.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : pr.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 1 : 0;
        if (pr.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU || v <= best) continue;
        std::string no = lacking(d, p, want, want12);
        if (!no.empty()) {
            if (best < 0) why = std::string(pr.properties.deviceName) + " は、計算に要る機能を持っていません: " + no;
            continue;
        }
        best = v, d.phys = p, m.name = pr.properties.deviceName;
        m.step = std::max<uint64_t>(pr.properties.limits.minUniformBufferOffsetAlignment, 4);
    }
    if (best < 0) throw std::runtime_error("GPU: " + why);
    d.vkGetPhysicalDeviceMemoryProperties(d.phys, &d.mp);

    d.vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &n, nullptr);
    std::vector<VkQueueFamilyProperties> q(n);
    d.vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &n, q.data());
    uint32_t fam = 0;
    while (fam < n && !(q[fam].queueFlags & VK_QUEUE_COMPUTE_BIT)) fam++;
    for (uint32_t i = 0; i < n; i++)                 // 画面の描画と取り合わないように、計算だけの列があれば使う
        if ((q[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && !(q[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) { fam = i; break; }
    float one = 1;
    VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, fam, 1, &one};
    const char* ext[] = {VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME};
    want.pNext = &want12;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &want};
    dc.queueCreateInfoCount = 1, dc.pQueueCreateInfos = &qc, dc.enabledExtensionCount = 1, dc.ppEnabledExtensionNames = ext;
    ok(d.vkCreateDevice(d.phys, &dc, nullptr, &d.dev), "GPU の準備");
#define F(f) d.f = (PFN_##f)d.vkGetDeviceProcAddr(d.dev, #f);
    DEVICE_FUNCS(F)
#undef F
    d.vkGetDeviceQueue(d.dev, fam, 0, &m.queue);

    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, fam};
    ok(d.vkCreateCommandPool(d.dev, &pc, nullptr, &m.pool), "命令の置き場所");
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, m.pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    ok(d.vkAllocateCommandBuffers(d.dev, &ca, &m.cmd), "命令の一覧");
    VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    ok(d.vkCreateFence(d.dev, &fc, nullptr, &m.fence), "合図");

    std::vector<VkDescriptorSetLayoutBinding> b;
    for (uint32_t i = 0; i < SLOTS; i++) b.push_back({i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    b.push_back({NUMS, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    VkDescriptorSetLayoutCreateInfo sc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR, (uint32_t)b.size(), b.data()};
    ok(d.vkCreateDescriptorSetLayout(d.dev, &sc, nullptr, &m.set), "配列の渡し方");
    VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    lc.setLayoutCount = 1, lc.pSetLayouts = &m.set;
    ok(d.vkCreatePipelineLayout(d.dev, &lc, nullptr, &m.layout), "配列の渡し方");
    m.ring = make(m.d, RING, HOST);
    m.begin();
}
Gpu::~Gpu() = default;
std::string Gpu::name() const { return m_->name; }
void Gpu::wait() { m_->wait(); }

static Mem& mem(const Gpu::Buf& b) { return *(Mem*)b.hold.get(); }

Gpu::Buf Gpu::buffer(uint64_t bytes, const void* init) {
    auto& m = *m_;
    auto r = make(m.d, bytes, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (init && bytes) {
        auto up = make(m.d, bytes, HOST);
        memcpy(up->map, init, bytes);
        VkBufferCopy c{0, 0, up->size};
        m.d->vkCmdCopyBuffer(m.cmd, up->buf, r->buf, 1, &c);
        m.keep.push_back(up);
    } else {
        m.d->vkCmdFillBuffer(m.cmd, r->buf, 0, VK_WHOLE_SIZE, 0);
    }
    m.barrier();
    m.keep.push_back(r);
    return {r, bytes};
}

void Gpu::run(const std::string& k, uint32_t n, const std::vector<Buf>& bufs, const std::vector<Num>& nums) {
    auto& m = *m_;
    if (bufs.size() > SLOTS) throw std::runtime_error("GPU: " + k + " の配列が多すぎます");
    if (!n) return;
    for (auto& b : bufs)
        if (!b) throw std::runtime_error("GPU: " + k + " に、まだ作っていない配列を渡しました");
    const uint64_t size = 4 * (nums.size() + 1), need = (size + 15) / 16 * 16, move = (need + m.step - 1) / m.step * m.step;
    if (m.at + move > RING || m.load > LOAD) m.wait();
    m.load += n;
    memcpy(m.ring->map + m.at, &n, 4);
    if (!nums.empty()) memcpy(m.ring->map + m.at + 4, nums.data(), 4 * nums.size());
    VkDescriptorBufferInfo b[SLOTS + 1];
    VkWriteDescriptorSet w[SLOTS + 1];
    uint32_t c = 0;
    auto put = [&](uint32_t slot, VkDescriptorType t, VkBuffer buf, uint64_t at, uint64_t len) {
        b[c] = {buf, at, len};
        w[c] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, nullptr, slot, 0, 1, t, nullptr, &b[c], nullptr};
        c++;
    };
    for (size_t i = 0; i < bufs.size(); i++) {
        put((uint32_t)i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, mem(bufs[i]).buf, 0, VK_WHOLE_SIZE);
        m.keep.push_back(bufs[i].hold);
    }
    put(NUMS, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, m.ring->buf, m.at, need);
    m.at += move;
    m.d->vkCmdBindPipeline(m.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m.pipe(k));
    m.d->vkCmdPushDescriptorSetKHR(m.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m.layout, 0, c, w);
    const uint32_t groups = (n + 63) / 64;
    m.d->vkCmdDispatch(m.cmd, std::min(groups, ROW), (groups + ROW - 1) / ROW, 1);
    m.between();
}

void Gpu::copy(const Buf& to, const Buf& from) {
    if (to.bytes != from.bytes) throw std::runtime_error("GPU: 大きさの違う配列は写せません");
    if (!to.bytes || to.hold == from.hold) return;
    auto& m = *m_;
    VkBufferCopy c{0, 0, mem(to).size};
    m.barrier();
    m.d->vkCmdCopyBuffer(m.cmd, mem(from).buf, mem(to).buf, 1, &c);
    m.barrier();
    m.keep.push_back(to.hold), m.keep.push_back(from.hold);
}

void Gpu::fill(const Buf& b, uint32_t word) {
    auto& m = *m_;
    m.barrier();
    m.d->vkCmdFillBuffer(m.cmd, mem(b).buf, 0, VK_WHOLE_SIZE, word);
    m.barrier();
    m.keep.push_back(b.hold);
}

void Gpu::write(const Buf& b, const void* data) {
    if (!b.bytes) return;
    auto& m = *m_;
    auto up = make(m.d, b.bytes, HOST);
    memcpy(up->map, data, b.bytes);
    VkBufferCopy c{0, 0, up->size};
    m.barrier();
    m.d->vkCmdCopyBuffer(m.cmd, up->buf, mem(b).buf, 1, &c);
    m.barrier();
    m.keep.push_back(up), m.keep.push_back(b.hold);
}

Gpu& gpu() {
    static Gpu g;
    return g;
}

void Gpu::read(const Buf& b, void* out) {
    if (b.bytes) read({{b, out}});
}
void Gpu::read(const std::vector<std::pair<Buf, void*>>& list) {
    auto& m = *m_;
    uint64_t all = 0;
    for (auto& [b, out] : list) all += mem(b).size;
    if (!m.back || m.back->size < all) m.back = make(m.d, all, HOST, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    uint64_t at = 0;
    m.barrier();
    for (auto& [b, out] : list) {
        VkBufferCopy c{0, at, mem(b).size};
        m.d->vkCmdCopyBuffer(m.cmd, mem(b).buf, m.back->buf, 1, &c);
        m.keep.push_back(b.hold);
        at += mem(b).size;
    }
    m.barrier();
    m.wait();
    at = 0;
    for (auto& [b, out] : list) memcpy(out, m.back->map + at, b.bytes), at += mem(b).size;
}
