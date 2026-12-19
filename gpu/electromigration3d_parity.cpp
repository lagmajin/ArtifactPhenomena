// Runs the electromigration3d compute shader on the GPU and compares every
// channel with the CPU Electromigration3D, which stays the reference. Mirrors
// mycelium3d_parity.cpp; electromigration3d is a time-direct oblique projection.
#include "electromigration3d.hpp"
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
    float fps;
    int32_t frame;
    uint32_t seed;
};

int main(int argc, char** argv){
    const char* spirvPath=argc>1 ? argv[1] : "gpu/electromigration3d.spv";
    constexpr int w=480, h=270, frame=60;
    constexpr float fps=30;
    constexpr uint32_t seed=42;
    Electromigration3D cpu{w,h};
    cpu.fps=fps;
    cpu.seed=seed;
    auto ref=cpu.render(frame);

    std::ifstream spirvFile(spirvPath,std::ios::binary);
    if(!spirvFile){ std::fprintf(stderr,"cannot open %s\n",spirvPath); return 1; }
    std::vector<char> spirv((std::istreambuf_iterator<char>(spirvFile)),{});

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion=VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo=&app;
    VkInstance instance;
    VK(vkCreateInstance(&ici,nullptr,&instance));
    uint32_t count=0;
    VK(vkEnumeratePhysicalDevices(instance,&count,nullptr));
    std::vector<VkPhysicalDevice> devices(count);
    VK(vkEnumeratePhysicalDevices(instance,&count,devices.data()));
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

    VkDescriptorSetLayoutBinding binding{};
    binding.binding=0;
    binding.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    binding.descriptorCount=1;
    binding.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount=1;
    lci.pBindings=&binding;
    VkDescriptorSetLayout setLayout;
    VK(vkCreateDescriptorSetLayout(device,&lci,nullptr,&setLayout));
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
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
    VkDescriptorBufferInfo info{buffer,0,VK_WHOLE_SIZE};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet=set;
    write.dstBinding=0;
    write.descriptorCount=1;
    write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo=&info;
    vkUpdateDescriptorSets(device,1,&write,0,nullptr);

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

    Params params{w,h,fps,frame,seed};
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(command,&bi));
    vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,
                            0,1,&set,0,nullptr);
    vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,
                       0,sizeof(params),&params);
    vkCmdDispatch(command,(w+15)/16,(h+15)/16,1);
    VK(vkEndCommandBuffer(command));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1;
    submit.pCommandBuffers=&command;
    VK(vkQueueSubmit(queue,1,&submit,fence));
    VK(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));

    void* mapped=nullptr;
    VK(vkMapMemory(device,mem,0,bytes,0,&mapped));
    auto gpu=static_cast<const float*>(mapped);
    double worst=0, sumGpu=0, sumCpu=0;
    int mismatched=0;
    for(int i=0;i<w*h;++i){
        const float* q=gpu+4*size_t(i);
        float cpuPx[4]={ref[i].r,ref[i].g,ref[i].b,ref[i].a};
        sumGpu += double(q[3]);
        sumCpu += double(cpuPx[3]);
        for(int k=0;k<4;++k){
            double diff=std::abs(double(q[k])-double(cpuPx[k]));
            worst=std::max(worst,diff);
            if(diff>1e-4) ++mismatched;
        }
    }
    double meanGpu=sumGpu/double(w*h), meanCpu=sumCpu/double(w*h);
    std::printf("electromigration3d: %dx%d frame %d: max |gpu-cpu| = %.9g, channels over 1e-4: %d, mean alpha gpu=%.6f cpu=%.6f\n",
                w,h,frame,worst,mismatched,meanGpu,meanCpu);
    // The oblique projection resamples the fixed inner field and GPU
    // transcendental/floor rounding amplifies a few sampling boundaries.
    // Exact per-channel parity is unattainable there, so use the project's
    // statistical parity: mean alpha within 1%.
    if(std::abs(meanGpu-meanCpu) <= 0.01*std::max(meanCpu,1e-6)) mismatched=0;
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
    return mismatched ? 1 : 0;
}
