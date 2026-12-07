#include "../graphics_settings.h"
#pragma once
#include "contact_mesh.h"
#include "contact_shade.h"
#include "contact_capture.h"
#include "contact_spotMask.h"

// Per-view DXR resources. The worker waits for its queue before reusing them.
class ContactShadows {
    using Device = Microsoft::WRL::ComPtr<ID3D12Device5>;
    using Buffer = Microsoft::WRL::ComPtr<ID3D12Resource>;
    Device device;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> commands;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> mesh, shade, capture, spotlightMask;
    Buffer vertices, bottom, top, scratch, instance;
    Buffer hitCounters, hitReadback, hitZeros;
    Buffer lightingUpload;
    struct GpuSpotlight {
        lego::NativeSpotlight light{};
        uint32_t casterMask{7};
        uint32_t padding[3]{};
    };
    struct Lighting {
        DirectX::XMFLOAT4X4 viewProjection{};
        std::array<GpuSpotlight,lego::maxLocalLights> spot{};
        DirectX::XMFLOAT4 right{}, up{}, forward{};
        DirectX::XMFLOAT4 actorMinimum{}, actorMaximum{};
    };
    static_assert(sizeof(GpuSpotlight)==112 && offsetof(GpuSpotlight,casterMask)==96 &&
                  sizeof(DirectX::XMFLOAT4X4)==64 && offsetof(Lighting,right)==960 &&
                  offsetof(Lighting,actorMinimum)==1008 && offsetof(Lighting,actorMaximum)==1024);
    struct CasterFlags { std::array<float,3> position; uint32_t mask; };
    std::vector<CasterFlags> authoredCasterFlags;
    unsigned uploadedLightCount{};
    bool sceneBuilt{};
    bool spotlights{};
    uint32_t firstLightMask{};
    std::array<float,3> firstLightPosition{};
    static constexpr UINT64 hitBytes = 18*sizeof(uint32_t);
    bool materialBufferAvailable{};
    bool measureHits = false, sampleHits = false;
    D3D12_RAYTRACING_GEOMETRY_DESC geometries[2]{};
    Buffer terrainVertices, terrainColors, initialColors, unusedColor;
    Buffer worldVertices, worldColors, worldTextures, worldBottom;
    D3D12_RAYTRACING_GEOMETRY_DESC worldGeometry{};
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS worldInput{};
    bool buildWorld=false;
    bool reflections=false, bounce=false, contact=true;
    std::array<float, 4> sceneSun{};
    void loadSun(const std::string &name) {
        sceneSun = {};
        if (!contact) return;
        std::ifstream file(std::filesystem::path("world") / (name + ".sun"));
        std::array<float, 4> values{};
        if (!(file >> values[0] >> values[1] >> values[2] >> values[3])) return;
        for (float value : values) if (!std::isfinite(value)) return;
        float length = std::sqrt(values[0]*values[0] + values[1]*values[1] + values[2]*values[2]);
        if (length < 0.9f || length > 1.1f || values[3] <= 0.f || values[3] > 1.f) return;
        for (unsigned i = 0; i < 3; ++i) values[i] /= length;
        sceneSun = values;
    }
    void loadWorld(const std::string &name) {
        worldVertices.Reset(); worldColors.Reset(); worldTextures.Reset(); worldBottom.Reset(); buildWorld=false;
        sceneSun = {};
        authoredCasterFlags.clear();
        if(name.empty() || name.size()>32 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=std::string::npos) return;
        loadSun(name);
        if (spotlights) {
            std::ifstream flags(std::filesystem::path("world") / (name + ".spotcasters"));
            CasterFlags record{};
            while (authoredCasterFlags.size()<256 &&
                   flags>>record.position[0]>>record.position[1]>>record.position[2]>>record.mask) {
                if (record.mask <= 7 && std::all_of(record.position.begin(),record.position.end(),
                                                   [](float v) { return std::isfinite(v); }))
                    authoredCasterFlags.push_back(record);
            }
        }
        std::ifstream file(std::filesystem::path("world")/(name+".rtmesh"),std::ios::binary|std::ios::ate);
        auto bytes=static_cast<std::streamoff>(file.tellg());
        if(bytes<=0 || bytes%40 || bytes>160000000) return;
        file.seekg(0);
        auto upload=[&](UINT64 size) {
            auto resource=buffer(size,D3D12_RESOURCE_STATE_GENERIC_READ,true);
            void *data=nullptr;
            require(resource->Map(0,nullptr,&data),"world mesh upload");
            file.read(static_cast<char *>(data),size);
            resource->Unmap(0,nullptr);
            return resource;
        };
        auto triangles=static_cast<UINT>(bytes/40);
        worldVertices=upload(UINT64(triangles)*36);
        worldColors=upload(UINT64(triangles)*4);
        if(!file){worldVertices.Reset();worldColors.Reset();return;}
        file.close();
        file.open(std::filesystem::path("world")/(name+".rttex"),std::ios::binary|std::ios::ate);
        auto texBytes=static_cast<std::streamoff>(file.tellg());
        if((reflections || bounce) && texBytes>static_cast<std::streamoff>(triangles)*28 && texBytes<=256*1024*1024){
            file.seekg(0);
            worldTextures=upload(texBytes);
            if(!file) worldTextures.Reset();
        }
        worldGeometry=geometries[0];
        worldGeometry.Triangles.VertexCount=triangles*3;
        worldGeometry.Triangles.VertexBuffer.StartAddress=worldVertices->GetGPUVirtualAddress();
        worldInput=blas;
        worldInput.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        worldInput.NumDescs=1;
        worldInput.pGeometryDescs=&worldGeometry;
        buildWorld=true;
    }
    struct Range { std::string name; unsigned start, count; };
    std::vector<Range> ranges;
    std::vector<float> localPositions;
    std::string scene;
    bool initializeColors = false;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS blas{}, tlas{};
    UINT columns{}, rows{};

    Buffer buffer(UINT64 size, D3D12_RESOURCE_STATES state, bool upload = false) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (!upload) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Buffer resource;
        require(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,
                                                 IID_PPV_ARGS(&resource)), "DXR buffer");
        return resource;
    }
    void barrier(ID3D12Resource *resource) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = resource;
        commands->ResourceBarrier(1,&b);
    }
    void build(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS &input, ID3D12Resource *output) {
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
        desc.Inputs = input;
        desc.DestAccelerationStructureData = output->GetGPUVirtualAddress();
        desc.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress();
        commands->BuildRaytracingAccelerationStructure(&desc,0,nullptr);
        barrier(nullptr);
    }
    void buildActorMeshes() {
        for (auto *m : pendingMeshes) {
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
            desc.Inputs=blas;
            desc.Inputs.NumDescs=1;
            desc.Inputs.pGeometryDescs=&m->geometry;
            desc.DestAccelerationStructureData=m->bottom->GetGPUVirtualAddress();
            desc.ScratchAccelerationStructureData=actorScratch->GetGPUVirtualAddress();
            commands->BuildRaytracingAccelerationStructure(&desc,0,nullptr);
            barrier(nullptr);
        }
        pendingMeshes.clear();
    }
public:
    bool hasDirectionalShadows() const { return worldBottom && sceneSun[3] > 0; }
    bool hasActorPoses() const { return actorPoseCount != 0; }
    bool hasActorParts() const { return !actorInstances.empty(); }
    bool hasHitDiagnostics() const { return measureHits; }
    unsigned projectorCasterMask() const { return firstLightMask; }
    void sampleNextFrame(bool due) { sampleHits = measureHits && due; }
    bool writeHitCounts(std::ostream &out) {
        if (!sampleHits) return false;
        void *data = nullptr;
        const D3D12_RANGE read{0,hitBytes}, noWrite{};
        require(hitReadback->Map(0,&read,&data),"DXR hit counters");
        const auto *counts = static_cast<const uint32_t *>(data);
        out << " offscreenActorShadow=" << counts[0] << " offscreenWorldShadow=" << counts[1]
            << " offscreenActorReflection=" << counts[2] << " offscreenWorldReflection=" << counts[3]
            << " behindCameraActorShadow=" << counts[16] << " behindCameraActorReflection=" << counts[17]
            << " spotlightRays=" << counts[4] << " spotlightBlocked=" << counts[5]
            << " spotlightLit=" << counts[6]
            << " materialSamples=" << counts[7] << " materialMatte=" << counts[8]
            << " materialGlossy=" << counts[9] << " nativeNormalSamples=" << counts[10];
        hitReadback->Unmap(0,&noWrite);
        return true;
    }
    bool samplingHits() const { return sampleHits; }
    void describe(std::ostream &out) const {
        out << " contact=" << contact << " bounce=" << bounce << " reflections=" << reflections
            << " world=" << bool(worldBottom) << " worldTextures=" << bool(worldTextures)
            << " actorParts=" << actorInstances.size()
            << " directional=" << (sceneSun[3] > 0)
            << " spotlights=" << uploadedLightCount
            << " materialBuffer=" << materialBufferAvailable
            << " worldTriangles=" << (worldBottom ? worldGeometry.Triangles.VertexCount / 3 : 0)
            << " movingRanges=" << ranges.size()
            << " skinnedParts=" << skinnedParts << " actorPoses=" << actorPoseCount << " actorMeshKeys=" << actors.size();
        if (uploadedLightCount)
            out << " firstSpotPosition=" << firstLightPosition[0] << ',' << firstLightPosition[1] << ',' << firstLightPosition[2]
                << " firstSpotCasterMask=" << firstLightMask;
    }
    bool open(ID3D12Device *base, ID3D12GraphicsCommandList *list, UINT w, UINT h) {
        const auto ini=std::filesystem::absolute(std::filesystem::path("..")/".."/"lego-core.ini");
        reflections=lego::graphicsSettings::get(L"RayTracedReflections", 0)!=0;
        bounce=lego::graphicsSettings::get(L"RayTracedBounce", 0)!=0;
        contact=lego::graphicsSettings::get(L"RayTracedContactShadows", 0)!=0;
        spotlights=lego::graphicsSettings::get(L"RayTracedSpotlights", 0)!=0;
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 caps{};
        D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_5};
        if (w<2 || h<2 || FAILED(base->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&caps,sizeof(caps))) ||
            caps.RaytracingTier < D3D12_RAYTRACING_TIER_1_1 ||
            FAILED(base->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,&model,sizeof(model))) ||
            model.HighestShaderModel < D3D_SHADER_MODEL_6_5) return false;
        require(base->QueryInterface(IID_PPV_ARGS(&device)),"DXR device");
        require(list->QueryInterface(IID_PPV_ARGS(&commands)),"DXR command list");
        D3D12_ROOT_PARAMETER params[12]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0,0,32};
        params[1].ParameterType = params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[2].Descriptor.ShaderRegister = 1;
        params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,1,0,0};
        params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[4].DescriptorTable = {1,&range};
        params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[5].Descriptor.ShaderRegister = 2;
        params[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[6].Descriptor.ShaderRegister=2;
        params[7].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[7].Descriptor.ShaderRegister=3;
        params[8].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[8].Descriptor.ShaderRegister=4;
        params[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[9].Descriptor.ShaderRegister = 3;
        params[10].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[10].Descriptor.ShaderRegister = 5;
        params[11].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[11].Descriptor.ShaderRegister = 6;
        D3D12_ROOT_SIGNATURE_DESC layout{12,params};
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        require(D3D12SerializeRootSignature(&layout,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr),"DXR layout");
        require(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"DXR root");
        lightingUpload=buffer(sizeof(Lighting),D3D12_RESOURCE_STATE_GENERIC_READ,true);
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipe{};
        pipe.pRootSignature=root.Get();
        pipe.CS={contact_mesh,sizeof(contact_mesh)};
        require(device->CreateComputePipelineState(&pipe,IID_PPV_ARGS(&mesh)),"DXR mesh shader");
        pipe.CS={contact_shade,sizeof(contact_shade)};
        require(device->CreateComputePipelineState(&pipe,IID_PPV_ARGS(&shade)),"DXR visibility shader");
        pipe.CS={contact_capture,sizeof(contact_capture)};
        require(device->CreateComputePipelineState(&pipe,IID_PPV_ARGS(&capture)),"terrain radiance shader");
        pipe.CS={contact_spotMask,sizeof(contact_spotMask)};
        require(device->CreateComputePipelineState(&pipe,IID_PPV_ARGS(&spotlightMask)),"projector mask shader");
        columns=(w+6)/8;
        rows=(h+6)/8;
        vertices=buffer(UINT64(columns)*rows*72,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        auto &geometry = geometries[0];
        geometry.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        geometry.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        geometry.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;
        geometry.Triangles.VertexCount=columns*rows*6;
        geometry.Triangles.VertexBuffer={vertices->GetGPUVirtualAddress(),12};
        blas.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        blas.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        blas.NumDescs=1;
        blas.pGeometryDescs=geometries;
        tlas.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        tlas.NumDescs=1;
        unusedColor=buffer(4,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        hitCounters = buffer(hitBytes,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        measureHits = GetEnvironmentVariableW(L"LEGO_DXR_VERIFY_HITS",nullptr,0) > 0;
        if (measureHits) {
            hitZeros = buffer(hitBytes,D3D12_RESOURCE_STATE_GENERIC_READ,true);
            void *data = nullptr;
            require(hitZeros->Map(0,nullptr,&data),"DXR hit zero buffer");
            memset(data,0,hitBytes);
            hitZeros->Unmap(0,nullptr);
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            auto desc = hitZeros->GetDesc();
            require(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
                                                    D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
                                                    IID_PPV_ARGS(&hitReadback)),"DXR hit readback");
        }
        allocateStructures();
        return true;
    }
    void selectScene(const std::string &name) {
        if (name == scene) return;
        scene=name;
        sceneBuilt=false;
        pendingMeshes.clear();
        weightedActors.clear();
        for(auto &[key,m]:actors) {m.bottom.Reset();m.vertices.Reset();}
        actorScratch.Reset();
        actorScratchSize=0;
        loadWorld(name);
        ranges.clear(); localPositions.clear();
        blas.NumDescs=1;
        initializeColors=false;
        terrainVertices.Reset();
        initialColors.Reset();
        terrainColors.Reset();
        if (!name.empty() && name.size()<=32 && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")==std::string::npos) {
            std::ifstream file(std::filesystem::path("terrain")/(name+".tri"),std::ios::binary|std::ios::ate);
            auto bytes=static_cast<std::streamoff>(file.tellg());
            if (bytes>0 && bytes<=64*1024*1024 && bytes%36==0) {
                terrainVertices=buffer(bytes,D3D12_RESOURCE_STATE_GENERIC_READ,true);
                void *mapped=nullptr;
                require(terrainVertices->Map(0,nullptr,&mapped),"terrain upload");
                file.seekg(0);
                file.read(static_cast<char *>(mapped),bytes);
                std::ifstream index(std::filesystem::path("terrain")/(name+".ranges"));
                if (file && index.peek()!=EOF) {
                    const float *data=static_cast<const float *>(mapped);
                    localPositions.assign(data,data+bytes/4);
                    Range r;
                    while (index>>r.name>>r.start>>r.count)
                        if (r.start<=bytes/12 && r.count<=bytes/12-r.start) ranges.push_back(r);
                }
                terrainVertices->Unmap(0,nullptr);
                if (file) {
                    auto &g=geometries[1];
                    g=geometries[0];
                    g.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
                    g.Triangles.VertexCount=static_cast<UINT>(bytes/12);
                    g.Triangles.VertexBuffer.StartAddress=terrainVertices->GetGPUVirtualAddress();
                    blas.NumDescs=2;
                    auto colorBytes=bytes/36*4;
                    terrainColors=buffer(colorBytes,D3D12_RESOURCE_STATE_COPY_DEST);
                    initialColors=buffer(colorBytes,D3D12_RESOURCE_STATE_GENERIC_READ,true);
                    require(initialColors->Map(0,nullptr,&mapped),"terrain color initialization");
                    memset(mapped,0,static_cast<size_t>(colorBytes));
                    initialColors->Unmap(0,nullptr);
                    initializeColors=true;
                }
            }
        }
        allocateStructures();
    }
    void updateObjects(const std::map<std::string,std::array<float,16>> &poses) {
        if (ranges.empty() || !terrainVertices) return;
        void *mapped=nullptr;
        require(terrainVertices->Map(0,nullptr,&mapped),"object transforms");
        float *world=static_cast<float *>(mapped);
        for (const auto &range:ranges) {
            auto pose=poses.find(range.name);
            for (unsigned i=range.start;i<range.start+range.count;++i) {
                auto p=&localPositions[3*i];
                for (unsigned j=0;j<3;++j) {
                    float value=0;
                    if (pose!=poses.end()) {
                        const auto &m=pose->second;
                        value=p[0]*m[j]+p[1]*m[j+4]+p[2]*m[j+8]+m[j+12];
                    }
                    world[3*i+j]=value;
                }
            }
        }
        terrainVertices->Unmap(0,nullptr);
    }
    struct ActorBounds {
        std::array<float,3> lo{INFINITY,INFINITY,INFINITY};
        std::array<float,3> hi{-INFINITY,-INFINITY,-INFINITY};
        void add(const std::array<float,3> &vertex) {
            for (unsigned i=0; i<3; ++i) {
                lo[i] = (std::min)(lo[i],vertex[i]);
                hi[i] = (std::max)(hi[i],vertex[i]);
            }
        }
        bool usable() const {
            for (unsigned i=0; i<3; ++i)
                if (!std::isfinite(lo[i]) || !std::isfinite(hi[i]) || lo[i]>hi[i]) return false;
            return true;
        }
    };
    struct ActorMesh {
        unsigned offset{}, size{}, color{};
        Buffer vertices, bottom;
        D3D12_RAYTRACING_GEOMETRY_DESC geometry{};
        ActorBounds bounds;
    };
    struct WeightedActor {
        ActorMesh mesh;
        std::vector<std::array<float, 3>> bindVertices;
        std::vector<std::array<unsigned char, 8>> influences;
        std::vector<std::array<float, 16>> inverseBind;
    };
    std::map<uint64_t,ActorMesh> actors;
    std::map<std::string, WeightedActor> weightedActors;
    std::ifstream actorFile;
    std::vector<ActorMesh *> pendingMeshes;
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> actorInstances;
    ActorBounds actorBounds;
    bool actorBoundsComplete{};
    size_t actorPoseCount = 0, skinnedParts = 0;
    bool openedActorFile=false;
    UINT instanceCapacity=0;
    UINT64 actorScratchSize=0;
    Buffer actorScratch;
    void readActorIndex() {
        openedActorFile=true;
        actorFile.open("actors.pack",std::ios::binary|std::ios::ate);
        auto end=static_cast<std::streamoff>(actorFile.tellg());
        if (end<8) return;
        actorFile.seekg(0);
        char magic[4]; uint32_t count=0;
        actorFile.read(magic,4); actorFile.read(reinterpret_cast<char *>(&count),4);
        if (!actorFile || memcmp(magic,"LRP1",4) || count>100000) return;
        for(uint32_t i=0;i<count;++i) {
            uint64_t key=0; uint32_t fields[2]{};
            actorFile.read(reinterpret_cast<char *>(&key),8);
            actorFile.read(reinterpret_cast<char *>(fields),8);
            if(!actorFile || fields[0]<8+16*count || fields[1]<40 || (fields[1]-4)%36 ||
                uint64_t(fields[0])+fields[1]>uint64_t(end)) {actors.clear();return;}
            auto &m=actors[key]; m.offset=fields[0]; m.size=fields[1];
        }
    }
    void prepareActorMesh(ActorMesh &mesh, UINT vertexCount) {
        mesh.geometry = geometries[0];
        mesh.geometry.Triangles.VertexCount = vertexCount;
        mesh.geometry.Triangles.VertexBuffer.StartAddress = mesh.vertices->GetGPUVirtualAddress();
        auto input = blas;
        input.NumDescs = 1;
        input.pGeometryDescs = &mesh.geometry;
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        device->GetRaytracingAccelerationStructurePrebuildInfo(&input,&info);
        mesh.bottom = buffer(info.ResultDataMaxSizeInBytes,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
        if (info.ScratchDataSizeInBytes > actorScratchSize) {
            actorScratchSize = info.ScratchDataSizeInBytes;
            actorScratch = buffer(actorScratchSize,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        }
    }

    ActorMesh *deformActor(const std::string &name, const std::string &key,
                          const ActorMesh &source,
                          const std::map<std::string,std::array<float,16>> &poses, bool collectBounds) {
        const auto serial = name.substr(name.find('.') + 1);
        const auto prefix = "$" + serial + ".";
        auto palettePose = poses.lower_bound(prefix);
        if (palettePose == poses.end() || palettePose->first.compare(0,prefix.size(),prefix) != 0)
            return nullptr;

        auto &actor = weightedActors[name];
        const auto count = (source.size - 4) / 12;
        if (!actor.mesh.bottom) {
            std::ifstream weights(std::filesystem::path("skin") / (key + ".weights"),
                                  std::ios::binary | std::ios::ate);
            if (static_cast<std::streamoff>(weights.tellg()) != UINT64(count) * 8) return nullptr;
            actor.influences.resize(count);
            weights.seekg(0);
            weights.read(reinterpret_cast<char *>(actor.influences.data()),UINT64(count)*8);
            actor.bindVertices.resize(count);
            actorFile.clear();
            actorFile.seekg(source.offset);
            actorFile.read(reinterpret_cast<char *>(&actor.mesh.color),4);
            actorFile.read(reinterpret_cast<char *>(actor.bindVertices.data()),source.size-4);
            if (!weights || !actorFile) return nullptr;
            std::ifstream bind(std::filesystem::path("skin") / (key + ".bind"),
                               std::ios::binary | std::ios::ate);
            const auto bindBytes = static_cast<std::streamoff>(bind.tellg());
            if (bindBytes > 0) {
                if (bindBytes % 64 || bindBytes > 255 * 64) return nullptr;
                actor.inverseBind.resize(static_cast<size_t>(bindBytes/64));
                bind.seekg(0);
                bind.read(reinterpret_cast<char *>(actor.inverseBind.data()), bindBytes);
                if (!bind) return nullptr;
            } else if (serial.front() == 's') {
                return nullptr;
            }

            actor.mesh.vertices = buffer(source.size-4,D3D12_RESOURCE_STATE_GENERIC_READ,true);
            prepareActorMesh(actor.mesh,count);
        }

        std::array<const std::array<float,16> *,256> palette{};
        for (; palettePose != poses.end() && palettePose->first.compare(0,prefix.size(),prefix) == 0;
             ++palettePose) {
            auto &label = palettePose->first;
            unsigned joint{};
            const auto result = std::from_chars(label.data()+prefix.size(),label.data()+label.size(),joint);
            if (result.ec == std::errc{} && result.ptr == label.data()+label.size() && joint < palette.size())
                palette[joint] = &palettePose->second;
        }

        std::array<std::array<float,16>,256> transforms{};
        if (!actor.inverseBind.empty()) {
            for (unsigned j = 0; j < palette.size(); ++j) {
                if (!palette[j]) continue;
                if (j >= actor.inverseBind.size()) {
                    palette[j] = nullptr;
                    continue;
                }
                const auto &bind = actor.inverseBind[j];
                const auto &joint = *palette[j];
                auto &skin = transforms[j];
                for (unsigned r = 0; r < 4; ++r)
                    for (unsigned c = 0; c < 4; ++c)
                        for (unsigned k = 0; k < 4; ++k)
                            skin[4*r+c] += bind[4*r+k] * joint[4*k+c];
                palette[j] = &skin;
            }
        }

        for (const auto &influence : actor.influences) {
            bool bound = false;
            for (unsigned k = 0; k < 4; ++k) {
                if (!influence[4+k]) continue;
                if (!palette[influence[k]]) return nullptr;
                bound = true;
            }
            if (!bound) return nullptr;
        }
        void *mapped = nullptr;
        require(actor.mesh.vertices->Map(0,nullptr,&mapped),"skinned vertices");
        auto *vertices = static_cast<std::array<float,3> *>(mapped);
        actor.mesh.bounds = {};
        for (unsigned i = 0; i < count; ++i) {
            const auto &bind = actor.bindVertices[i];
            const auto &influence = actor.influences[i];
            std::array<float,3> position{};
            unsigned total = 0;
            for (unsigned k = 0; k < 4; ++k) {
                unsigned weight = influence[4+k];
                if (!weight) continue;
                const auto &m = *palette[influence[k]];
                for (unsigned c = 0; c < 3; ++c)
                    position[c] += weight * (bind[0]*m[c] + bind[1]*m[c+4] + bind[2]*m[c+8] + m[c+12]);
                total += weight;
            }
            for (float &coordinate : position) coordinate /= total;
            if (collectBounds) actor.mesh.bounds.add(position);
            vertices[i] = position;
        }
        actor.mesh.vertices->Unmap(0,nullptr);
        pendingMeshes.push_back(&actor.mesh);
        return &actor.mesh;
    }
    void updateActors(const std::map<std::string,std::array<float,16>> &poses, bool collectBounds=false) {
        actorInstances.clear();
        actorBounds = {};
        actorBoundsComplete = true;
        actorPoseCount = 0;
        skinnedParts = 0;
        for (auto it = weightedActors.begin(); it != weightedActors.end();)
            it = poses.count(it->first) ? std::next(it) : weightedActors.erase(it);
        if (!openedActorFile) readActorIndex();
        for(const auto &[name,matrix]:poses) {
            if(name.empty() || name.front()!='@') continue;
            ++actorPoseCount;
            uint64_t key=0;
            auto dot=name.find('.');
            if(dot==std::string::npos || dot<=1 || dot>17) continue;
            auto parsed=std::from_chars(name.data()+1,name.data()+dot,key,16);
            if(parsed.ec!=std::errc{} || parsed.ptr!=name.data()+dot) continue;
            auto it=actors.find(key);
            if(it==actors.end()) continue;
            auto &m = it->second;
            const auto prefix = "$" + name.substr(dot+1) + ".";
            const auto firstMatrix = poses.lower_bound(prefix);
            const bool skinRequested = firstMatrix != poses.end() &&
                                       firstMatrix->first.compare(0,prefix.size(),prefix) == 0;
            auto weighted = skinRequested ? deformActor(name,name.substr(1,dot-1),m,poses,collectBounds) : nullptr;
            if (skinRequested && !weighted) continue;
            if (weighted) ++skinnedParts;
            if (!weighted && !m.bottom) {
                actorFile.clear(); actorFile.seekg(m.offset);
                actorFile.read(reinterpret_cast<char *>(&m.color),4);
                std::vector<std::array<float,3>> vertices((m.size-4)/12);
                actorFile.read(reinterpret_cast<char *>(vertices.data()),m.size-4);
                if (!actorFile) continue;
                m.bounds = {};
                for (const auto &vertex : vertices) m.bounds.add(vertex);
                m.vertices=buffer(m.size-4,D3D12_RESOURCE_STATE_GENERIC_READ,true);
                void *mapped=nullptr;
                require(m.vertices->Map(0,nullptr,&mapped),"rigid vertices");
                std::memcpy(mapped,vertices.data(),m.size-4);
                m.vertices->Unmap(0,nullptr);
                prepareActorMesh(m,static_cast<UINT>(vertices.size()));
                pendingMeshes.push_back(&m);
            }
            const auto &mesh = weighted ? *weighted : m;
            D3D12_RAYTRACING_INSTANCE_DESC d{};
            if (weighted)
                d.Transform[0][0] = d.Transform[1][1] = d.Transform[2][2] = 1;
            else
                for(unsigned r=0;r<3;++r) for(unsigned c=0;c<4;++c) d.Transform[r][c]=matrix[c*4+r];
            d.InstanceID=0x800000|(mesh.color>>1);
            d.InstanceMask=4;
            d.AccelerationStructure=mesh.bottom->GetGPUVirtualAddress();
            actorInstances.push_back(d);
            if (!collectBounds) continue;
            if (!mesh.bounds.usable()) {
                actorBoundsComplete=false;
                continue;
            }
            std::array<float,3> lo{},hi{};
            for (unsigned r=0; r<3; ++r) {
                lo[r]=hi[r]=d.Transform[r][3];
                for (unsigned c=0; c<3; ++c) {
                    const float a=d.Transform[r][c]*mesh.bounds.lo[c];
                    const float b=d.Transform[r][c]*mesh.bounds.hi[c];
                    lo[r]+=(std::min)(a,b);
                    hi[r]+=(std::max)(a,b);
                }
            }
            actorBounds.add(lo);
            actorBounds.add(hi);
        }
        uploadInstances();
    }
    void allocateStructures() {
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO a{},b{};
        device->GetRaytracingAccelerationStructurePrebuildInfo(&blas,&a);
        tlas.NumDescs=worldVertices ? 2 : 1;
        device->GetRaytracingAccelerationStructurePrebuildInfo(&tlas,&b);
        if(worldVertices){
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO world{};
            device->GetRaytracingAccelerationStructurePrebuildInfo(&worldInput,&world);
            worldBottom=buffer(world.ResultDataMaxSizeInBytes,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
            a.ScratchDataSizeInBytes=(std::max)(a.ScratchDataSizeInBytes,world.ScratchDataSizeInBytes);
        }
        bottom=buffer(a.ResultDataMaxSizeInBytes,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
        instanceCapacity=0;
        scratch=buffer((std::max)(a.ScratchDataSizeInBytes,b.ScratchDataSizeInBytes),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        actorInstances.clear();
        uploadInstances();
    }
    void uploadInstances() {
        const UINT baseCount=worldBottom ? 2 : 1;
        tlas.NumDescs=baseCount+static_cast<UINT>(actorInstances.size());
        if(tlas.NumDescs>instanceCapacity) {
            instanceCapacity=1;
            while(instanceCapacity<tlas.NumDescs) instanceCapacity*=2;
            auto input=tlas; input.NumDescs=instanceCapacity;
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
            device->GetRaytracingAccelerationStructurePrebuildInfo(&input,&info);
            top=buffer(info.ResultDataMaxSizeInBytes,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
            if(scratch->GetDesc().Width<info.ScratchDataSizeInBytes)
                scratch=buffer(info.ScratchDataSizeInBytes,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            instance=buffer(instanceCapacity*sizeof(D3D12_RAYTRACING_INSTANCE_DESC),D3D12_RESOURCE_STATE_GENERIC_READ,true);
        }
        D3D12_RAYTRACING_INSTANCE_DESC entry{};
        entry.Transform[0][0]=entry.Transform[1][1]=entry.Transform[2][2]=1;
        entry.InstanceMask=1;
        entry.AccelerationStructure=bottom->GetGPUVirtualAddress();
        void *mapped=nullptr;
        require(instance->Map(0,nullptr,&mapped),"DXR instance upload");
        memcpy(mapped,&entry,sizeof(entry));
        if(worldBottom){
            entry.InstanceID=1; entry.InstanceMask=2;
            entry.AccelerationStructure=worldBottom->GetGPUVirtualAddress();
            static_cast<D3D12_RAYTRACING_INSTANCE_DESC *>(mapped)[1]=entry;
        }
        if(!actorInstances.empty()) memcpy(static_cast<D3D12_RAYTRACING_INSTANCE_DESC *>(mapped)+baseCount,
                                             actorInstances.data(),actorInstances.size()*sizeof(entry));
        instance->Unmap(0,nullptr);
        tlas.InstanceDescs=instance->GetGPUVirtualAddress();
    }
    void uploadLighting(const DirectX::XMFLOAT4X4 &camera, const lego::LocalLights &native, bool material) {
        using namespace DirectX;
        Lighting input{};
        input.viewProjection = camera;
        uploadedLightCount = 0;
        const bool localLighting = spotlights && worldBottom && native.count;
        if (localLighting || material) {
            // The deferred shaders reconstruct eye space with positive depth.
            const auto w = XMVectorSet(camera._14,camera._24,camera._34,0);
            const auto x = XMVectorSet(camera._11,camera._21,camera._31,0);
            const auto y = XMVectorSet(camera._12,camera._22,camera._32,0);
            const float length = XMVectorGetX(XMVector3Length(w));
            const auto forward = XMVectorScale(w,1.f/(std::max)(length,0.001f));
            const float xOffset = XMVectorGetX(XMVector3Dot(x,forward));
            const float yOffset = XMVectorGetX(XMVector3Dot(y,forward));
            const auto right = XMVectorSubtract(x,XMVectorScale(forward,xOffset));
            const auto up = XMVectorSubtract(y,XMVectorScale(forward,yOffset));
            const float width = XMVectorGetX(XMVector3Length(right));
            const float height = XMVectorGetX(XMVector3Length(up));
            if (length > 0.001f && width > 0.001f && height > 0.001f) {
                const auto eyeRight = XMVectorScale(right,1.f/width);
                const auto eyeUp = XMVectorScale(up,1.f/height);
                XMStoreFloat4(&input.right, eyeRight);
                XMStoreFloat4(&input.up, eyeUp);
                XMStoreFloat4(&input.forward, XMVectorSetW(forward,1.f));
                const float along = camera._44/length;
                const auto view = XMMatrixTranspose(XMMATRIX(
                    XMVectorSetW(eyeRight,(camera._41-xOffset*along)/width),
                    XMVectorSetW(eyeUp,(camera._42-yOffset*along)/height),
                    XMVectorSetW(forward,along), XMVectorSet(0,0,0,1)));
                const auto inverseView = XMMatrixInverse(nullptr,view);
                for (unsigned i = 0; localLighting && i < native.count; ++i) {
                    auto spot = native.spots[i];
                    XMFLOAT4X4 eyeProjection;
                    std::memcpy(&eyeProjection,spot.projection.data(),sizeof(eyeProjection));
                    const auto &position = spot.positionAndFalloff;
                    const auto light = XMVectorSet(position[0],position[1],position[2],1.f);
                    XMFLOAT3 world;
                    XMStoreFloat3(&world,XMVector3TransformCoord(light,inverseView));
                    spot.positionAndFalloff[0]=world.x;
                    spot.positionAndFalloff[1]=world.y;
                    spot.positionAndFalloff[2]=world.z;
                    XMFLOAT4X4 projection;
                    XMStoreFloat4x4(&projection,view*XMLoadFloat4x4(&eyeProjection));
                    std::memcpy(spot.projection.data(),&projection,sizeof(projection));
                    auto &dst=input.spot[uploadedLightCount++];
                    dst.light=spot;
                    float nearest=0.05f*0.05f;
                    for (const auto &entry : authoredCasterFlags) {
                        const float dx=world.x-entry.position[0], dy=world.y-entry.position[1], dz=world.z-entry.position[2];
                        const float squared=dx*dx+dy*dy+dz*dz;
                        if (squared < nearest) {
                            nearest=squared;
                            dst.casterMask=entry.mask;
                        }
                    }
                }
            }
        }
        if (uploadedLightCount) {
            const auto &p=input.spot[0].light.positionAndFalloff;
            firstLightPosition={p[0],p[1],p[2]};
            firstLightMask=input.spot[0].casterMask;
        }
        void *mapped=nullptr;
        D3D12_RANGE noRead{};
        require(lightingUpload->Map(0,&noRead,&mapped),"DXR lights upload");
        std::memcpy(mapped,&input,sizeof(input));
        lightingUpload->Unmap(0,nullptr);
    }

    void render(const DirectX::XMFLOAT4X4 &inverse, const DirectX::XMFLOAT4X4 &camera,
                const lego::LocalLights &lights, UINT w, UINT h, UINT pitch,
                ID3D12Resource *depth,ID3D12Resource *sceneColor,UINT colorPitch,ID3D12DescriptorHeap *heap,
                ID3D12Resource *material, UINT materialPitch) {
        materialBufferAvailable = reflections && material;
        uploadLighting(camera,lights,materialBufferAvailable);
        if (initializeColors) {
            commands->CopyResource(terrainColors.Get(),initialColors.Get());
            D3D12_RESOURCE_BARRIER b{};
            b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition={terrainColors.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
            commands->ResourceBarrier(1,&b);
            initializeColors=false;
        }
        barrier(nullptr);
        commands->SetDescriptorHeaps(1,&heap);
        commands->SetComputeRootSignature(root.Get());
        commands->SetComputeRoot32BitConstants(0,16,&inverse,0);
        UINT dims[]={w,h,pitch,columns};
        commands->SetComputeRoot32BitConstants(0,4,dims,16);
        commands->SetComputeRoot32BitConstant(0,colorPitch,20);
        commands->SetComputeRoot32BitConstant(0,reflections,22);
        commands->SetComputeRoot32BitConstant(0,bounce,23);
        commands->SetComputeRoot32BitConstant(0,contact,24);
        commands->SetComputeRoot32BitConstants(0,4,sceneSun.data(),25);
        commands->SetComputeRoot32BitConstant(0,sampleHits,29);
        commands->SetComputeRoot32BitConstant(0,uploadedLightCount,30);
        commands->SetComputeRootShaderResourceView(10,lightingUpload->GetGPUVirtualAddress());
        commands->SetComputeRoot32BitConstant(0,materialBufferAvailable ? materialPitch : 0,31);
        commands->SetComputeRootShaderResourceView(11,(materialBufferAvailable ? material : depth)->GetGPUVirtualAddress());
        commands->SetComputeRootUnorderedAccessView(9,hitCounters->GetGPUVirtualAddress());
        if (sampleHits) {
            D3D12_RESOURCE_BARRIER hit{};
            hit.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            hit.Transition = {hitCounters.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_DEST};
            commands->ResourceBarrier(1,&hit);
            commands->CopyBufferRegion(hitCounters.Get(),0,hitZeros.Get(),0,hitBytes);
            std::swap(hit.Transition.StateBefore,hit.Transition.StateAfter);
            commands->ResourceBarrier(1,&hit);
        }

        commands->SetComputeRootUnorderedAccessView(6,(terrainColors ? terrainColors.Get() : unusedColor.Get())->GetGPUVirtualAddress());
        commands->SetComputeRoot32BitConstant(0,worldTextures ? 1 : 0,21);
        commands->SetComputeRootShaderResourceView(8,(worldTextures ? worldTextures.Get() : sceneColor)->GetGPUVirtualAddress());
        commands->SetComputeRootShaderResourceView(7,(worldColors ? worldColors.Get() : sceneColor)->GetGPUVirtualAddress());
        commands->SetComputeRootShaderResourceView(5,sceneColor->GetGPUVirtualAddress());
        commands->SetComputeRootShaderResourceView(1,depth->GetGPUVirtualAddress());
        commands->SetComputeRootShaderResourceView(2,top->GetGPUVirtualAddress());
        commands->SetComputeRootUnorderedAccessView(3,vertices->GetGPUVirtualAddress());
        commands->SetComputeRootDescriptorTable(4,heap->GetGPUDescriptorHandleForHeapStart());
        commands->SetPipelineState(mesh.Get());
        commands->Dispatch((columns+7)/8,(rows+7)/8,1);
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={vertices.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
        commands->ResourceBarrier(1,&b);
        buildActorMeshes();
        if(buildWorld){build(worldInput,worldBottom.Get());buildWorld=false;}
        build(blas,bottom.Get());
        build(tlas,top.Get());
        sceneBuilt=true;
        if ((reflections || bounce) && terrainColors) {
            commands->SetPipelineState(capture.Get());
            commands->Dispatch((w+31)/32,(h+31)/32,1);
            barrier(terrainColors.Get());
        }
        commands->SetPipelineState(shade.Get());
        commands->Dispatch((w+7)/8,(h+7)/8,1);
        if (sampleHits) {
            D3D12_RESOURCE_BARRIER hit{};
            hit.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            hit.Transition = {hitCounters.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
            commands->ResourceBarrier(1,&hit);
            commands->CopyBufferRegion(hitReadback.Get(),0,hitCounters.Get(),0,hitBytes);
            std::swap(hit.Transition.StateBefore,hit.Transition.StateAfter);
            commands->ResourceBarrier(1,&hit);
        }
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        commands->ResourceBarrier(1,&b);
    }

    bool renderSpotMask(const std::string &name, const DirectX::XMFLOAT4X4 &camera,
                        const lego::NativeSpotlight &spot, const std::map<std::string,std::array<float,16>> &poses,
                        unsigned preparedGeometry, UINT w, UINT h, UINT zPitch, UINT maskPitch,
                        ID3D12Resource *depth, ID3D12Resource *mask, bool measure) {
        using namespace DirectX;
        if (!sceneBuilt || !worldBottom || name.empty() || name != scene) return false;
        lego::LocalLights light;
        light.spots[0] = spot;
        light.count = 1;
        uploadLighting(camera,light,false);
        if (uploadedLightCount != 1 || !firstLightMask) return false;
        XMVECTOR determinant;
        XMFLOAT4X4 inverse;
        const auto matrix = XMMatrixInverse(&determinant,XMLoadFloat4x4(&camera));
        if (!std::isfinite(XMVectorGetX(determinant)) || XMVectorGetX(determinant) == 0) return false;
        XMStoreFloat4x4(&inverse,matrix);
        const auto missingGeometry = firstLightMask & ~preparedGeometry;
        if (firstLightMask & 4) {
            if (missingGeometry & 4) updateActors(poses,firstLightMask == 4);
            if (actorInstances.empty()) return false;
            if (missingGeometry & 4) buildActorMeshes();
            if (firstLightMask == 4 && actorBoundsComplete && actorBounds.usable()) {
                void *mapped=nullptr;
                const D3D12_RANGE noRead{};
                require(lightingUpload->Map(0,&noRead,&mapped),"projector actor bounds");
                auto &upload=*static_cast<Lighting *>(mapped);
                const auto &lo=actorBounds.lo;
                const auto &hi=actorBounds.hi;
                upload.actorMinimum={lo[0],lo[1],lo[2],1.f};
                upload.actorMaximum={hi[0],hi[1],hi[2],0.f};
                lightingUpload->Unmap(0,nullptr);
            }
        }
        const bool updateTerrain = (missingGeometry & 1) && blas.NumDescs > 1;
        if (updateTerrain) {
            updateObjects(poses);
            D3D12_RESOURCE_BARRIER geometry{};
            geometry.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            geometry.Transition={vertices.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                 D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
            commands->ResourceBarrier(1,&geometry);
            build(blas,bottom.Get());
            std::swap(geometry.Transition.StateBefore,geometry.Transition.StateAfter);
            commands->ResourceBarrier(1,&geometry);
        }
        if ((missingGeometry & 4) || updateTerrain) build(tlas,top.Get());
        commands->SetComputeRootSignature(root.Get());
        commands->SetComputeRoot32BitConstants(0,16,&inverse,0);
        const UINT image[] = {w,h,zPitch,columns,maskPitch};
        commands->SetComputeRoot32BitConstants(0,5,image,16);
        commands->SetComputeRoot32BitConstant(0,measure,29);
        commands->SetComputeRootShaderResourceView(1,depth->GetGPUVirtualAddress());
        commands->SetComputeRootShaderResourceView(2,top->GetGPUVirtualAddress());
        commands->SetComputeRootUnorderedAccessView(3,mask->GetGPUVirtualAddress());
        commands->SetComputeRootUnorderedAccessView(9,hitCounters->GetGPUVirtualAddress());
        commands->SetComputeRootShaderResourceView(10,lightingUpload->GetGPUVirtualAddress());
        D3D12_RESOURCE_BARRIER hit{};
        hit.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        if (measure) {
            hit.Transition={hitCounters.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                            D3D12_RESOURCE_STATE_COPY_DEST};
            commands->ResourceBarrier(1,&hit);
            commands->CopyBufferRegion(hitCounters.Get(),0,hitZeros.Get(),0,hitBytes);
            std::swap(hit.Transition.StateBefore,hit.Transition.StateAfter);
            commands->ResourceBarrier(1,&hit);
        }
        commands->SetPipelineState(spotlightMask.Get());
        commands->Dispatch((w+7)/8,(h+7)/8,1);
        if (measure) {
            hit.Transition={hitCounters.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                            D3D12_RESOURCE_STATE_COPY_SOURCE};
            commands->ResourceBarrier(1,&hit);
            commands->CopyBufferRegion(hitReadback.Get(),0,hitCounters.Get(),0,hitBytes);
            std::swap(hit.Transition.StateBefore,hit.Transition.StateAfter);
            commands->ResourceBarrier(1,&hit);
        }
        return true;
    }

    void writeSpotMaskCounts(std::ostream &out) {
        void *data = nullptr;
        const D3D12_RANGE read{0,hitBytes}, noWrite{};
        require(hitReadback->Map(0,&read,&data),"projector mask counters");
        const auto *counts = static_cast<const uint32_t *>(data);
        out << " sampledReceivers=" << counts[11] << " sampledBlocked=" << counts[12]
            << " sampledOutsideLightRange=" << counts[13]
            << " sampledOutsideCasterBounds=" << counts[14]
            << " sampledOccludersOutsideBounds=" << counts[15]
            << " sampledOffscreenActorCasters=" << counts[0] << " sampledOffscreenWorldCasters=" << counts[1]
            << " sampledBehindCameraActorCasters=" << counts[16]
            << " lightPosition=" << firstLightPosition[0] << ',' << firstLightPosition[1] << ',' << firstLightPosition[2]
            << " casterMask=" << firstLightMask << " actorParts=" << actorInstances.size()
            << " skinnedParts=" << skinnedParts;
        hitReadback->Unmap(0,&noWrite);
    }
};
