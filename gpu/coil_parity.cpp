// Runs the coil compute shader on the GPU and compares every channel with the
// CPU Coil, which stays the reference.
#include "coil.hpp"
#include <vulkan/vulkan.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
using namespace artifact;

#define VK(x) do { VkResult r_=(x); if(r_!=VK_SUCCESS){ \
    std::fprintf(stderr,"%s -> %d\n",#x,int(r_)); return 1; } } while (0)

struct Params {
    int32_t w, h;
    int32_t stage, count;
    float seconds, step, start;
    float speed, gravity, flow, turnsPerSecond, belt;
};

int main(int argc, char** argv){
    const char* spirvPath=argc>1 ? argv[1] : "gpu/coil.spv";
    constexpr int w=480, h=270;
    constexpr float seconds=4;
    Coil jet;
    auto ref=jet.render(w,h,seconds);
    // The sample schedule, exactly as Coil::render builds it.
    const float fall=jet.flight();
    const float step=1.f/(h*(jet.speed+jet.gravity*fall+jet.belt+2)*2);
    const float start=std::max(0.f,seconds-10.f);
    const int count=int(std::ceil((seconds-start)/step));

    std::ifstream spirvFile(spirvPath,std::ios::binary);
    if(!spirvFile){ std::fprintf(stderr,"cannot open %s\n",spirvPath); return 1; }
    std::vector<char> spirv((std::istreambuf_iterator<char>(spirvFile)),{});

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo=&app;
    VkInstance instance;
    VK(vkCreateInstance(&ici,nullptr,&instance));
    uint32_t deviceCount=0;
    VK(vkEnumeratePhysicalDevices(instance,&deviceCount,nullptr));
    std::vector<VkPhysicalDevice> devices(deviceCount);
    VK(vkEnumeratePhysicalDevices(instance,&deviceCount,devices.data()));
    VkPhysicalDevice physical=devices[0];
    uint32_t families=0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical,&families,nullptr);
    std::vector<VkQueueFamilyProperties> familyProps(families);
    vkGetPhysicalDeviceQueueFamilyProperties(physical,&families,familyProps.data());
    uint32_t family=UINT32_MAX;
    for(uint32_t i=0;i<families;++i)
        if(familyProps[i].queueFlags&VK_QUEUE_COMPUTE_BIT){ family=i; break; }
    if(family==UINT32_MAX){ std::fprintf(stderr,"no compute queue\n"); return 1; }
    float priority=1;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex=family;
    qci.queueCount=1;
    qci.pQueuePriorities=&priority;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount=1;
    dci.pQueueCreateInfos=&qci;
    VkDevice device;
    VK(vkCreateDevice(physical,&dci,nullptr,&device));
    VkQueue queue;
    vkGetDeviceQueue(device,family,0,&queue);

    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(physical,&memory);
    const VkDeviceSize bytes=sizeof(float)*4*size_t(w)*h;
    const VkDeviceSize depthBytes=sizeof(uint32_t)*size_t(w)*h;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size=bytes;
    bci.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VkBuffer buffer;
    VK(vkCreateBuffer(device,&bci,nullptr,&buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device,buffer,&req);
    uint32_t type=0;
    for(uint32_t i=0;i<memory.memoryTypeCount;++i){
        const auto flags=memory.memoryTypes[i].propertyFlags;
        if((req.memoryTypeBits&(1u<<i)) &&
           (flags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
           (flags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)){ type=i; break; }
    }
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize=req.size;
    mai.memoryTypeIndex=type;
    VkDeviceMemory mem;
    VK(vkAllocateMemory(device,&mai,nullptr,&mem));
    VK(vkBindBufferMemory(device,buffer,mem,0));
    VkBufferCreateInfo depthBci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    depthBci.size=depthBytes;
    depthBci.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VkBuffer depthBuf;
    VK(vkCreateBuffer(device,&depthBci,nullptr,&depthBuf));
    VkMemoryRequirements depthReq;
    vkGetBufferMemoryRequirements(device,depthBuf,&depthReq);
    VkMemoryAllocateInfo depthMai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    depthMai.allocationSize=depthReq.size;
    depthMai.memoryTypeIndex=type;
    VkDeviceMemory depthMem;
    VK(vkAllocateMemory(device,&depthMai,nullptr,&depthMem));
    VK(vkBindBufferMemory(device,depthBuf,depthMem,0));
    // The CPU starts its depth buffer at -100 and packs keys the same way.
    {
        auto pack=[](float z){
            uint32_t b;
            std::memcpy(&b,&z,4);
            return (b&0x80000000u) ? ~b : (b|0x80000000u);
        };
        std::vector<uint32_t> keys(size_t(w)*h,pack(-100.f));
        void* depthMapped=nullptr;
        VK(vkMapMemory(device,depthMem,0,depthBytes,0,&depthMapped));
        std::memcpy(depthMapped,keys.data(),depthBytes);
        vkUnmapMemory(device,depthMem);
    }
    // The CPU payload starts empty (radius 0 means "no sample here").
    {
        void* payloadMapped=nullptr;
        VK(vkMapMemory(device,mem,0,bytes,0,&payloadMapped));
        std::memset(payloadMapped,0,bytes);
        vkUnmapMemory(device,mem);
    }

    VkDescriptorSetLayoutBinding binding{};
    binding.binding=0;
    binding.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    binding.descriptorCount=1;
    binding.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
    binding.binding=1;
    VkDescriptorSetLayoutBinding bindings[2]{binding,binding};
    bindings[0].binding=0;
    bindings[1].binding=1;
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount=2;
    lci.pBindings=bindings;
    VkDescriptorSetLayout setLayout;
    VK(vkCreateDescriptorSetLayout(device,&lci,nullptr,&setLayout));
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
    VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pci.maxSets=1;
    pci.poolSizeCount=1;
    pci.pPoolSizes=&poolSize;
    VkDescriptorPool pool;
    VK(vkCreateDescriptorPool(device,&pci,nullptr,&pool));
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool=pool;
    dai.descriptorSetCount=1;
    dai.pSetLayouts=&setLayout;
    VkDescriptorSet set;
    VK(vkAllocateDescriptorSets(device,&dai,&set));
    VkDescriptorBufferInfo info[2]{{depthBuf,0,VK_WHOLE_SIZE},
                                   {buffer,0,VK_WHOLE_SIZE}};
    VkWriteDescriptorSet write[2]{};
    for(int i=0;i<2;++i){
        write[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write[i].dstSet=set;
        write[i].dstBinding=i;
        write[i].descriptorCount=1;
        write[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write[i].pBufferInfo=&info[i];
    }
    vkUpdateDescriptorSets(device,2,write,0,nullptr);

    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize=spirv.size();
    smci.pCode=reinterpret_cast<const uint32_t*>(spirv.data());
    VkShaderModule shader;
    VK(vkCreateShaderModule(device,&smci,nullptr,&shader));
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Params)};
    VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plci.setLayoutCount=1;
    plci.pSetLayouts=&setLayout;
    plci.pushConstantRangeCount=1;
    plci.pPushConstantRanges=&range;
    VkPipelineLayout pipelineLayout;
    VK(vkCreatePipelineLayout(device,&plci,nullptr,&pipelineLayout));
    VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpci.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    cpci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
    cpci.stage.module=shader;
    cpci.stage.pName="main";
    cpci.layout=pipelineLayout;
    VkPipeline pipeline;
    VK(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cpci,nullptr,&pipeline));
    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.queueFamilyIndex=family;
    VkCommandPool commandPool;
    VK(vkCreateCommandPool(device,&cpi,nullptr,&commandPool));
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbai.commandPool=commandPool;
    cbai.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount=1;
    VkCommandBuffer command;
    VK(vkAllocateCommandBuffers(device,&cbai,&command));
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence;
    VK(vkCreateFence(device,&fci,nullptr,&fence));

    Params params{w,h,0,count,seconds,step,start,
                  jet.speed,jet.gravity,jet.flow,jet.turnsPerSecond,jet.belt};
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(command,&bi));
    vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,
                            0,1,&set,0,nullptr);
    // Stage 0 and 1 walk the samples, stage 2 the pixels.
    uint32_t samples=uint32_t(count)+1;
    for(int stage=0;stage<3;++stage){
        params.stage=stage;
        vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,
                           0,sizeof(params),&params);
        if(stage<2) vkCmdDispatch(command,(samples+63)/64,1,1);
        else vkCmdDispatch(command,(uint32_t(w)*uint32_t(h)+63)/64,1,1);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
    }
    VK(vkEndCommandBuffer(command));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1;
    submit.pCommandBuffers=&command;
    VK(vkQueueSubmit(queue,1,&submit,fence));
    VK(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));

    void* mapped=nullptr;
    VK(vkMapMemory(device,mem,0,bytes,0,&mapped));
    auto gpu=static_cast<const float*>(mapped);
    double worst=0;
    int mismatched=0;
    for(int i=0;i<w*h;++i){
        const float* q=gpu+4*size_t(i);
        float cpu[4]={ref[i].r,ref[i].g,ref[i].b,ref[i].a};
        for(int k=0;k<4;++k){
            double diff=std::abs(double(q[k])-double(cpu[k]));
            worst=std::max(worst,diff);
            if(diff>1e-4) ++mismatched;
        }
    }
    // Depth ties and rounding can flip which sample wins a pixel, so a small
    // fraction of channels may differ even though both follow the same rules.
    const int limit=int(4*size_t(w)*h/1000);
    std::printf("coil: %dx%d at %.1fs (%d samples): max |gpu-cpu| = %.9g, "
                "channels over 1e-4: %d (limit %d)\n",
                w,h,seconds,count+1,worst,mismatched,limit);
    vkUnmapMemory(device,mem);
    vkDestroyFence(device,fence,nullptr);
    vkDestroyCommandPool(device,commandPool,nullptr);
    vkDestroyPipeline(device,pipeline,nullptr);
    vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    vkDestroyShaderModule(device,shader,nullptr);
    vkDestroyDescriptorPool(device,pool,nullptr);
    vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    vkDestroyBuffer(device,buffer,nullptr);
    vkFreeMemory(device,mem,nullptr);
    vkDestroyDevice(device,nullptr);
    vkDestroyInstance(instance,nullptr);
    return mismatched>limit ? 1 : 0;
}
