#pragma once

#include <array>
#include <bitset>

namespace native_shadow {
constexpr DWORD identity = 0x00e40000;
constexpr DWORD replicated(unsigned component) {
    return static_cast<DWORD>(0x55 * component) << 16;
}
constexpr DWORD reg(unsigned type, unsigned index) {
    return 0x80000000 | ((type << D3DSP_REGTYPE_SHIFT) & D3DSP_REGTYPE_MASK) |
           ((type << D3DSP_REGTYPE_SHIFT2) & D3DSP_REGTYPE_MASK2) | index;
}
constexpr unsigned typeOf(DWORD token) {
    return ((token & D3DSP_REGTYPE_MASK) >> D3DSP_REGTYPE_SHIFT) |
           ((token & D3DSP_REGTYPE_MASK2) >> D3DSP_REGTYPE_SHIFT2);
}
constexpr DWORD instruction(DWORD opcode, unsigned operands) {
    return opcode | (operands << D3DSI_INSTLENGTH_SHIFT);
}
constexpr DWORD source(DWORD destination) {
    return (destination & (0x80000000 | D3DSP_REGTYPE_MASK | D3DSP_REGTYPE_MASK2 |
                           D3DSP_REGNUM_MASK)) | identity;
}
inline size_t words(DWORD token) {
    return 1 + ((token & D3DSI_OPCODE_MASK) == D3DSIO_COMMENT
                    ? ((token & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT)
                    : ((token & D3DSI_INSTLENGTH_MASK) >> D3DSI_INSTLENGTH_SHIFT));
}

// Add four samples to the low-tap cascade filters, before the game's distance
// fade. The packed variant needs to decode each depth before the comparison.
inline bool softenCascade(IDirect3DDevice9 *device, const std::vector<DWORD> &input,
                          const std::vector<size_t> &body, unsigned sampler,
                          const std::bitset<32> &temps, const std::bitset<224> &constants,
                          IDirect3DPixelShader9 **result) {
    const auto op = [&](size_t n) { return input[body[n]] & D3DSI_OPCODE_MASK; };
    const auto sameRegister = [&](DWORD lhs, DWORD rhs) { return source(lhs) == source(rhs); };
    std::vector<size_t> reads;
    for (size_t n=0;n<body.size();++n) {
        const size_t i=body[n];
        if ((input[i]==instruction(D3DSIO_TEXLDL,3) || input[i]==instruction(D3DSIO_TEX,3)) &&
            typeOf(input[i+3])==D3DSPR_SAMPLER && (input[i+3]&D3DSP_REGNUM_MASK)==sampler)
            reads.push_back(n);
    }
    const bool gather=reads.size()==1 && op(reads.front())==D3DSIO_TEX;
    if (!gather && reads.size()!=4) return false;
    const bool packed=!gather && reads.front()+1<body.size() && op(reads.front()+1)==D3DSIO_MAD;
    size_t read=reads.back();
    size_t compare=read+4;
    size_t readResult=0;
    if (!gather) {
        for (const size_t n : reads) {
            const size_t resultOp=n+(packed ? 4 : 1);
            if (resultOp>=body.size() || op(n)!=D3DSIO_TEXLDL) return false;
            if (packed) {
                if (op(n+1)!=D3DSIO_MAD || op(n+2)!=D3DSIO_FRC ||
                    op(n+3)!=D3DSIO_ADD || op(n+4)!=D3DSIO_DP3) return false;
            } else if (op(n+1)!=D3DSIO_MOV || !sameRegister(input[body[n]+1],input[body[n+1]+2])) {
                return false;
            }
            if ((input[body[resultOp]+1]&D3DSP_WRITEMASK_ALL)==D3DSP_WRITEMASK_3) {
                read=n;
                readResult=body[resultOp];
            }
        }
        if (!readResult) return false;
        compare=reads.back()+(packed ? 6 : 3);
        const size_t limit=compare+3;
        while (compare<limit && compare<body.size() && op(compare)!=D3DSIO_CMP) ++compare;
    }
    if (compare>=body.size() || op(compare-1)!=D3DSIO_ADD || op(compare)!=D3DSIO_CMP) return false;
    size_t weight=compare+3;
    while (weight<=compare+5 && weight<body.size() && op(weight)!=D3DSIO_DP4) ++weight;
    if (weight>compare+5 || weight>=body.size()) return false;
    const size_t add=body[compare-1], cmp=body[compare], blend=body[weight], lookup=body[read];
    if (!sameRegister(input[add+1],input[cmp+2]) || !sameRegister(input[cmp+1],input[blend+2]) ||
        typeOf(input[cmp+3])!=D3DSPR_CONST || typeOf(input[cmp+4])!=D3DSPR_CONST ||
        !sameRegister(input[add+2],input[(gather ? lookup : readResult)+1]) ||
        (gather && sameRegister(input[blend+1],input[blend+3]))) return false;

    DWORD r[5]{}, c[2]{};
    unsigned nr=0,nc=0;
    for (unsigned n=0;n<temps.size() && nr<5;++n)
        if (!temps[n]) r[nr++]=reg(D3DSPR_TEMP,n);
    for (unsigned n=0;n<constants.size() && nc<2;++n)
        if (!constants[n]) c[nc++]=reg(D3DSPR_CONST,n);
    if (nr!=5 || nc!=2) return false;
    const DWORD uv=r[0], coord=r[1], sample=r[2], work=r[3], taps=r[4];
    const DWORD kernel=c[0], tile=c[1];
    constexpr DWORD x=D3DSP_WRITEMASK_0, y=D3DSP_WRITEMASK_1;
    constexpr DWORD all=D3DSP_WRITEMASK_ALL, negate=0x01000000;
    const auto scalar = [](DWORD token,unsigned channel) { return token | replicated(channel); };
    const auto remap = [](DWORD token,DWORD target) {
        return (token&~D3DSP_REGNUM_MASK) | (target&D3DSP_REGNUM_MASK);
    };
    std::vector<DWORD> code{input.front()};
    size_t i=1;
    for (;(input[i]&D3DSI_OPCODE_MASK)==D3DSIO_COMMENT;i+=words(input[i]))
        code.insert(code.end(),input.begin()+i,input.begin()+i+words(input[i]));
    const auto define = [&](DWORD dst, const std::array<float,4> &values) {
        code.insert(code.end(),{instruction(D3DSIO_DEF,5),dst|all});
        for (float value : values) {
            DWORD bits;
            std::memcpy(&bits,&value,sizeof(bits));
            code.push_back(bits);
        }
    };
    define(kernel,{2.f/1024,2.f/4096,0.0875f,0.65f});
    define(tile,{4.f,0.25f,0.5f/4096,0.25f-0.5f/4096});
    for (;i<input.size();i+=words(input[i])) {
        if (i==lookup)
            code.insert(code.end(),{instruction(D3DSIO_MOV,2),uv|all,input[lookup+2]});
        if (i==add) {
            // Clamp the extra vertical taps to the receiver's cascade.
            code.insert(code.end(),{
                instruction(D3DSIO_MUL,3),work|x,scalar(uv,1),scalar(tile,0),
                instruction(D3DSIO_FRC,2),work|y,scalar(work,0),
                instruction(D3DSIO_ADD,3),work|x,work|identity,scalar(work,1)|negate,
                instruction(D3DSIO_MAD,4),uv|D3DSP_WRITEMASK_2,scalar(work,0),scalar(tile,1),scalar(tile,2),
                instruction(D3DSIO_MAD,4),uv|D3DSP_WRITEMASK_3,scalar(work,0),scalar(tile,1),scalar(tile,3),
                instruction(D3DSIO_MOV,2),coord|D3DSP_WRITEMASK_2|D3DSP_WRITEMASK_3,input[cmp+3]
            });
            if (gather)
                code.insert(code.end(),{instruction(D3DSIO_SUB,3),taps|all,uv|identity,uv|identity});
            for (unsigned tap=0;tap<4;++tap) {
                const unsigned axis=tap/2;
                const DWORD offset=scalar(kernel,axis)|((tap&1) ? negate : 0);
                code.insert(code.end(),{
                    instruction(D3DSIO_MOV,2),coord|(axis ? x:y),uv|identity,
                    instruction(D3DSIO_ADD,3),coord|(x<<axis),uv|identity,offset,
                    instruction(D3DSIO_MAX,3),coord|y,coord|identity,scalar(uv,2),
                    instruction(D3DSIO_MIN,3),coord|y,coord|identity,scalar(uv,3),
                    input[lookup],sample|all,coord|identity,input[lookup+3]
                });
                if (packed) {
                    const size_t mad=body[read+1], frc=body[read+2], decode=body[read+3], dp=body[read+4];
                    code.insert(code.end(),{
                        input[mad],remap(input[mad+1],sample),remap(input[mad+2],sample),input[mad+3],input[mad+4],
                        input[frc],remap(input[frc+1],work),remap(input[frc+2],sample),
                        input[decode],remap(input[decode+1],sample),remap(input[decode+2],sample),remap(input[decode+3],work),
                        input[dp],work|x,remap(input[dp+2],sample),input[dp+3],
                        instruction(D3DSIO_MOV,2),taps|(x<<tap),scalar(work,0)
                    });
                } else if (gather) {
                    code.insert(code.end(),{
                        instruction(D3DSIO_ADD,3),sample|all,sample|identity,input[add+3],
                        instruction(D3DSIO_CMP,4),sample|all,sample|identity,input[cmp+3],input[cmp+4],
                        instruction(D3DSIO_ADD,3),taps|all,taps|identity,sample|identity
                    });
                } else {
                    // Copy the same channel the native shader uses for its center sample.
                    const unsigned channel=(input[readResult+2]>>22)&3;
                    code.insert(code.end(),{instruction(D3DSIO_MOV,2),taps|(x<<tap),scalar(sample,channel)});
                }
            }
            if (!gather) code.insert(code.end(),{
                instruction(D3DSIO_ADD,3),taps|all,taps|identity,input[add+3],
                instruction(D3DSIO_CMP,4),taps|all,taps|identity,input[cmp+3],input[cmp+4]
            });
        }
        code.insert(code.end(),input.begin()+i,input.begin()+i+words(input[i]));
        if (i==blend) {
            const DWORD dst=input[i+1];
            unsigned channel=0;
            while (channel<3 && !(dst&(x<<channel))) ++channel;
            const DWORD original=(source(dst)&~identity)|replicated(channel);
            if (!gather)
                code.insert(code.end(),{instruction(D3DSIO_DP4,3),taps|x,taps|identity,scalar(kernel,2)});
            else
                code.insert(code.end(),{
                    instruction(D3DSIO_DP4,3),taps|x,taps|identity,input[blend+3],
                    instruction(D3DSIO_MUL,3),taps|x,scalar(taps,0),scalar(kernel,2)
                });
            code.insert(code.end(),{instruction(D3DSIO_MAD,4),dst,original,scalar(kernel,3),scalar(taps,0)});
        }
    }
    return SUCCEEDED(device->CreatePixelShader(code.data(),result));
}

// Keep the game's depth comparison, light attenuation and receiver mask.
inline bool soften(IDirect3DDevice9 *device, IDirect3DPixelShader9 *shader, unsigned sampler,
                   IDirect3DPixelShader9 **result, bool receiverMask = false, bool directional = false) {
    UINT bytes = 0;
    if (FAILED(shader->GetFunction(nullptr, &bytes)) || bytes < 12 || bytes % 4 || bytes > 65536)
        return false;
    std::vector<DWORD> input(bytes / 4);
    if (FAILED(shader->GetFunction(input.data(), &bytes)) || input.front() != D3DPS_VERSION(3, 0) ||
        input.back() != D3DSIO_END)
        return false;
    std::bitset<32> temps;
    std::bitset<224> constants;
    std::bitset<16> samplers;
    size_t atlasDeclaration = 0;
    size_t firstArithmetic = 0;
    auto projectedLookup = [&](size_t i) {
        return input[i] == instruction(D3DSIO_TEX | D3DSI_TEXLD_PROJECT, 3) &&
               typeOf(input[i + 3]) == D3DSPR_SAMPLER &&
               (input[i + 3] & D3DSP_REGNUM_MASK) == sampler &&
               typeOf(input[i + 1]) == D3DSPR_TEMP;
    };
    std::vector<size_t> body;
    unsigned explicitReads = 0;
    size_t lastRead = 0;
    bool found = false;
    unsigned temp[3]{}, freeTemps = 0, kernel = 0;
    for (size_t i = 1; i < input.size(); i += words(input[i])) {
        const auto opcode = input[i] & D3DSI_OPCODE_MASK;
        const size_t count = words(input[i]);
        if (count > input.size() - i) return false;
        if (opcode == D3DSIO_COMMENT || opcode == D3DSIO_END) continue;
        if (opcode != D3DSIO_DCL && opcode != D3DSIO_DEF && !firstArithmetic) firstArithmetic = i;
        if (opcode == D3DSIO_DCL && count == 3 && typeOf(input[i+2]) == D3DSPR_SAMPLER &&
            (input[i+2] & D3DSP_REGNUM_MASK) == sampler)
            atlasDeclaration = i;
        found |= projectedLookup(i);
        if (input[i] == instruction(D3DSIO_TEXLDL, 3) &&
            typeOf(input[i + 3]) == D3DSPR_SAMPLER &&
            (input[i + 3] & D3DSP_REGNUM_MASK) == sampler) {
            ++explicitReads;
            lastRead = body.size();
        }
        body.push_back(i);
        const size_t operands = opcode == D3DSIO_DEF ? 1 : count - 1;
        for (size_t k = 1; k <= operands; ++k) {
            const DWORD token = input[i + k];
            if (!(token & 0x80000000)) continue;
            const unsigned index = token & D3DSP_REGNUM_MASK;
            if (typeOf(token) == D3DSPR_TEMP && index < temps.size()) temps.set(index);
            if (typeOf(token) == D3DSPR_CONST && index < constants.size()) constants.set(index);
            if (typeOf(token) == D3DSPR_SAMPLER && index < samplers.size()) samplers.set(index);
        }
    }
    if (directional && !found)
        return softenCascade(device,input,body,sampler,temps,constants,result);
    size_t extraSamples = 0, blend = 0;
    DWORD atlasSource = 0, uv = 0, receiverBias = 0, lit = 0, occluded = 0;
    if (!found && explicitReads == 4 && lastRead + 12 < body.size()) {
        const auto opcode = [&](size_t n) { return input[body[n]] & D3DSI_OPCODE_MASK; };
        // The game collects four depths, compares all four against the receiver
        // and interpolates the decisions. Keep that central comparison intact.
        const size_t j = lastRead + 3;
        if (opcode(j) == D3DSIO_MUL && opcode(j + 1) == D3DSIO_FRC &&
            opcode(j + 2) == D3DSIO_MAX && opcode(j + 3) == D3DSIO_ADD &&
            opcode(j + 4) == D3DSIO_CMP && opcode(j + 9) == D3DSIO_DP4 &&
            source(input[body[j + 4] + 1]) == input[body[j + 9] + 2]) {
            extraSamples = body[j + 3];
            blend = body[j + 9];
            uv = input[body[j] + 2];
            receiverBias = input[extraSamples + 3];
            lit = input[body[j + 4] + 3];
            occluded = input[body[j + 4] + 4];
            atlasSource = input[body[lastRead] + 3];
        }
    }
    if (!found && !extraSamples) return false;
    if (receiverMask) {
        const DWORD temp0 = reg(D3DSPR_TEMP,0);
        const DWORD input0 = reg(D3DSPR_INPUT,0);
        const DWORD input1 = reg(D3DSPR_INPUT,1);
        const DWORD x = D3DSP_WRITEMASK_0, y = D3DSP_WRITEMASK_1;
        const DWORD w = D3DSP_WRITEMASK_3, all = D3DSP_WRITEMASK_ALL;
        if (!blend || !atlasDeclaration || samplers[1] || !firstArithmetic ||
            input[blend+1] != (reg(D3DSPR_TEMP,1) | w | D3DSPDM_PARTIALPRECISION) ||
            firstArithmetic+6 >= input.size() ||
            input[firstArithmetic] != instruction(D3DSIO_RCP,2) ||
            input[firstArithmetic+1] != (temp0 | x) || input[firstArithmetic+2] != (input1 | replicated(1)) ||
            input[firstArithmetic+3] != instruction(D3DSIO_MUL,3) ||
            input[firstArithmetic+4] != (temp0 | all) || input[firstArithmetic+5] != temp0 ||
            input[firstArithmetic+6] != (input0 | identity))
            return false;
        unsigned spare = 0;
        while (spare < temps.size() && temps[spare]) ++spare;
        if (spare == temps.size() || input[1] == D3DSIO_END) return false;
        const DWORD temp = reg(D3DSPR_TEMP,spare);
        const DWORD occ = reg(D3DSPR_TEMP,1) | replicated(3);
        const DWORD mask = reg(D3DSPR_SAMPLER,1);
        const DWORD zero = reg(D3DSPR_CONST,0) | replicated(1);
        std::vector<DWORD> code{input.front()};
        for (size_t i = 1; i < input.size(); i += words(input[i])) {
            const auto end = i+words(input[i]);
            code.insert(code.end(),input.begin()+i,input.begin()+end);
            if (i == atlasDeclaration)
                code.insert(code.end(),{instruction(D3DSIO_DCL,2),0x90000000,mask | all});
            if (i == blend)
                code.insert(code.end(),{
                    instruction(D3DSIO_RCP,2),temp | x,input1 | replicated(1),
                    instruction(D3DSIO_MUL,3),temp | x | y,temp,input0 | identity,
                    instruction(D3DSIO_MOV,2),temp | D3DSP_WRITEMASK_2 | w,zero,
                    instruction(D3DSIO_TEXLDL,3),temp | all,temp | identity,mask | identity,
                    instruction(D3DSIO_ADD,3),temp | y,temp,occ | 0x01000000,
                    instruction(D3DSIO_MAD,4),reg(D3DSPR_TEMP,1) | w,temp | replicated(3),
                    temp | replicated(1),occ});
        }
        return SUCCEEDED(device->CreatePixelShader(code.data(),result));
    }
    for (unsigned i = 0; i < temps.size() && freeTemps < 3; ++i)
        if (!temps[i]) temp[freeTemps++] = i;
    for (unsigned i = 1; i < constants.size(); ++i)
        if (!constants[i]) { kernel = i; break; }
    if (freeTemps != 3 || !kernel) return false;

    const DWORD pair = reg(D3DSPR_TEMP, temp[0]);
    const DWORD sample = reg(D3DSPR_TEMP, temp[1]);
    const DWORD sum = reg(D3DSPR_TEMP, temp[2]);
    const DWORD coeff = reg(D3DSPR_CONST, kernel);
    const DWORD x = D3DSP_WRITEMASK_0;
    const DWORD xy = x | D3DSP_WRITEMASK_1;
    const DWORD zw = D3DSP_WRITEMASK_2 | D3DSP_WRITEMASK_3;
    const DWORD all = D3DSP_WRITEMASK_ALL;
    constexpr DWORD negate = 0x01000000;
    std::vector<DWORD> code{input.front()};
    size_t i = 1;
    while ((input[i] & D3DSI_OPCODE_MASK) == D3DSIO_COMMENT) {
        const size_t end = i + words(input[i]);
        code.insert(code.end(), input.begin() + i, input.begin() + end);
        i = end;
    }
    code.insert(code.end(), {instruction(D3DSIO_DEF, 5), coeff | all});
    for (float value : {1.25f / 1024, 1.25f / 4096, 0.125f, 0.5f}) {
        DWORD bits;
        std::memcpy(&bits, &value, sizeof(bits));
        code.push_back(bits);
    }
    for (; i < input.size(); i += words(input[i])) {
        const size_t end = i + words(input[i]);
        if (i == extraSamples) {
            code.insert(code.end(), {instruction(D3DSIO_MOV, 2), pair | zw, lit});
            for (unsigned tap = 0; tap < 4; ++tap) {
                const unsigned axis = tap / 2;
                const DWORD other = axis ? x : D3DSP_WRITEMASK_1;
                const DWORD offset = coeff | replicated(axis) | ((tap & 1) ? negate : 0);
                code.insert(code.end(), {instruction(D3DSIO_MOV, 2), pair | other, uv,
                                         instruction(D3DSIO_ADD, 3), pair | (xy & ~other), uv, offset,
                                         instruction(D3DSIO_TEXLDL, 3), sample | all, pair | identity, atlasSource,
                                         instruction(D3DSIO_MOV, 2), sum | (x << tap), sample | replicated(0)});
            }
            code.insert(code.end(), {instruction(D3DSIO_ADD, 3), sum | all, sum | identity, receiverBias,
                                     instruction(D3DSIO_CMP, 4), sum | all, sum | identity, lit, occluded,
                                     instruction(D3DSIO_DP4, 3), sum | x, sum | identity, coeff | replicated(2)});
        }
        if (!projectedLookup(i)) {
            code.insert(code.end(), input.begin() + i, input.begin() + end);
            if (i == blend) {
                const DWORD dst = input[i + 1];
                const unsigned component = dst & D3DSP_WRITEMASK_0 ? 0 :
                                           dst & D3DSP_WRITEMASK_1 ? 1 :
                                           dst & D3DSP_WRITEMASK_2 ? 2 : 3;
                const DWORD center = (source(dst) & ~identity) | replicated(component);
                code.insert(code.end(), {instruction(D3DSIO_MAD, 4), dst, center, coeff | replicated(3),
                                         sum | replicated(0)});
            }
            continue;
        }
        const DWORD dst = input[i + 1];
        const DWORD coord = input[i + 2];
        const DWORD atlas = input[i + 3];
        code.insert(code.end(), {instruction(D3DSIO_MOV, 2), pair | all, coord});
        for (unsigned tap = 0; tap < 4; ++tap) {
            const unsigned axis = tap / 2;
            const DWORD offset = coeff | replicated(axis) | ((tap & 1) ? negate : 0);
            code.insert(code.end(), {instruction(D3DSIO_MAD, 4), pair | (axis ? xy & ~x : x),
                                     offset, pair | replicated(3), coord,
                                     input[i], sample | all, pair | identity, atlas});
            if (!tap)
                code.insert(code.end(), {instruction(D3DSIO_MOV, 2), sum | x, sample | replicated(0)});
            else
                code.insert(code.end(), {instruction(D3DSIO_ADD, 3), sum | x, sum | replicated(0),
                                         sample | replicated(0)});
            code.insert(code.end(), {instruction(D3DSIO_MOV, 2), pair | (axis ? xy & ~x : x), coord});
        }
        code.insert(code.end(), input.begin() + i, input.begin() + end);
        const DWORD center = source(dst);
        code.insert(code.end(), {instruction(D3DSIO_MUL, 3), sum | x, sum | replicated(0), coeff | replicated(2),
                                 instruction(D3DSIO_MAD, 4), dst, center, coeff | replicated(3),
                                 sum | replicated(0)});
    }
    return SUCCEEDED(device->CreatePixelShader(code.data(), result));
}
} // namespace native_shadow
