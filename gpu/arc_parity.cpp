// Runs the arc potential relaxation on the GPU while the tree selection stays
// sequential on the host, then compares the rendered result with the CPU
// Growth. The CPU uses sequential SOR, so the trees can differ; the comparison
// is statistical (mean opacity and covered area).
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

int main(int argc, char** argv){
    const char* spirvPath=argc>1 ? argv[1] : "gpu/arc.spv";
    constexpr int CW=128, CH=72;   // coarse lattice used by Growth::arc
    constexpr int W=960, H=540;    // reference-resolution fields
    constexpr unsigned seed=42;
    auto hash=[](uint32_t x){
        x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
        return float(x>>8)/16777216.f;
    };
    std::vector<unsigned char> cell(size_t(CW)*CH,0);
    std::vector<float> phi(size_t(CW)*CH,0);
    auto at=[&](int x,int y){ return y*CW+x; };
    for(int x=CW/2-6;x<=CW/2+6;++x){ cell[at(x,0)]=2; phi[at(x,0)]=1; }
    for(int x=0;x<CW;++x) cell[at(x,CH-1)]=2;
    for(int y=0;y<CH;++y){ cell[at(0,y)]=2; cell[at(CW-1,y)]=2; }
    unsigned k=seed;
    auto rnd=[&](){ return hash(++k); };
    struct Reached { int x,y; float t; };
    std::vector<Reached> reached{{CW/2,2,0}};
    cell[at(CW/2,2)]=1;
    phi[at(CW/2,2)]=1;
    std::vector<int> stamp(size_t(CW)*CH,-1);
    int tag=0;
    constexpr int steps=180, picks=3;
    constexpr float eta=1.f;
    auto weight=[&](int j){ return std::pow(std::max(phi[j],1e-4f),eta); };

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
    const VkDeviceSize fieldBytes=sizeof(float)*size_t(CW)*CH;
    const VkDeviceSize maskBytes=sizeof(uint32_t)*size_t(CW)*CH;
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
    auto [phiA,phiAMem]=makeBuffer(fieldBytes);
    auto [phiB,phiBMem]=makeBuffer(fieldBytes);
    auto [maskBuf,maskMem]=makeBuffer(maskBytes);
    if(failed){ std::fprintf(stderr,"buffer allocation failed\n"); return 1; }
    void* mapped=nullptr;
    VK(vkMapMemory(device,phiAMem,0,fieldBytes,0,&mapped));
    std::memcpy(mapped,phi.data(),fieldBytes);
    vkUnmapMemory(device,phiAMem);
    std::vector<uint32_t> mask(size_t(CW)*CH,0);
    for(size_t i=0;i<mask.size();++i) mask[i]=cell[i]!=0 ? 1u : 0u;
    VK(vkMapMemory(device,maskMem,0,maskBytes,0,&mapped));
    std::memcpy(mapped,mask.data(),maskBytes);
    vkUnmapMemory(device,maskMem);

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
    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,6};
    VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pci.maxSets=2;
    pci.poolSizeCount=1;
    pci.pPoolSizes=&poolSize;
    VkDescriptorPool pool;
    VK(vkCreateDescriptorPool(device,&pci,nullptr,&pool));
    VkDescriptorSetLayout layouts[2]{setLayout,setLayout};
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool=pool;
    dai.descriptorSetCount=2;
    dai.pSetLayouts=layouts;
    VkDescriptorSet sets[2];
    VK(vkAllocateDescriptorSets(device,&dai,sets));
    for(int s=0;s<2;++s){
        VkDescriptorBufferInfo info[3]{
            {s==0?phiA:phiB,0,VK_WHOLE_SIZE},
            {s==0?phiB:phiA,0,VK_WHOLE_SIZE},
            {maskBuf,0,VK_WHOLE_SIZE}};
        VkWriteDescriptorSet writes[3]{};
        for(int i=0;i<3;++i){
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet=sets[s];
            writes[i].dstBinding=i;
            writes[i].descriptorCount=1;
            writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].pBufferInfo=&info[i];
        }
        vkUpdateDescriptorSets(device,3,writes,0,nullptr);
    }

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

    int32_t size[2]={CW,CH};
    // An even sweep count leaves the field in phiA.
    auto relax=[&](int sweeps){
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        if(vkBeginCommandBuffer(command,&bi)!=VK_SUCCESS) return false;
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,
                           0,sizeof(size),size);
        for(int s=0;s<sweeps;++s){
            vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipelineLayout,
                                    0,1,&sets[s%2],0,nullptr);
            vkCmdDispatch(command,(CW+15)/16,(CH+15)/16,1);
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
            barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
            vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,
                                 0,nullptr,0,nullptr);
        }
        if(vkEndCommandBuffer(command)!=VK_SUCCESS) return false;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1;
        submit.pCommandBuffers=&command;
        if(vkQueueSubmit(queue,1,&submit,fence)!=VK_SUCCESS) return false;
        if(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX)!=VK_SUCCESS) return false;
        vkResetFences(device,1,&fence);
        return true;
    };
    auto readPhi=[&](){
        VK(vkMapMemory(device,phiAMem,0,fieldBytes,0,&mapped));
        std::memcpy(phi.data(),mapped,fieldBytes);
        vkUnmapMemory(device,phiAMem);
        return 0;
    };
    auto uploadPhi=[&](){
        VK(vkMapMemory(device,phiAMem,0,fieldBytes,0,&mapped));
        std::memcpy(mapped,phi.data(),fieldBytes);
        vkUnmapMemory(device,phiAMem);
        return 0;
    };
    auto uploadMask=[&](){
        for(size_t i=0;i<mask.size();++i) mask[i]=cell[i]!=0 ? 1u : 0u;
        VK(vkMapMemory(device,maskMem,0,maskBytes,0,&mapped));
        std::memcpy(mapped,mask.data(),maskBytes);
        vkUnmapMemory(device,maskMem);
        return 0;
    };

    if(!relax(6000)) return 1;
    for(int step=0;step<steps;++step){
        if(!relax(step ? 150 : 0)) return 1;
        if(readPhi()) return 1;
        for(int pick=0;pick<picks;++pick){
            std::vector<int> candidates;
            ++tag;
            for(auto& p:reached){
                const int dx[4]={1,-1,0,0}, dy[4]={0,0,1,-1};
                for(int n=0;n<4;++n){
                    int nx=p.x+dx[n], ny=p.y+dy[n];
                    if(nx<1 || nx>=CW-1 || ny<1 || ny>=CH-1) continue;
                    int j=at(nx,ny);
                    if(cell[j]!=0 || stamp[j]==tag) continue;
                    stamp[j]=tag;
                    candidates.push_back(j);
                }
            }
            if(candidates.empty()) break;
            int chosen=candidates.back();
            if(rnd()<.30f){
                chosen=candidates[std::min(size_t(rnd()*candidates.size()),
                                           candidates.size()-1)];
            } else {
                double total=0;
                for(int j:candidates) total+=weight(j);
                double r=rnd()*total;
                for(int j:candidates){
                    r-=weight(j);
                    if(r<=0){ chosen=j; break; }
                }
            }
            cell[chosen]=1;
            phi[chosen]=1;
            reached.push_back({chosen%CW,chosen/CW,float(step+1)/steps*2.8f});
        }
        if(uploadPhi() || uploadMask()) return 1;
    }

    // Paint the tree and render it exactly as Growth does.
    std::vector<float> density(size_t(W)*H,0), arrival(size_t(W)*H,
                                                      std::numeric_limits<float>::infinity());
    float scale=float(W)/CW;
    int reach=int(std::ceil(scale*3.f));
    for(auto& p:reached){
        float cx=(p.x+.5f)*scale, cy=(p.y+.5f)*float(H)/CH;
        for(int y=std::max(0,int(cy)-reach);y<std::min(H,int(cy)+reach+1);++y)
        for(int x=std::max(0,int(cx)-reach);x<std::min(W,int(cx)+reach+1);++x){
            float d=std::hypot(x+.5f-cx,y+.5f-cy)/scale;
            float value=std::exp(-d*d/3.5f);
            int index=y*W+x;
            if(value>density[index]){ density[index]=value; arrival[index]=p.t; }
        }
    }
    Growth cpu(Growth::Kind::Arc);
    auto ref=cpu.render(W,H,2.5f);
    double sumGpu=0, sumCpu=0;
    int coveredGpu=0, coveredCpu=0;
    for(int i=0;i<W*H;++i){
        float age=2.5f-arrival[i], d=density[i];
        float a=std::clamp(age*6.f,0.f,1.f);
        a*=d*(.54f+.46f*std::exp(-std::max(0.f,age)*4.f));
        sumGpu+=a;
        sumCpu+=ref[i].a;
        coveredGpu+=a>.05f;
        coveredCpu+=ref[i].a>.05f;
    }
    sumGpu/=double(W)*H;
    sumCpu/=double(W)*H;
    std::printf("arc: %d steps, %zu tree cells: mean alpha gpu=%.6f cpu=%.6f, "
                "covered gpu=%d cpu=%d\n",
                steps, reached.size(), sumGpu, sumCpu, coveredGpu, coveredCpu);
    // Statistical parity: both the mean opacity and the covered area must
    // stay within half to double the CPU values.
    double ratio=sumCpu>0 ? sumGpu/sumCpu : 0;
    double areaRatio=coveredCpu ? double(coveredGpu)/coveredCpu : 0;
    bool ok=ratio>.5 && ratio<2. && areaRatio>.5 && areaRatio<2.;
    std::printf("arc: opacity ratio %.3f, area ratio %.3f -> %s\n",
                ratio, areaRatio, ok ? "pass" : "fail");
    vkDestroyFence(device,fence,nullptr);
    vkDestroyCommandPool(device,commandPool,nullptr);
    vkDestroyPipeline(device,pipeline,nullptr);
    vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    vkDestroyShaderModule(device,shader,nullptr);
    vkDestroyDescriptorPool(device,pool,nullptr);
    vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    vkDestroyDevice(device,nullptr);
    vkDestroyInstance(instance,nullptr);
    return ok ? 0 : 1;
}
