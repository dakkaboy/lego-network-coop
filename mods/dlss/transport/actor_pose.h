// Resident rigid parts of the Clone Wars character rig (native draw path 0x5a5cd0).
struct RigidPose { uint64_t key; float matrix[16]; };
struct SkinFrame {
    std::array<RigidPose, 64> parts{};
    std::array<std::array<float, 16>, 255> joints{};
    unsigned partCount{}, jointCount{};
};


static uintptr_t nativePtr(uintptr_t p) { return *reinterpret_cast<const uintptr_t *>(p); }
static unsigned nativeWord(uintptr_t p) { return *reinterpret_cast<const unsigned *>(p); }

static void rigidHandle(uintptr_t handle, const float *matrix, RigidPose *out, unsigned capacity, unsigned &used) {
    __try {
        if (!handle) return;
        const auto model = nativePtr(handle);
        const auto object = nativePtr(handle + 4);
        if (!model || !object) return;
        const auto display = nativePtr(model + 0x6f8);
        if (!display) return;
        auto commands=nativePtr(display+8), clip=nativePtr(object+0xb0);
        if (!clip || !commands) return;
        auto count=*reinterpret_cast<const unsigned short *>(clip);
        const auto draws = nativePtr(clip + 8);
        if (!draws) return;
        for (unsigned i=0;i<count && used<capacity;++i) {
            auto index=nativeWord(draws+4*i)&0x7fff;
            auto command=commands+8*index;
            if (*reinterpret_cast<const unsigned char *>(command)!=0xb3) continue;
            const auto mesh = nativePtr(command + 4);
            if (!mesh) continue;
            uint64_t key=14695981039346656037ull;
            for (auto off : {0x0c,0x10,0x14,0x30,0x80,0x84,0x88,0x90,0x94,0x98})
                key=(key^nativeWord(mesh+off))*1099511628211ull;
            out[used].key=key;
            memcpy(out[used++].matrix,matrix,64);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) { return; }
}
static unsigned actorParts(uintptr_t actor,RigidPose *out,unsigned capacity,SkinFrame *skin) {
    __try {
        if ((nativeWord(actor+0x50)&3)!=3) return 0;
        auto model=nativePtr(actor+8);
        if (!model) return 0;
        auto inst=nativePtr(model+0x3c);
        if (!inst) return 0;
        const auto def = nativePtr(inst + 0x18);
        if (!def) return 0;
        const auto resource = nativePtr(def + 0x1c);
        if (!resource || nativeWord(resource + 0x18) != 2) return 0;
        auto rig = nativePtr(resource + 0x44);
        if (!rig) return 0;
        const int variant = *reinterpret_cast<const int *>(inst + 0x9d4);
        if (variant > 255) return 0;
        // The game's rig selector keeps the last resident variant when the chain ends.
        for (int i = 0; i < variant; ++i) {
            const auto next = nativePtr(rig + 0x730);
            if (!next) break;
            rig = next;
        }
        const unsigned jointCount = nativeWord(inst + 0x9c4);
        const auto joints = nativePtr(inst + 0x9c0);
        const unsigned count = nativeWord(rig + 0x704);
        if (!joints || !count || !jointCount || count > 255 || jointCount > 255) return 0;
        auto layer=nativePtr(rig+0x728);
        if (!layer) return 0;
        unsigned used=0;
        auto layers=nativeWord(inst+0x110), available=nativeWord(rig+0x724);
        if (layers>64 || available>32768) return 0;
        float world[16];
        memcpy(world,reinterpret_cast<const void *>(inst+0x90),sizeof(world));
        auto master=nativePtr(rig+0x734);
        auto scaleRig=master ? master : rig;
        if(nativeWord(scaleRig+0x670) && nativePtr(scaleRig+0x66c)) {
            float scale=*reinterpret_cast<const float *>(nativePtr(scaleRig+0x66c)+0xa8);
            if(!std::isfinite(scale) || scale==0) return 0;
            for(unsigned r=0;r<3;++r) for(unsigned c=0;c<3;++c) world[4*r+c]/=scale;
        }
        if (skin) {
            for (unsigned l=0;l<layers;++l) {
                unsigned id=*reinterpret_cast<const unsigned short *>(inst+0x114+2*l);
                if (id >= available) continue;
                for (auto off : {8,16}) {
                    const auto handle = nativePtr(layer+20*id+off);
                    rigidHandle(handle,world,skin->parts.data(),static_cast<unsigned>(skin->parts.size()),
                                skin->partCount);
                }
            }
        }
        auto remap=nativePtr(rig+0x72c);
        for(unsigned j=0;j<count;++j) {
            float m[16]{};
            unsigned source=remap ? *reinterpret_cast<const unsigned char *>(remap+j) : j;
            if (source >= jointCount) {
                if (skin) skin->partCount = 0;
                continue;
            }
            auto joint=reinterpret_cast<const float *>(joints+64*source);
            for(unsigned r=0;r<4;++r) for(unsigned c=0;c<4;++c) {
                for(unsigned k=0;k<4;++k) m[4*r+c]+=joint[4*r+k]*world[4*k+c];
                if (!std::isfinite(m[4*r+c])) {
                    if (skin) skin->partCount = 0;
                    return 0;
                }
            }
            if (skin && skin->partCount) memcpy(skin->joints[j].data(),m,sizeof(m));
            for(unsigned l=0;l<layers && used<capacity;++l) {
                unsigned id=*reinterpret_cast<const unsigned short *>(inst+0x114+2*l);
                if(id>=available) continue;
                for(auto off : {4,12}) {
                    auto set=nativePtr(layer+20*id+off);
                    if(set) rigidHandle(nativePtr(set+4*j),m,out,capacity,used);
                }
            }
        }
        if (skin && skin->partCount) skin->jointCount = count;
        return used;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static unsigned actorPool(uintptr_t &pool) {
    __try {
        pool=nativePtr(0xfb2f60);
        auto n=nativeWord(0xfb2e3c);
        return pool && n<=4096 ? n : 0;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return 0;}
}
