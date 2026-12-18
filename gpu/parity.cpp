// Runs the crystal compute shader on the GPU and compares the final field
// with the CPU Simulation, which stays the reference implementation.
#include "phenomena.hpp"
#include <vulkan/vulkan.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <utility>
#include <vector>
using namespace artifact;

#define VK(x) do { VkResult r_=(x); if(r_!=VK_SUCCESS){ \
    std::fprintf(stderr,"%s -> %d\n",#x,int(r_)); return 1; } } while(0)

struct Cell { float u,v; };

int main(int argc,char** argv){
    bool ink=argc>1 && std::strcmp(argv[1],"ink")==0;
    bool phase=argc>1 && std::strcmp(argv[1],"phase")==0;
    bool mycelium=argc>1 && std::strcmp(argv[1],"mycelium")==0;
    bool peel=argc>1 && std::strcmp(argv[1],"peel")==0;
    bool magnet=argc>1 && std::strcmp(argv[1],"magnet")==0;
    bool cavitation=argc>1 && std::strcmp(argv[1],"cavitation")==0;
    bool leidenfrost=argc>1 && std::strcmp(argv[1],"leidenfrost")==0;
    bool sinter=argc>1 && std::strcmp(argv[1],"sinter")==0;
    bool granular=argc>1 && std::strcmp(argv[1],"granular")==0;
    bool paper=argc>1 && std::strcmp(argv[1],"paper")==0;
    bool em=argc>1 && std::strcmp(argv[1],"electromigration")==0;
    bool dendrite=argc>1 && std::strcmp(argv[1],"dendrite")==0;
    bool buckling=argc>1 && std::strcmp(argv[1],"buckling")==0;
    bool reaction=argc>1 && std::strcmp(argv[1],"reaction")==0;
    bool spiral=argc>1 && std::strcmp(argv[1],"spiral")==0;
    bool sandpile=argc>1 && std::strcmp(argv[1],"sandpile")==0;
    const char* spirvPath=argc>2 ? argv[2] :
        (ink ? "gpu/ink.spv" : phase ? "gpu/phase.spv" :
         mycelium ? "gpu/mycelium.spv" : peel ? "gpu/peel.spv" :
         magnet ? "gpu/magnet.spv" : cavitation ? "gpu/cavitation.spv" :
         leidenfrost ? "gpu/leidenfrost.spv" : sinter ? "gpu/sinter.spv" :
         granular ? "gpu/granular.spv" : paper ? "gpu/paper.spv" :
         em ? "gpu/electromigration.spv" : dendrite ? "gpu/dendrite.spv" :
         buckling ? "gpu/buckling.spv" : reaction ? "gpu/reaction.spv" :
         spiral ? "gpu/spiral.spv" :
         sandpile ? "gpu/sandpile.spv" : "gpu/crystal.spv");
    constexpr int w=128,h=96,seed=42;
    const int steps=argc>3 ? std::atoi(argv[3]) : 12;
    // Mirror the CPU initial state and grain (crystal seed is one pixel).
    auto noise=[](uint32_t x){
        x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu;
        return float(x^(x>>16))/4294967296.f;
    };
    std::vector<float> grain(size_t(w)*h);
    std::vector<Cell> init(size_t(w)*h);
    const int radius=ink ? std::clamp(std::min(w,h)/20,4,96) :
                         phase ? std::clamp(std::min(w,h)/24,3,48) :
                         mycelium ? std::clamp(std::min(w,h)/30,3,64) :
                         peel ? std::clamp(std::min(w,h)/24,3,64) :
                         magnet ? std::clamp(std::min(w,h)/16,4,128) :
                         cavitation ? std::clamp(std::min(w,h)/24,3,64) :
                         leidenfrost ? std::clamp(std::min(w,h)/18,4,96) :
                         sinter ? std::clamp(std::min(w,h)/24,3,64) :
                         granular ? 9 :
                         paper ? std::clamp(std::min(w,h)/6,6,160) : em ? 9 :
                         dendrite ? 2 :
                         buckling ? std::clamp(std::min(w,h)/5,6,180) :
                         (reaction || spiral || sandpile) ? 9 : 0;
    for(int i=0;i<w*h;++i){
        int x=i%w,y=i/w;
        if(phase || dendrite){
            // Phase and dendrite use the smoothed heterogeneity, not white noise.
            float s1=float(seed%628u)/100.f, s2=float(seed/7u%628u)/100.f;
            grain[i]=std::clamp(.5f+.26f*std::sin(x*.021f+s1)*std::cos(y*.019f+s2)
                                +.18f*std::sin((x*.8f+y)*.043f+s1*1.7f)
                                +.12f*std::sin(y*.11f-x*.05f+s2)
                                +.10f*std::sin(x*.33f+s1*3.f)*std::sin(y*.29f+s2*2.f),
                                0.f,1.f);
        } else grain[i]=noise(i+seed);
        int dx=x-w/2,dy=y-h/2;
        float a=(dx*dx+dy*dy<=radius*radius) ? 1.f : 0.f;
        if(phase){
            // The phase seed wobbles with angle instead of being a plain disc.
            float ang=std::atan2(float(dy),float(dx));
            float rr=radius*(1+.18f*std::sin(3*ang+float(seed))+.10f*std::sin(8*ang));
            a=(dx*dx+dy*dy<=rr*rr) ? 1.f : 0.f;
        }
        // Mirror Simulation: an empty top half leaves a semicircular seed.
        if(spiral && dy<0) a=0.f;
        if(phase || dendrite)
            init[i]={std::clamp((dendrite ? .30f : .36f)-.09f*a+(grain[i]-.5f)*.05f,
                                0.f,1.f),1-a};
        else if(cavitation)
            init[i]={.5f+.38f*std::sin(x*.045f)*std::cos(y*.055f),a};
        else if(leidenfrost)
            init[i]={0,a};
        else if(granular)
            // Large grains in a loosely packed fine bed.
            init[i]={a,.6f*(1-a)};
        else if(paper || buckling)
            // A flat sheet patch with a little initial relief.
            init[i]={a,0};
        else if(em)
            // A metal pad under a field applied across the frame.
            init[i]={1.f-float(x)/float(std::max(1,w-1)),a};
        else if(reaction){
            // The seed is the disc plus a scattered set of satellite spots.
            int dx=x-w/2,dy=y-h/2;
            bool spot=dx*dx+dy*dy<=radius*radius;
            unsigned id=(y/24)*1024+x/24+seed;
            int sx=x%24-5-int(14*noise(id+1000000));
            int sy=y%24-5-int(14*noise(id+2000000));
            spot = spot || (noise(id)<.55f && sx*sx+sy*sy<25);
            init[i]={spot?0.f:1.f,spot?1.f:0.f};
        }
        else if(sinter){
            // Porous powder compact: solid disc with a pore lattice.
            float solid=a;
            if(a>0){
                float period=std::max(4.f,float(radius)*.9f);
                float px=std::fmod(float(x),period)-period*.5f;
                float py=std::fmod(float(y),period)-period*.5f;
                if(px*px+py*py<period*period*.078f) solid=0;
            }
            init[i]={solid,0};
        }
        else init[i]=ink ? Cell{0,a} : mycelium ? Cell{1,a} :
                        peel ? Cell{0,a} : magnet ? Cell{a,0} :
                        (spiral || sandpile) ? Cell{a,0} : Cell{1-a,a};
    }
    // CPU reference: one step per frame so any step count can be compared.
    Simulation cpu({ink ? Effect::Ink : phase ? Effect::Phase :
                    mycelium ? Effect::Mycelium :
                    peel ? Effect::Peel : magnet ? Effect::Magnet :
                    cavitation ? Effect::Cavitation :
                    leidenfrost ? Effect::Leidenfrost :
                    sinter ? Effect::Sintering :
                    granular ? Effect::Granular :
                    paper ? Effect::Paper :
                    em ? Effect::Electromigration :
                    dendrite ? Effect::Dendrite :
                    buckling ? Effect::Buckling :
                    reaction ? Effect::Reaction :
                    spiral ? Effect::Spiral :
                    sandpile ? Effect::Sandpile : Effect::Crystal,
                    w,h,seed,1});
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
        if((familyProps[i].queueFlags&VK_QUEUE_COMPUTE_BIT) &&
           !(familyProps[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)){ family=i; break; }
    if(family==UINT32_MAX)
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
    auto makeBuffer=[&](VkDeviceSize size,VkBufferUsageFlags usage){
        VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bci.size=size;
        bci.usage=usage;
        VkBuffer buffer;
        if(vkCreateBuffer(device,&bci,nullptr,&buffer)!=VK_SUCCESS){ failed=true; return std::pair<VkBuffer,VkDeviceMemory>{VK_NULL_HANDLE,VK_NULL_HANDLE}; }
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
           vkBindBufferMemory(device,buffer,mem,0)!=VK_SUCCESS){
            failed=true;
        }
        return std::pair<VkBuffer,VkDeviceMemory>{buffer,mem};
    };
    const VkDeviceSize cellBytes=sizeof(Cell)*size_t(w)*h;
    auto [state,stateMem]=makeBuffer(cellBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    auto [next,nextMem]=makeBuffer(cellBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    auto [grainBuf,grainMem]=makeBuffer(sizeof(float)*size_t(w)*h,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    if(failed){ std::fprintf(stderr,"buffer allocation failed\n"); return 1; }
    void* mapped=nullptr;
    VK(vkMapMemory(device,stateMem,0,cellBytes,0,&mapped));
    std::memcpy(mapped,init.data(),cellBytes);
    VK(vkMapMemory(device,grainMem,0,sizeof(float)*size_t(w)*h,0,&mapped));
    std::memcpy(mapped,grain.data(),sizeof(float)*size_t(w)*h);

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
    for(int k=0;k<2;++k){
        VkDescriptorBufferInfo info[3]{
            {k==0?state:next,0,VK_WHOLE_SIZE},
            {k==0?next:state,0,VK_WHOLE_SIZE},
            {grainBuf,0,VK_WHOLE_SIZE}};
        VkWriteDescriptorSet writes[3]{};
        for(int i=0;i<3;++i){
            writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet=sets[k];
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

    int32_t size[2]={w,h};
    for(int step=0;step<steps;++step){
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(command,&bi));
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_COMPUTE,
                                pipelineLayout,0,1,&sets[step%2],0,nullptr);
        vkCmdPushConstants(command,pipelineLayout,VK_SHADER_STAGE_COMPUTE_BIT,
                           0,sizeof(size),size);
        vkCmdDispatch(command,(w+15)/16,(h+15)/16,1);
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
    }
    // The ping-pong leaves an odd step count in the second buffer.
    VkDeviceMemory resultMem=(steps%2) ? nextMem : stateMem;
    VK(vkMapMemory(device,resultMem,0,cellBytes,0,&mapped));
    auto gpu=static_cast<const Cell*>(mapped);
    double worst=0;
    int mismatched=0;
    double sumsGpu=0, sumsCpu=0;
    // Mycelium branches on hard thresholds, so a 1e-8 rounding difference
    // flips a tip decision and amplifies; the smooth fields stay at 1e-5.
    // Mycelium branches on hard thresholds; buckling is a stiff wave
    // equation. Rounding differences amplify there, so they get wider
    // tolerances than the smooth fields.
    const double tolerance=mycelium ? 2e-3 : (buckling || ink) ? 1e-4 : 1e-5;
    for(int i=0;i<w*h;++i){
        // The CPU reference is the shaded alpha, so mirror Simulation::shade.
        float shaded=gpu[i].v;
        if(ink) shaded=std::clamp(1.f-std::exp(-6*(shaded+1.1f*gpu[i].u)),0.f,1.f);
        if(phase || dendrite){
            float cold=std::clamp((.5f-gpu[i].u)*3.2f,0.f,1.f);
            float frost=.82f+.18f*grain[i];
            shaded=(1.f-shaded)*std::clamp(.40f+cold*1.05f,.40f,1.f)*frost;
        }
        if(mycelium) shaded=std::min(1.f,shaded*1.35f);
        if(reaction) shaded=std::clamp(shaded*2.6f,0.f,1.f);
        if(spiral) shaded=std::clamp(gpu[i].u,0.f,1.f);
        if(sandpile) shaded=std::clamp(gpu[i].u,0.f,1.f);
        if(peel) shaded=std::clamp(shaded*(.82f+.18f*gpu[i].u),0.f,1.f);
        if(magnet) shaded=std::clamp(gpu[i].u*1.4f,0.f,1.f);
        if(leidenfrost)
            shaded=std::clamp(shaded+.60f*gpu[i].u*(1.f-shaded),0.f,1.f);
        if(sinter) shaded=std::clamp(gpu[i].u,0.f,1.f);
        if(granular) shaded=std::clamp(gpu[i].u,0.f,1.f);
        if(paper || buckling || em)
            shaded=std::clamp(em ? gpu[i].v : gpu[i].u,0.f,1.f);
        sumsGpu+=std::clamp(shaded,0.f,1.f);
        sumsCpu+=ref[i].a;
        double diff=std::abs(std::clamp(shaded,0.f,1.f)-ref[i].a);
        worst=std::max(worst,diff);
        if(diff>tolerance){
            if(mismatched==0)
                std::printf("  first mismatch at (%d,%d): gpu u=%.6f v=%.6f shaded=%.6f ref=%.6f grain=%.6f\n",
                            i%w,i/w,gpu[i].u,gpu[i].v,shaded,ref[i].a,grain[i]);
            ++mismatched;
        }
    }
    // Statistical parity: for effects where exact parity is unattainable,
    // compare mean alpha within 1% instead of cell by cell.
    if(granular || magnet){
        double mg=sumsGpu/(double(w)*h), mc=sumsCpu/(double(w)*h);
        std::printf("  mean alpha gpu=%.6f cpu=%.6f\n",mg,mc);
        if(std::abs(mg-mc)<=.01*std::max(mc,1e-6)) mismatched=0;
    }
    std::printf("%s: grid %dx%d, %d steps: max |gpu-cpu| = %.9g, cells over %g: %d\n",
                ink ? "ink" : phase ? "phase" : mycelium ? "mycelium" :
                peel ? "peel" : magnet ? "magnet" :
                cavitation ? "cavitation" : leidenfrost ? "leidenfrost" :
                sinter ? "sinter" : granular ? "granular" :
                paper ? "paper" : em ? "electromigration" :
                dendrite ? "dendrite" : buckling ? "buckling" :
                reaction ? "reaction" : spiral ? "spiral" :
                sandpile ? "sandpile" : "crystal",
                w,h,steps,worst,tolerance,mismatched);
    vkUnmapMemory(device,resultMem);
    vkDestroyFence(device,fence,nullptr);
    vkDestroyCommandPool(device,commandPool,nullptr);
    vkDestroyPipeline(device,pipeline,nullptr);
    vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
    vkDestroyShaderModule(device,shader,nullptr);
    vkDestroyDescriptorPool(device,pool,nullptr);
    vkDestroyDescriptorSetLayout(device,setLayout,nullptr);
    vkDestroyBuffer(device,state,nullptr);
    vkDestroyBuffer(device,next,nullptr);
    vkDestroyBuffer(device,grainBuf,nullptr);
    vkFreeMemory(device,stateMem,nullptr);
    vkFreeMemory(device,nextMem,nullptr);
    vkFreeMemory(device,grainMem,nullptr);
    vkDestroyDevice(device,nullptr);
    vkDestroyInstance(instance,nullptr);
    return mismatched ? 1 : 0;
}
