#include "memory_benchmark.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <QLibrary>
#ifdef CSE_WARP_MEMORY_VULKAN
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#endif
#endif

namespace cse::warp::viewer {
namespace {
using Clock=std::chrono::steady_clock;
constexpr size_t MiB=1024u*1024u;
volatile uint64_t sink=0;
double elapsed(Clock::time_point t) {
    return std::chrono::duration<double,std::milli>(Clock::now()-t).count();
}
struct Timing { double wall=0,gpu=0; };
template<class Work>
QJsonObject measure(const char* name,size_t bytes,Work work) {
    constexpr int warmup=2,repeats=7;
    std::vector<double> wall,gpu;
    for(int i=0;i<warmup+repeats;++i) {
        const Timing t=work();
        if(i>=warmup) {
            if(t.wall>0&&std::isfinite(t.wall))wall.push_back(t.wall);
            if(t.gpu>0&&std::isfinite(t.gpu))gpu.push_back(t.gpu);
        }
    }
    std::sort(wall.begin(),wall.end());std::sort(gpu.begin(),gpu.end());
    if(wall.size()!=repeats)throw std::runtime_error("Invalid timing");
    const double median=wall[wall.size()/2];
    QJsonObject out{{"operation",QString::fromLatin1(name)},{"bytes",double(bytes)},
        {"samples",repeats},{"wall_p50_ms",median},{"wall_p95_ms",wall.back()},
        {"payload_GBps",double(bytes)/(median*1.e6)}};
    if(gpu.size()==repeats) {
        const double g=gpu[gpu.size()/2];
        out.insert("gpu_p50_ms",g);
        out.insert("gpu_payload_GBps",double(bytes)/(g*1.e6));
    }
    return out;
}
#if defined(_MSC_VER)
#define WARP_NOINLINE __declspec(noinline)
#else
#define WARP_NOINLINE __attribute__((noinline))
#endif
WARP_NOINLINE void copyBytes(uint8_t* to,const uint8_t* from,size_t bytes) {std::memcpy(to,from,bytes);}
WARP_NOINLINE void fillBytes(uint8_t* to,size_t bytes,int value) {std::memset(to,value,bytes);}
WARP_NOINLINE uint64_t sumBytes(const uint8_t* p,size_t bytes) {
    uint64_t sum=0;
    for(size_t i=0;i<bytes;++i)sum+=p[i];
    return sum;
}
WARP_NOINLINE uint32_t chase(const uint32_t* p,uint32_t index,size_t steps) {
    for(size_t i=0;i<steps;++i)index=p[index];
    return index;
}
QJsonArray cpuMemory() {
    QJsonArray rows;
    constexpr size_t bytes=64*MiB;
    std::vector<uint8_t> a(bytes,37),b(bytes,0);
    rows.append(measure("cpu_read",bytes,[&]{
        const auto start=Clock::now();sink=sumBytes(a.data(),bytes);return Timing{elapsed(start),0};
    }));
    int value=1;
    rows.append(measure("cpu_write",bytes,[&]{
        const auto start=Clock::now();fillBytes(b.data(),bytes,++value);
        const double ms=elapsed(start);sink=b[bytes/2];return Timing{ms,0};
    }));
    rows.append(measure("cpu_copy",bytes,[&]{
        const auto start=Clock::now();copyBytes(b.data(),a.data(),bytes);
        const double ms=elapsed(start);sink=b[bytes/2];return Timing{ms,0};
    }));
    for(size_t size:{4*MiB,64*MiB}) {
        const size_t count=size/sizeof(uint32_t);
        std::vector<uint32_t> order(count),links(count);
        std::iota(order.begin(),order.end(),0u);
        std::mt19937 rng(18070);std::shuffle(order.begin(),order.end(),rng);
        for(size_t i=0;i<count;++i)links[order[i]]=order[(i+1)%count];
        constexpr size_t steps=1024*1024;
        std::vector<double> samples;
        for(int i=0;i<9;++i) {
            const auto start=Clock::now();
            sink=chase(links.data(),order[0],steps);
            if(i>=2)samples.push_back(elapsed(start)*1.e6/steps);
        }
        std::sort(samples.begin(),samples.end());
        rows.append(QJsonObject{{"operation","cpu_random_dependent_read"},{"bytes",double(size)},
            {"steps",double(steps)},{"samples",7},{"p50_ns_per_access",samples[samples.size()/2]}});
    }
    return rows;
}

#ifdef _WIN32
using Microsoft::WRL::ComPtr;
void hr(HRESULT result,const char* operation) {
    if(FAILED(result))throw std::runtime_error(std::string(operation)+" HRESULT "+std::to_string(uint32_t(result)));
}
struct D3DMemory {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIAdapter> adapter;
    D3DMemory() {
        D3D_FEATURE_LEVEL level{};
        hr(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
                             D3D11_SDK_VERSION,&device,&level,&context),"D3D11CreateDevice");
        ComPtr<IDXGIDevice> dx;hr(device.As(&dx),"IDXGIDevice");
        hr(dx->GetAdapter(&adapter),"GetAdapter");
    }
    QJsonObject run() {
        DXGI_ADAPTER_DESC desc{};hr(adapter->GetDesc(&desc),"GetDesc");
        QJsonObject result{{"adapter",QString::fromWCharArray(desc.Description)},
            {"dedicated_bytes",double(desc.DedicatedVideoMemory)},{"shared_bytes",double(desc.SharedSystemMemory)}};
        ComPtr<IDXGIAdapter3> adapter3;
        if(SUCCEEDED(adapter.As(&adapter3))) {
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if(SUCCEEDED(adapter3->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info))) {
                result.insert("local_budget_bytes",double(info.Budget));
                result.insert("local_usage_bytes",double(info.CurrentUsage));
            }
        }
        QJsonArray rows;
        for(size_t size:{4*MiB,64*MiB}) {
            D3D11_BUFFER_DESC b{};b.ByteWidth=UINT(size);b.Usage=D3D11_USAGE_DEFAULT;
            ComPtr<ID3D11Buffer> a,d,staging;
            hr(device->CreateBuffer(&b,nullptr,&a),"CreateBuffer A");
            hr(device->CreateBuffer(&b,nullptr,&d),"CreateBuffer B");
            b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ|D3D11_CPU_ACCESS_WRITE;
            hr(device->CreateBuffer(&b,nullptr,&staging),"CreateBuffer staging");
            std::vector<uint8_t> host(size,91);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            hr(context->Map(staging.Get(),0,D3D11_MAP_WRITE,0,&mapped),"Map upload");
            copyBytes(static_cast<uint8_t*>(mapped.pData),host.data(),size);
            context->Unmap(staging.Get(),0);
            context->CopyResource(a.Get(),staging.Get());
            context->Flush();
            D3D11_QUERY_DESC q{};ComPtr<ID3D11Query> disjoint,begin,end;
            q.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;hr(device->CreateQuery(&q,&disjoint),"Create disjoint");
            q.Query=D3D11_QUERY_TIMESTAMP;hr(device->CreateQuery(&q,&begin),"Create timestamp");
            hr(device->CreateQuery(&q,&end),"Create timestamp");
            auto wait=[&](ID3D11Query* query,void* data,UINT bytes) {
                const auto t=Clock::now();
                for(;;) {
                    const HRESULT r=context->GetData(query,data,bytes,D3D11_ASYNC_GETDATA_DONOTFLUSH);
                    if(r==S_OK)return;
                    hr(r,"GetData");
                    if(elapsed(t)>10000)throw std::runtime_error("D3D11 query timeout");
                    std::this_thread::yield();
                }
            };
            auto transfer=[&](int direction) {
                const auto started=Clock::now();
                if(direction==1) {
                    hr(context->Map(staging.Get(),0,D3D11_MAP_WRITE,0,&mapped),"Map upload");
                    copyBytes(static_cast<uint8_t*>(mapped.pData),host.data(),size);
                    context->Unmap(staging.Get(),0);
                }
                context->Begin(disjoint.Get());context->End(begin.Get());
                if(direction==0)context->CopyResource(d.Get(),a.Get());
                if(direction==1)context->CopyResource(a.Get(),staging.Get());
                if(direction==2)context->CopyResource(staging.Get(),a.Get());
                context->End(end.Get());context->End(disjoint.Get());context->Flush();
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT freq{};UINT64 first=0,last=0;
                wait(disjoint.Get(),&freq,sizeof(freq));
                wait(begin.Get(),&first,sizeof(first));wait(end.Get(),&last,sizeof(last));
                if(direction==2) {
                    hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped),"Map readback");
                    copyBytes(host.data(),static_cast<const uint8_t*>(mapped.pData),size);
                    context->Unmap(staging.Get(),0);sink=host[size/2];
                }
                const double gpu=(!freq.Disjoint&&freq.Frequency&&last>=first)
                    ?double(last-first)*1000./double(freq.Frequency):0.;
                return Timing{elapsed(started),gpu};
            };
            rows.append(measure("gpu_device_copy",size,[&]{return transfer(0);}));
            rows.append(measure("host_to_gpu",size,[&]{return transfer(1);}));
            rows.append(measure("gpu_to_host",size,[&]{return transfer(2);}));
        }
        result.insert("rows",rows);return result;
    }
};
#endif

#if defined(_WIN32) && defined(CSE_WARP_MEMORY_VULKAN)
// Uses the installed Vulkan loader dynamically. A missing driver never
// prevents the viewer from starting.
struct VulkanMemory {
    QLibrary loader{"vulkan-1"};
    PFN_vkGetInstanceProcAddr getInstance=nullptr;
    PFN_vkGetDeviceProcAddr getDevice=nullptr;
    VkInstance instance=VK_NULL_HANDLE;
    VkPhysicalDevice physical=VK_NULL_HANDLE;
    VkDevice device=VK_NULL_HANDLE;
    VkQueue queue=VK_NULL_HANDLE;
    VkCommandPool pool=VK_NULL_HANDLE;
    VkCommandBuffer command=VK_NULL_HANDLE;
    VkFence fence=VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memory{};
    VkPhysicalDeviceProperties properties{};
    struct Buffer {
        VkBuffer buffer=VK_NULL_HANDLE;
        VkDeviceMemory allocation=VK_NULL_HANDLE;
        void* mapped=nullptr;
        bool coherent=false,hostVisible=false;
    } a,b,staging;
#define WARP_VK_INSTANCE(X) \
    X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) \
    X(GetPhysicalDeviceMemoryProperties) X(GetPhysicalDeviceQueueFamilyProperties) \
    X(CreateDevice) X(GetDeviceProcAddr)
#define WARP_VK_DEVICE(X) \
    X(DestroyDevice) X(DeviceWaitIdle) X(GetDeviceQueue) X(CreateBuffer) X(DestroyBuffer) \
    X(GetBufferMemoryRequirements) X(AllocateMemory) X(FreeMemory) X(BindBufferMemory) \
    X(MapMemory) X(UnmapMemory) X(FlushMappedMemoryRanges) X(InvalidateMappedMemoryRanges) \
    X(CreateCommandPool) X(DestroyCommandPool) X(ResetCommandPool) X(AllocateCommandBuffers) \
    X(BeginCommandBuffer) X(EndCommandBuffer) X(CmdCopyBuffer) X(CmdPipelineBarrier) \
    X(CreateFence) X(DestroyFence) X(ResetFences) X(QueueSubmit) X(WaitForFences)
#define WARP_VK_DECLARE(name) PFN_vk##name name=nullptr;
    WARP_VK_INSTANCE(WARP_VK_DECLARE)
    WARP_VK_DEVICE(WARP_VK_DECLARE)
#undef WARP_VK_DECLARE
    static void check(VkResult r,const char* operation) {
        if(r!=VK_SUCCESS)throw std::runtime_error(std::string(operation)+" VkResult "+std::to_string(int(r)));
    }
    void initialize() {
        if(!loader.load())throw std::runtime_error("Vulkan loader unavailable");
        getInstance=reinterpret_cast<PFN_vkGetInstanceProcAddr>(loader.resolve("vkGetInstanceProcAddr"));
        if(!getInstance)throw std::runtime_error("vkGetInstanceProcAddr unavailable");
        auto create=reinterpret_cast<PFN_vkCreateInstance>(getInstance(VK_NULL_HANDLE,"vkCreateInstance"));
        if(!create)throw std::runtime_error("vkCreateInstance unavailable");
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.pApplicationName="WARP memory benchmark";
        app.apiVersion=VK_API_VERSION_1_1;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;
        check(create(&ci,nullptr,&instance),"CreateInstance");
#define WARP_VK_LOAD_I(name) \
        name=reinterpret_cast<PFN_vk##name>(getInstance(instance,"vk" #name)); \
        if(!name)throw std::runtime_error("Missing vk" #name);
        WARP_VK_INSTANCE(WARP_VK_LOAD_I)
#undef WARP_VK_LOAD_I
        getDevice=GetDeviceProcAddr;
        uint32_t count=0;check(EnumeratePhysicalDevices(instance,&count,nullptr),"EnumeratePhysicalDevices");
        std::vector<VkPhysicalDevice> devices(count);
        check(EnumeratePhysicalDevices(instance,&count,devices.data()),"EnumeratePhysicalDevices");
        int best=-1;
        for(auto candidate:devices) {
            VkPhysicalDeviceProperties p{};GetPhysicalDeviceProperties(candidate,&p);
            const int score=p.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?3:
                p.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?2:
                p.deviceType==VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU?1:0;
            if(score>best && score>0 && p.apiVersion>=VK_API_VERSION_1_1) {
                best=score;physical=candidate;properties=p;
            }
        }
        if(!physical)throw std::runtime_error("No Vulkan GPU (CPU devices excluded)");
        GetPhysicalDeviceMemoryProperties(physical,&memory);
        uint32_t countQ=0;GetPhysicalDeviceQueueFamilyProperties(physical,&countQ,nullptr);
        std::vector<VkQueueFamilyProperties> families(countQ);
        GetPhysicalDeviceQueueFamilyProperties(physical,&countQ,families.data());
        uint32_t family=UINT32_MAX;
        for(uint32_t i=0;i<countQ;++i)if(families[i].queueCount&&(families[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)){family=i;break;}
        if(family==UINT32_MAX)throw std::runtime_error("No Vulkan graphics queue");
        float priority=1.f;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
        check(CreateDevice(physical,&di,nullptr,&device),"CreateDevice");
#define WARP_VK_LOAD_D(name) \
        name=reinterpret_cast<PFN_vk##name>(getDevice(device,"vk" #name)); \
        if(!name)throw std::runtime_error("Missing vk" #name);
        WARP_VK_DEVICE(WARP_VK_LOAD_D)
#undef WARP_VK_LOAD_D
        GetDeviceQueue(device,family,0,&queue);
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pi.queueFamilyIndex=family;
        check(CreateCommandPool(device,&pi,nullptr,&pool),"CreateCommandPool");
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool=pool;ai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ai.commandBufferCount=1;
        check(AllocateCommandBuffers(device,&ai,&command),"AllocateCommandBuffers");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(CreateFence(device,&fi,nullptr,&fence),"CreateFence");
    }
    void makeBuffer(Buffer& out,size_t bytes,bool host) {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};bi.size=bytes;
        bi.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        bi.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        check(CreateBuffer(device,&bi,nullptr,&out.buffer),"CreateBuffer");
        VkMemoryRequirements req{};GetBufferMemoryRequirements(device,out.buffer,&req);
        int selected=-1,score=-1;
        for(uint32_t i=0;i<memory.memoryTypeCount;++i) {
            if(!(req.memoryTypeBits&(1u<<i)))continue;
            const auto flags=memory.memoryTypes[i].propertyFlags;
            if(host && !(flags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))continue;
            if(!host && !(flags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))continue;
            const int s=host ? int(bool(flags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))*2+
                                 int(bool(flags&VK_MEMORY_PROPERTY_HOST_CACHED_BIT)):
                                 int(!(flags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT));
            if(s>score){selected=int(i);score=s;}
        }
        if(selected<0)throw std::runtime_error("Compatible Vulkan memory unavailable");
        const auto flags=memory.memoryTypes[selected].propertyFlags;
        out.coherent=bool(flags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        out.hostVisible=bool(flags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ai.allocationSize=req.size;ai.memoryTypeIndex=uint32_t(selected);
        check(AllocateMemory(device,&ai,nullptr,&out.allocation),"AllocateMemory");
        check(BindBufferMemory(device,out.buffer,out.allocation,0),"BindBufferMemory");
        if(host)check(MapMemory(device,out.allocation,0,VK_WHOLE_SIZE,0,&out.mapped),"MapMemory");
    }
    void hostSync(bool flush) {
        if(staging.coherent)return;
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};range.memory=staging.allocation;range.size=VK_WHOLE_SIZE;
        check(flush?FlushMappedMemoryRanges(device,1,&range):InvalidateMappedMemoryRanges(device,1,&range),
              flush?"FlushMappedMemoryRanges":"InvalidateMappedMemoryRanges");
    }
    void copy(const Buffer& from,const Buffer& to,size_t bytes) {
        check(ResetCommandPool(device,pool,0),"ResetCommandPool");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(BeginCommandBuffer(command,&begin),"BeginCommandBuffer");
        VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        before.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_HOST_WRITE_BIT;
        before.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        CmdPipelineBarrier(command,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT|VK_PIPELINE_STAGE_HOST_BIT,
                           VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&before,0,nullptr,0,nullptr);
        VkBufferCopy region{};region.size=bytes;CmdCopyBuffer(command,from.buffer,to.buffer,1,&region);
        VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        after.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        after.dstAccessMask=VK_ACCESS_HOST_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT;
        CmdPipelineBarrier(command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
                           0,1,&after,0,nullptr,0,nullptr);
        check(EndCommandBuffer(command),"EndCommandBuffer");
        check(ResetFences(device,1,&fence),"ResetFences");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&command;
        check(QueueSubmit(queue,1,&submit,fence),"QueueSubmit");
        check(WaitForFences(device,1,&fence,VK_TRUE,10000000000ull),"WaitForFences");
    }
    void clear(Buffer& x) {
        if(!device)return;
        if(x.mapped&&UnmapMemory)UnmapMemory(device,x.allocation);
        if(x.buffer&&DestroyBuffer)DestroyBuffer(device,x.buffer,nullptr);
        if(x.allocation&&FreeMemory)FreeMemory(device,x.allocation,nullptr);
        x={};
    }
    ~VulkanMemory() {
        if(device) {
            if(DeviceWaitIdle)DeviceWaitIdle(device);
            clear(a);clear(b);clear(staging);
            if(fence&&DestroyFence)DestroyFence(device,fence,nullptr);
            if(pool&&DestroyCommandPool)DestroyCommandPool(device,pool,nullptr);
            if(DestroyDevice)DestroyDevice(device,nullptr);
        }
        if(instance&&DestroyInstance)DestroyInstance(instance,nullptr);
    }
    QJsonObject run() {
        initialize();
        QJsonObject result{{"adapter",QString::fromUtf8(properties.deviceName)},
            {"timing","wall includes command recording, submit and fence"},{"rows",QJsonArray{}}};
        QJsonArray rows;
        for(size_t size:{4*MiB,64*MiB}) {
            makeBuffer(a,size,false);makeBuffer(b,size,false);makeBuffer(staging,size,true);
            result.insert("device_local_host_visible",a.hostVisible);
            result.insert("staging_coherent",staging.coherent);
            std::vector<uint8_t> host(size,91);
            copyBytes(static_cast<uint8_t*>(staging.mapped),host.data(),size);hostSync(true);copy(staging,a,size);
            auto transfer=[&](int direction) {
                const auto started=Clock::now();
                if(direction==1){copyBytes(static_cast<uint8_t*>(staging.mapped),host.data(),size);hostSync(true);}
                if(direction==0)copy(a,b,size);
                if(direction==1)copy(staging,a,size);
                if(direction==2){copy(a,staging,size);hostSync(false);
                    copyBytes(host.data(),static_cast<const uint8_t*>(staging.mapped),size);sink=host[size/2];}
                return Timing{elapsed(started),0};
            };
            rows.append(measure("gpu_device_copy",size,[&]{return transfer(0);}));
            rows.append(measure("host_to_gpu",size,[&]{return transfer(1);}));
            rows.append(measure("gpu_to_host",size,[&]{return transfer(2);}));
            clear(a);clear(b);clear(staging);
        }
        result.insert("rows",rows);return result;
    }
#undef WARP_VK_INSTANCE
#undef WARP_VK_DEVICE
};
#endif

template<class Work>
QJsonObject guarded(Work work) {
    try {return work();}
    catch(const std::exception& e){return {{"error",QString::fromUtf8(e.what())}};}
}
}
int runMemoryBenchmark(const QStringList& arguments) {
    const auto index=arguments.indexOf("--memory-benchmark");
    if(index<0||index+1>=arguments.size())return 2;
    QJsonObject report{{"schema",1},{"note","Payload GB/s uses decimal GB. CPU and GPU copies move a payload through two memory endpoints. Cache, driver and synchronization affect results."}};
    report.insert("cpu",guarded([]{return QJsonObject{{"rows",cpuMemory()}};}));
#ifdef _WIN32
    report.insert("dx11",guarded([]{D3DMemory bench;return bench.run();}));
#ifdef CSE_WARP_MEMORY_VULKAN
    report.insert("vulkan",guarded([]{VulkanMemory bench;return bench.run();}));
#else
    report.insert("vulkan",QJsonObject{{"error","Vulkan SDK unavailable at build time"}});
#endif
#else
    report.insert("dx11",QJsonObject{{"error","Windows required"}});
    report.insert("vulkan",QJsonObject{{"error","Unavailable"}});
#endif
    QSaveFile file(arguments[index+1]);
    if(!file.open(QIODevice::WriteOnly))return 3;
    const auto bytes=QJsonDocument(report).toJson(QJsonDocument::Indented);
    if(file.write(bytes)!=bytes.size()||!file.commit())return 3;
    return 0;
}
}
