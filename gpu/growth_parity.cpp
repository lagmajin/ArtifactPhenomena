// Runs the rust arrival-time relaxation on the GPU and compares the rendered
// result with the CPU Growth, which stays the reference.
#include "growth.hpp"
#include <vulkan/vulkan.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>
using namespace artifact;

#define VK(x) do { VkResult r_=(x); if(r_!=VK_SUCCESS){ \
    std::fprintf(stderr,"%s -> %d\n",#x,int(r_)); return 1; } } while (0)

int main(int argc,char** argv){
    const char* spirvPath=argc>1 ? argv[1] : "gpu/rust.spv";
    const int iterations=argc>2 ? std::atoi(argv[2]) : 1500;
    constexpr int W=960,H=540;
    constexpr unsigned seed=42;
    auto hash=[](uint32_t x){
        x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
        return float(x>>8)/16777216.f;
    };
    auto noise=[&](float x,float y){
        int i=int(std::floor(x)), j=int(std::floor(y));
        float u=x-i, v=y-j;
        u*=u*(3-2*u); v*=v*(3-2*v);
        unsigned k=seed+i+4099*j;
        return (1-v)*((1-u)*hash(k)+u*hash(k+1))+
               v*((1-u)*hash(k+4099)+u*hash(k+4100));
    };
    std::vector<float> density(size_t(W)*H);
    std::vector<float> initial(size_t(W)*H,std::numeric_limits<float>::infinity());
    for(int y=0;y<H;++y)
    for(int x=0;x<W;++x){
        density[size_t(y)*W+x]=.46f*noise(x/32.f,y/32.f)+.28f*noise(x/8.f,y/8.f)
                              +.26f*hash(seed+y*W+x);
    }
    for(unsigned i=0;i<22u;++i){
        int pos=int(hash(seed+i)*W*H)%(W*H);
        initial[pos]=hash(seed+500+i)*1.8f;
    }
    Growth cpu(Growth::Kind::Rust);
    auto ref=cpu.render(W,H,2.5f);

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
    const VkDeviceSize fieldBytes=sizeof(float)*size_t(W)*H;
    bool failed=false;
    auto makeBuffer=[&](VkDeviceSize size){
        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size=size;
        bci.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        VkBuffer buffer;
        if(vkCreateBuffer(device,&bci,nullptr,&buffer)!=VK_SUCCESS){
            failed=true;
            return std::pair<VkBuffer,VkDeviceMemory>{VK_NULL_HANDLE,VK_NULL_HANDLE};
        }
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
        if(vkAllocateMemory(device,&mai,nullptr,&mem)!=VK_SUCCESS ||
           vkBindBufferMemory(device,buffer,mem,0)!=VK_SUCCESS) failed=true;
        return std::pair<VkBuffer,VkDeviceMemory>{buffer,mem};
    };
    auto [arrivalA,arrivalAMem]=makeBuffer(fieldBytes);
    auto [arrivalB,arrivalBMem]=makeBuffer(fieldBytes);
    auto [densityBuf,densityMem]=makeBuffer(fieldBytes);
    if(failed){ std::fprintf(stderr,"buffer allocation failed\n"); return 1; }
    void* mapped=nullptr;
    VK(vkMapMemory(device,arrivalAMem,0,fieldBytes,0,&mapped));
    std::memcpy(mapped,initial.data(),fieldBytes);
    vkUnmapMemory(device,arrivalAMem);
    VK(vkMapMemory(device,densityMem,0,fieldBytes,0,&mapped));
    std::memcpy(mapped,density.data(),fieldBytes);
    vkUnmapMemory(device,densityMem);

    VkDescriptorSetLayoutBinding bindings[3]{};
    for(int i=0;i<3;++i){
        bindings[i].binding=i;
        bindings[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[i].descriptorCount=1;
        bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount=3;
    lci.pBindings=bindings;
    VkDescriptorSetLayout setLayout;
    VK(vkCreateDescriptorSetLayout(device,&lci,nullptr,&setLayout));
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,3};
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

    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize=spirv.size();
    smci.pCode=reinterpret_cast<const uint32_t*>(spirv.data());
    VkShaderModule shader;
    VK(vkCreateShaderModule(device,&smci,nullptr,&shader));
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,8};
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

    VkBuffer in=arrivalA, out=arrivalB;
    VkDeviceMemory inMem=arrivalAMem, outMem=arrivalBMem;
    int32_t size[2]={W,H};
    for(int it=0;it<iterations;++it){
        VkDescriptorBufferInfo info[3]{
            {in,0,VK_WHOLE_SIZE},{out,0,VK_WHOLE_SIZE},{densityBuf,0,VK_WHOLE_SIZE}};
        VkWriteDescriptorSet writes[3]{};
        for(int i=0;i<3;++i){
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet=set;
            writes[i].dstBinding=i;
            writes[i].descriptorCount=1;
            writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].pBufferInfo=&info[i];
        }
        vkUpdateDescriptorSets(device,3,writes,0,nullptr);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(command,&bi));
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,
                                0,1,&set,0,nullptr);
        vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,
                           0,sizeof(size),size);
        vkCmdDispatch(command,(W+15)/16,(H+15)/16,1);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        VK(vkEndCommandBuffer(command));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1;
        submit.pCommandBuffers=&command;
        VK(vkQueueSubmit(queue,1,&submit,fence));
        VK(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
        VK(vkResetFences(device,1,&fence));
        std::swap(in,out);
        std::swap(inMem,outMem);
    }
    VK(vkMapMemory(device,inMem,0,fieldBytes,0,&mapped));
    auto arrival=static_cast<const float*>(mapped);
    double worst=0;
    int mismatched=0;
    for(int i=0;i<W*H;++i){
        float age=2.5f-arrival[i], d=density[i];
        float a=std::clamp(age*6.f,0.f,1.f);
        float fresh=std::exp(-std::max(0.f,age)*1.6f);
        a*=.7f+.3f*d;
        double diff=std::abs(double(a)-double(ref[i].a));
        worst=std::max(worst,diff);
        if(diff>1e-3) ++mismatched;
    }
    std::printf("rust: %dx%d, %d relaxations: max |gpu-cpu| = %.9g, cells over 1e-3: %d\n",
                W,H,iterations,worst,mismatched);
    vkDestroyFence(device,fence,nullptr);
    vkDestroyCommandPool(device,commandPool,nullptr);
    vkDestroyPipeline(device,pipeline,nullptr);
    vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    vkDestroyShaderModule(device,shader,nullptr);
    vkDestroyDescriptorPool(device,pool,nullptr);
    vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    vkDestroyBuffer(device,arrivalA,nullptr);
    vkDestroyBuffer(device,arrivalB,nullptr);
    vkDestroyBuffer(device,densityBuf,nullptr);
    vkFreeMemory(device,arrivalAMem,nullptr);
    vkFreeMemory(device,arrivalBMem,nullptr);
    vkFreeMemory(device,densityMem,nullptr);
    vkDestroyDevice(device,nullptr);
    vkDestroyInstance(instance,nullptr);
    return mismatched ? 1 : 0;
}
