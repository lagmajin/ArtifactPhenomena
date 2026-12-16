// Runs the surface compute shader on the GPU and compares the shaded result
// with the CPU Surface, which stays the reference implementation.
#include "surface.hpp"
#include <vulkan/vulkan.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
using namespace artifact;

#define VK(x) do { VkResult r_=(x); if(r_!=VK_SUCCESS){ \
    std::fprintf(stderr,"%s -> %d\n",#x,int(r_)); return 1; } } while (0)

// Padded to 16 bytes to match the std430 vec4 in the shader.
struct Mass { float soap,cyan,gold,pad; };
struct Face { float u,v; };
struct Params { int32_t w,h; float strength; int32_t stage; };

int main(int argc,char** argv){
    const char* spirvPath=argc>1 ? argv[1] : "gpu/surface.spv";
    constexpr int w=64,h=48;
    const int steps=argc>2 ? std::atoi(argv[2]) : 12;
    const float strength=argc>3 ? float(std::atof(argv[3])) : .46f;
    auto random=[](unsigned i){
        i^=i>>16; i*=0x7feb352du; i^=i>>15; i*=0x846ca68bu; i^=i>>16;
        return float(i>>8)/16777216.f;
    };
    // Mirror the Surface constructor: stratified droplets with two dyes.
    std::vector<Mass> init(size_t(w)*h);
    int spacing=std::clamp(std::min(w,h)/4,12,180);
    for(int y=0;y<h;++y)
    for(int x=0;x<w;++x){
        int i=y*w+x;
        float a=.5f+.25f*std::sin(x*.14f+y*.067f+2*std::sin(y*.092f))
                     +.24f*std::cos(y*.12f-x*.08f);
        float dye=.10f+.17f*random(42u+i);
        init[i]={0,dye*a,dye*(1-a),0};
        for(int j=y/spacing-1;j<=y/spacing+1;j++)
        for(int k=x/spacing-1;k<=x/spacing+1;k++){
            unsigned id=42u+7u*(k+4099u*j);
            float dx=(x+.5f)/spacing-(k+.15f+.7f*random(id));
            float dy=(y+.5f)/spacing-(j+.15f+.7f*random(id+1));
            float d2=dx*dx+dy*dy;
            if(d2>.24f) continue;
            float concentration=std::exp(-d2*(24+48*random(id+2)));
            init[i].soap+=concentration*(.4f+random(id+3));
        }
    }
    // CPU reference: one substep per frame so any step count can be compared.
    Surface cpu(w,h,42,1,strength);
    auto ref=cpu.render(steps);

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
    const VkDeviceSize massBytes=sizeof(Mass)*size_t(w)*h;
    const VkDeviceSize floatBytes=sizeof(float)*size_t(w)*h;
    const VkDeviceSize faceBytes=sizeof(Face)*size_t(w)*h;
    auto [massA,massAMem]=makeBuffer(massBytes);
    auto [massB,massBMem]=makeBuffer(massBytes);
    auto [vel,velMem]=makeBuffer(faceBytes);
    auto [depth,depthMem]=makeBuffer(floatBytes);
    auto [pressure,pressureMem]=makeBuffer(floatBytes);
    auto [pressure2,pressure2Mem]=makeBuffer(floatBytes);
    auto [divergence,divergenceMem]=makeBuffer(floatBytes);
    if(failed){ std::fprintf(stderr,"buffer allocation failed\n"); return 1; }
    void* mapped=nullptr;
    VK(vkMapMemory(device,massAMem,0,massBytes,0,&mapped));
    std::memcpy(mapped,init.data(),massBytes);
    vkUnmapMemory(device,massAMem);
    VK(vkMapMemory(device,depthMem,0,floatBytes,0,&mapped));
    for(int i=0;i<w*h;++i) static_cast<float*>(mapped)[i]=1.f;
    vkUnmapMemory(device,depthMem);
    // The CPU starts with zero face velocities.
    VK(vkMapMemory(device,velMem,0,faceBytes,0,&mapped));
    std::memset(mapped,0,faceBytes);
    vkUnmapMemory(device,velMem);

    VkDescriptorSetLayoutBinding bindings[7]{};
    for(int i=0;i<7;++i){
        bindings[i].binding=i;
        bindings[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[i].descriptorCount=1;
        bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount=7;
    lci.pBindings=bindings;
    VkDescriptorSetLayout setLayout;
    VK(vkCreateDescriptorSetLayout(device,&lci,nullptr,&setLayout));
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,7};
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

    VkBuffer massIn=massA, massOut=massB, pressureIn=pressure, pressureOut=pressure2;
    VkDeviceMemory massInMem=massAMem, massOutMem=massBMem;
    VkDeviceMemory pressureInMem=pressureMem, pressureOutMem=pressure2Mem;
    Params params{w,h,strength,0};
    auto dispatch=[&](int stage,VkBuffer src,VkBuffer dst,VkBuffer prs,VkBuffer pnx){
        VkDescriptorBufferInfo info[7]{
            {src,0,VK_WHOLE_SIZE},{dst,0,VK_WHOLE_SIZE},{vel,0,VK_WHOLE_SIZE},
            {depth,0,VK_WHOLE_SIZE},{prs,0,VK_WHOLE_SIZE},{pnx,0,VK_WHOLE_SIZE},
            {divergence,0,VK_WHOLE_SIZE}};
        VkWriteDescriptorSet writes[7]{};
        for(int i=0;i<7;++i){
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet=set;
            writes[i].dstBinding=i;
            writes[i].descriptorCount=1;
            writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].pBufferInfo=&info[i];
        }
        vkUpdateDescriptorSets(device,7,writes,0,nullptr);
        params.stage=stage;
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        if(vkBeginCommandBuffer(command,&bi)!=VK_SUCCESS) return false;
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,
                                0,1,&set,0,nullptr);
        vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,
                           0,sizeof(params),&params);
        vkCmdDispatch(command,(w+15)/16,(h+15)/16,1);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,nullptr,0,nullptr);
        if(vkEndCommandBuffer(command)!=VK_SUCCESS) return false;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1;
        submit.pCommandBuffers=&command;
        if(vkQueueSubmit(queue,1,&submit,fence)!=VK_SUCCESS) return false;
        if(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX)!=VK_SUCCESS) return false;
        vkResetFences(device,1,&fence);
        return true;
    };
    for(int step=0;step<steps;++step){
        if(!dispatch(0,massIn,massOut,pressureIn,pressureOut)) return 1;
        if(!dispatch(4,massIn,massOut,pressureIn,pressureOut)) return 1;
        // The CPU restarts the pressure solve from zero every step.
        VK(vkMapMemory(device,pressureInMem,0,floatBytes,0,&mapped));
        std::memset(mapped,0,floatBytes);
        vkUnmapMemory(device,pressureInMem);
        for(int it=0;it<12;++it){
            if(!dispatch(1,massIn,massOut,pressureIn,pressureOut)) return 1;
            std::swap(pressureIn,pressureOut);
            std::swap(pressureInMem,pressureOutMem);
        }
        if(!dispatch(2,massIn,massOut,pressureIn,pressureOut)) return 1;
        if(!dispatch(3,massIn,massOut,pressureIn,pressureOut)) return 1;
        std::swap(massIn,massOut);
        std::swap(massInMem,massOutMem);
    }
    // Shade the final mass with the CPU formula.
    VK(vkMapMemory(device,massInMem,0,massBytes,0,&mapped));
    auto masses=static_cast<const Mass*>(mapped);
    VK(vkMapMemory(device,depthMem,0,floatBytes,0,&mapped));
    auto depths=static_cast<const float*>(mapped);
    (void)depths;
    double worst=0;
    int mismatched=0;
    for(int i=0;i<w*h;++i){
        float sum=masses[i].cyan+masses[i].gold;
        float t=sum>0 ? masses[i].cyan/sum : 0;
        float a=1-std::exp(-1.8f*sum);
        a=std::clamp(a*(.75f+.25f*depths[i]),0.f,1.f);
        double diff=std::abs(double(a)-double(ref[i].a));
        worst=std::max(worst,diff);
        if(diff>1e-5) ++mismatched;
    }
    auto totals=cpu.totals();
    double sums[3]{0,0,0};
    for(int i=0;i<w*h;++i){
        sums[0]+=masses[i].soap;
        sums[1]+=masses[i].cyan;
        sums[2]+=masses[i].gold;
    }
    std::printf("mass gpu=%.9g/%.9g/%.9g cpu=%.9g/%.9g/%.9g\n",
                sums[0],sums[1],sums[2],totals[0],totals[1],totals[2]);
    std::printf("surface: grid %dx%d, %d steps: max |gpu-cpu| = %.9g, cells over 1e-5: %d\n",
                w,h,steps,worst,mismatched);
    vkDestroyFence(device,fence,nullptr);
    vkDestroyCommandPool(device,commandPool,nullptr);
    vkDestroyPipeline(device,pipeline,nullptr);
    vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    vkDestroyShaderModule(device,shader,nullptr);
    vkDestroyDescriptorPool(device,pool,nullptr);
    vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    vkDestroyDevice(device,nullptr);
    vkDestroyInstance(instance,nullptr);
    return mismatched ? 1 : 0;
}
