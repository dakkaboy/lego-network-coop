cbuffer Params : register(b0) {
    row_major float4x4 inverseViewProjection;
    uint width, height, pitch, columns;
    uint colorPitch, hasWorldTextures, reflections, bounce, contact;
    float sunX, sunY, sunZ, sunIntensity;
    uint collectHits;
    uint spotlightCount;
    uint materialPitch;
};
ByteAddressBuffer depthBytes : register(t0);
RaytracingAccelerationStructure scene : register(t1);
ByteAddressBuffer sceneBgra : register(t2);
ByteAddressBuffer worldTextures : register(t4);
ByteAddressBuffer lighting : register(t5);
ByteAddressBuffer materialBytes : register(t6);
ByteAddressBuffer worldColors : register(t3);
RWByteAddressBuffer terrainColors : register(u2);
RWByteAddressBuffer vertices : register(u0);
RWTexture2D<float4> sceneColor : register(u1);
RWByteAddressBuffer hitCounters : register(u3);

bool positionAt(uint2 pixel, out float3 world, bool checkPrecision = false) {
    float z = (depthBytes.Load(pixel.y * pitch + pixel.x * 4) & 0xffffff) / 16777215.0;
    float2 uv = (float2(pixel) + 0.5) / float2(width,height);
    float4 h = mul(float4(uv * float2(2,-2) + float2(-1,1), z, 1), inverseViewProjection);
    world = h.xyz / (abs(h.w) > 1e-8 ? h.w : 1);
    if (z <= 0 || z >= 1 || abs(h.w) <= 1e-8) return false;
    if (!checkPrecision) return true;

    // At long range one D24 step can move the reconstructed point farther
    // than a pixel. Such depth terraces cannot supply a ray surface or normal.
    // The common homogeneous divisor cancels when comparing these derivatives.
    float4 depth = inverseViewProjection[2];
    float4 horizontal = inverseViewProjection[0];
    float4 vertical = inverseViewProjection[1];
    float3 depthStep = (depth.xyz - world*depth.w) / 16777215.0;
    float3 pixelX = (horizontal.xyz - world*horizontal.w) * (2.0/width);
    float3 pixelY = (vertical.xyz - world*vertical.w) * (2.0/height);
    return dot(depthStep,depthStep) <= 0.25*min(dot(pixelX,pixelX),dot(pixelY,pixelY));
}

[numthreads(8,8,1)]
void mesh(uint3 id : SV_DispatchThreadID) {
    uint2 base = id.xy * 8;
    if (base.x >= width-1 || base.y >= height-1) return;
    uint2 edge = min(base+8, uint2(width-1,height-1));
    float3 p[4];
    bool v[4];
    v[0] = positionAt(base,p[0],true);
    v[1] = positionAt(uint2(edge.x,base.y),p[1],true);
    v[2] = positionAt(uint2(base.x,edge.y),p[2],true);
    v[3] = positionAt(edge,p[3],true);
    uint offset = (id.y * columns + id.x) * 72;
    [unroll] for (uint tri = 0; tri < 2; ++tri) {
        uint a = tri, b = tri+1, c = tri+2;
        // Reject depth discontinuities that would bridge foreground and background.
        float3 lengths = float3(distance(p[a],p[b]),distance(p[b],p[c]),distance(p[c],p[a]));
        bool valid = v[a] && v[b] && v[c] && max(lengths.x,max(lengths.y,lengths.z))
                   < 4 * max(0.001,min(lengths.x,min(lengths.y,lengths.z)));
        vertices.Store3(offset+0,asuint(valid ? p[a] : float3(0,0,0)));
        vertices.Store3(offset+12,asuint(valid ? p[b] : float3(0,0,0)));
        vertices.Store3(offset+24,asuint(valid ? p[c] : float3(0,0,0)));
        offset += 36;
    }
}

// The mesh shader emits two triangles per depth tile, in this vertex order.
float3 hitRadiance(uint primitive, float2 barycentrics, uint colorPitch) {
    uint cell = primitive / 2;
    uint2 base = uint2(cell % columns, cell / columns) * 8;
    uint2 edge = min(base + 8, uint2(width - 1, height - 1));
    float2 b = barycentrics;
    float2 uv = (primitive & 1) ? float2(1-b.x, b.x+b.y) : b;
    uint2 xy = uint2(round(lerp(float2(base),float2(edge),uv)));
    uint packed = sceneBgra.Load(xy.y * colorPitch + 4 * xy.x);
    float3 rgb = float3((packed >> 16) & 255, (packed >> 8) & 255, packed & 255) / 255.0;
    return rgb * rgb;
}

float3 unpackColor(uint c) {
    return float3((c>>16)&255,(c>>8)&255,c&255)/255.0;
}
float3 decode565(uint c) {
    return float3((c>>11)&31,(c>>5)&63,c&31)/float3(31,63,31);
}
uint worldSample(uint primitiveId,float2 bary) {
    uint fallback=worldColors.Load(4*primitiveId);
    if(!hasWorldTextures) return fallback;
    uint at=28*primitiveId;
    uint descriptor=worldTextures.Load(at);
    if(!descriptor) return fallback;
    uint4 tex=worldTextures.Load4(descriptor);
    float2 uv=asfloat(worldTextures.Load2(at+4))*(1-bary.x-bary.y)
             +asfloat(worldTextures.Load2(at+12))*bary.x+asfloat(worldTextures.Load2(at+20))*bary.y;
    uint2 xy=min((uint2)(frac(uv)*tex.xy),tex.xy-1);
    uint block=tex.z+((xy.y/4)*((tex.x+3)/4)+xy.x/4)*tex.w+(tex.w==16 ? 8 : 0);
    uint2 data=worldTextures.Load2(block);
    uint c0=data.x&65535,c1=data.x>>16;
    uint selector=(data.y>>(2*((xy.y%4)*4+xy.x%4)))&3;
    float3 a=decode565(c0), b=decode565(c1);
    float3 rgb;
    if(selector==0) rgb=a;
    else if(selector==1) rgb=b;
    else if(tex.w==16 || c0>c1) rgb=lerp(a,b,(selector-1)/3.0);
    else if(selector==2) rgb=(a+b)*0.5;
    else return fallback;
    uint3 c=(uint3)round(saturate(rgb)*255);
    return 0xff000000|(c.r<<16)|(c.g<<8)|c.b;
}
bool sampleHitColor(uint instanceId, uint geometry, uint primitive, float2 bary,
                    out float3 radiance) {
    if (instanceId == 0 && geometry == 0) {
        radiance = hitRadiance(primitive,bary,colorPitch);
        return true;
    }

    uint packed;
    if (instanceId & 0x800000) {
        packed = 0xff000000 | ((instanceId << 1) & 0xffffff);
    } else if (instanceId == 1) {
        packed = worldSample(primitive,bary);
    } else {
        packed = terrainColors.Load(primitive * 4);
    }
    float3 rgb = unpackColor(packed);
    radiance = rgb * rgb;
    return (packed >> 24) != 0;
}

[numthreads(8,8,1)]
void capture(uint3 id : SV_DispatchThreadID) {
    uint2 xy=id.xy*4;
    if (xy.x>=width || xy.y>=height) return;
    float3 p;
    if (!positionAt(xy,p,true)) return;
    float2 ndc=(float2(xy)+0.5)/float2(width,height)*float2(2,-2)+float2(-1,1);
    float4 h=mul(float4(ndc,0,1),inverseViewProjection);
    if(abs(h.w)<1e-8) return;
    RayDesc ray;
    ray.Origin=h.xyz/h.w;
    float len=distance(p,ray.Origin);
    if(len<0.001) return;
    ray.Direction=(p-ray.Origin)/len;
    ray.TMin=0.001; ray.TMax=len+0.03;
    RayQuery<RAY_FLAG_CULL_OPAQUE> q;
    q.TraceRayInline(scene,0,1,ray);
    while(q.Proceed()) q.CommitNonOpaqueTriangleHit();
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT && q.CommittedGeometryIndex() == 1 &&
        abs(q.CommittedRayT()-len) < 0.03) {
        uint value=sceneBgra.Load(xy.y*colorPitch+4*xy.x)|0xff000000;
        uint previous; terrainColors.InterlockedExchange(q.CommittedPrimitiveIndex()*4,value,previous);
    }
}

float4x4 lightMatrix(uint offset) {
    return float4x4(asfloat(lighting.Load4(offset)),asfloat(lighting.Load4(offset+16)),
                    asfloat(lighting.Load4(offset+32)),asfloat(lighting.Load4(offset+48)));
}

void countOffscreenHit(float3 hitPosition, uint instanceId, uint kind) {
    float4x4 viewProjection = lightMatrix(0);
    float4 clip = mul(float4(hitPosition,1),viewProjection);
    if (clip.w > 0 && abs(clip.x) <= clip.w && abs(clip.y) <= clip.w &&
        clip.z >= 0 && clip.z <= clip.w) return;
    bool actor = (instanceId & 0x800000) != 0;
    uint counter = kind + (actor ? 0 : 1);
    uint previous;
    hitCounters.InterlockedAdd(counter*4,1,previous);
    if (actor && clip.w <= 0) {
        uint behindCameraCounter = 16 + kind/2;
        hitCounters.InterlockedAdd(behindCameraCounter*4,1,previous);
    }
}

bool realSceneOccludes(float3 origin, float3 direction, float bias, float distanceToLight,
                       uint casterMask, bool sampleRay) {
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = bias;
    ray.TMax = distanceToLight;
    RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> shadow;
    shadow.TraceRayInline(scene,0,casterMask,ray);
    while (shadow.Proceed()) {
        // Screen depth triangles are only a fallback for contact occlusion and reflections.
        if (shadow.CandidateInstanceID() != 0 || shadow.CandidateGeometryIndex() != 0)
            shadow.CommitNonOpaqueTriangleHit();
    }
    if (shadow.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    if (sampleRay)
        countOffscreenHit(origin+direction*shadow.CommittedRayT(),shadow.CommittedInstanceID(),0);
    return true;
}

bool intersectsActorBounds(float3 origin, float3 direction, float rayMin, float rayMax) {
    float4 low = asfloat(lighting.Load4(1008));
    if (low.w == 0) return true;
    float3 high = asfloat(lighting.Load3(1024));
    float3 margin = 0.02 + max(abs(low.xyz),abs(high))*0.00001;
    float3 lo = low.xyz-margin-origin, hi = high+margin-origin;
    bool3 parallel = abs(direction)<1e-8;
    if (any(parallel & ((lo>0) | (hi<0)))) return false;
    float3 inv = rcp(select(parallel,1.0,direction));
    float3 a = lo*inv, b = hi*inv;
    float3 enter = select(parallel,-1e20,min(a,b));
    float3 leave = select(parallel,1e20,max(a,b));
    return max(rayMin,max(enter.x,max(enter.y,enter.z))) <=
           min(rayMax,min(leave.x,min(leave.y,leave.z)));
}

[numthreads(8,8,1)]
void spotMask(uint3 id : SV_DispatchThreadID) {
    if (id.x >= width || id.y >= height) return;
    uint address = id.y*colorPitch + id.x*4;
    float3 p;
    if (!positionAt(id.xy,p,true)) {
        vertices.Store(address,0);
        return;
    }
    float4 position = asfloat(lighting.Load4(64));
    float4 color = asfloat(lighting.Load4(80));
    float4 clip = mul(float4(p,1),lightMatrix(96));
    float3 delta = position.xyz - p;
    float distanceToLight = length(delta);
    if (clip.w <= 0.0001 || any(abs(clip.xy) > clip.w) || distanceToLight <= 0.04) {
        vertices.Store(address,0);
        return;
    }
    const bool sample = collectHits && ((id.x | id.y) & 7) == 0;
    // The native shader clamps this attenuation to zero before applying its shadow.
    if (mad(distanceToLight,position.w,color.w) <= 0) {
        vertices.Store(address,0);
        if (sample) {
            uint unused;
            hitCounters.InterlockedAdd(52,1,unused);
        }
        return;
    }
    float bias = clamp(distanceToLight * 0.0005,0.008,0.035);
    float3 ray = delta/distanceToLight;
    uint casterMask = lighting.Load(160);
    float3 origin = p+ray*bias;
    float rayMax = distanceToLight-min(0.15,distanceToLight*0.2)-bias;
    bool couldHit = casterMask != 4 || intersectsActorBounds(origin,ray,bias,rayMax);
    bool occluded = false;
    [branch] if (couldHit || sample)
        occluded = realSceneOccludes(origin,ray,bias,rayMax,casterMask,sample && couldHit);
    bool blocked = couldHit && occluded;
    vertices.Store(address,blocked ? 0xffff0000 : 0xff000000);
    if (sample) {
        uint unused;
        hitCounters.InterlockedAdd(44,1,unused);
        if (blocked) hitCounters.InterlockedAdd(48,1,unused);
        if (!couldHit) {
            hitCounters.InterlockedAdd(56,1,unused);
            if (occluded)
                hitCounters.InterlockedAdd(60,1,unused);
        }
    }
}

float3 spotlightLighting(float3 p, float3 n, float3 shadingNormal, float pixelSize, bool sampleRay) {
    float strongest = 0;
    float3 chosenColor = 0;
    float3 chosenPosition = 0;
    uint chosenMask = 0;
    for (uint i = 0; i < spotlightCount; ++i) {
        uint offset = 64 + i*112;
        float4 position = asfloat(lighting.Load4(offset));
        float4 color = asfloat(lighting.Load4(offset+16));
        float3 delta = position.xyz - p;
        float d = length(delta);
        float attenuation = saturate(d * position.w + color.w);
        if (d < 0.02 || attenuation <= 0.01) continue;
        float facing = saturate(dot(shadingNormal,delta/d));
        if (facing <= 0.02) continue;
        float4 projection = mul(float4(p,1),lightMatrix(offset+32));
        if (projection.w <= 1e-4) continue;
        float2 uv = projection.xy / projection.w;
        float cone = saturate((1-dot(uv,uv))*4);
        float3 contribution = max(color.rgb,0) * (attenuation * facing * cone);
        float weight = dot(contribution,float3(0.2126,0.7152,0.0722));
        if (weight > strongest) {
            strongest = weight;
            chosenColor = contribution;
            chosenPosition = position.xyz;
            chosenMask = lighting.Load(offset+96);
        }
    }
    if (strongest < 0.004) return 0;
    float bias = clamp(pixelSize*2,0.006,0.05);
    float3 origin = p+n*bias;
    float3 delta = chosenPosition-origin;
    float distanceToLight = length(delta);
    if (distanceToLight <= 3*bias) return 0;
    // The light point can sit inside the lamp mesh. Only test geometry between
    // the receiver and the surface of a small emitter around that point.
    float emitterRadius = min(0.15,distanceToLight*0.2);
    bool blocked = chosenMask && realSceneOccludes(origin,delta/distanceToLight,bias,
                                                    distanceToLight-emitterRadius,chosenMask,sampleRay);
    if (sampleRay && chosenMask) {
        uint unused;
        hitCounters.InterlockedAdd(16,1,unused);
        hitCounters.InterlockedAdd(blocked ? 20 : 24,1,unused);
    }
    // The native spotlight remains the direct-light pass. This fill adds light
    // only where the actual emitter is visible to the scene geometry.
    return blocked ? 0 : min(chosenColor*0.16,0.24);
}

float2 reflectionMaterial(uint material) {
    // The light shader uses the blue channel as specular strength and alpha
    // times 128 as the Phong exponent.
    float specular = (material & 255) / 255.0;
    float exponent = (material >> 24) * (128.0/255.0);
    return float2(specular,sqrt(2.0/(exponent+2.0)));
}

bool decodeShadingNormal(uint material, float3 geometricNormal, out float3 normal) {
    normal = geometricNormal;
    float4 forward = asfloat(lighting.Load4(992));
    if (forward.w == 0) return false;
    float2 encoded = float2((material >> 16) & 255, (material >> 8) & 255) * (2.0/255.0) - 1;
    float2 xy = (1-encoded*encoded)*sign(encoded);
    float zSquared = 1-dot(xy,xy);
    if (zSquared <= 0) return false;
    float3 right = asfloat(lighting.Load3(960));
    float3 up = asfloat(lighting.Load3(976));
    float3 decoded = normalize(right*xy.x + up*xy.y - forward.xyz*sqrt(zSquared));
    // At edges the deferred material and depth derivative can describe different surfaces.
    if (dot(decoded,geometricNormal) < 0.60) return false;
    normal = decoded;
    return true;
}

float3 spreadReflection(float3 direction, float3 normal, float roughness, uint2 pixel) {
    uint seed = pixel.x*1973u + pixel.y*9277u + 0x9e3779b9u;
    seed = (seed ^ (seed >> 16))*0x7feb352du;
    seed = (seed ^ (seed >> 15))*0x846ca68bu;
    seed ^= seed >> 16;
    float angle = (seed & 65535u) * (6.2831853/65536.0);
    float radius = sqrt((seed >> 16)*(1.0/65535.0))*roughness*roughness*0.5;
    float3 tangent = normalize(cross(abs(direction.y)<0.95 ? float3(0,1,0) : float3(1,0,0),direction));
    float3 spread = normalize(direction + radius*(cos(angle)*tangent + sin(angle)*cross(direction,tangent)));
    return dot(spread,normal)>0 ? spread : direction;
}

[numthreads(8,8,1)]
void shade(uint3 id : SV_DispatchThreadID) {
    if (id.x >= width || id.y >= height) return;
    float3 p, px, py, left, above;
    if (!positionAt(id.xy,p,true)) return;
    bool rightValid = positionAt(min(id.xy+uint2(1,0),uint2(width-1,height-1)),px) && id.x+1 < width;
    bool downValid = positionAt(min(id.xy+uint2(0,1),uint2(width-1,height-1)),py) && id.y+1 < height;
    bool leftValid = positionAt(uint2(max(1u,id.x)-1,id.y),left) && id.x>0;
    bool aboveValid = positionAt(uint2(id.x,max(1u,id.y)-1),above) && id.y>0;
    if ((!rightValid && !leftValid) || (!downValid && !aboveValid)) return;
    // At a silhouette choose the neighbour on the same surface.
    float3 dx = px-p, dy = py-p;
    float3 backX = p-left, backY = p-above;
    if (leftValid && (!rightValid || dot(backX,backX)<dot(dx,dx))) dx=backX;
    if (aboveValid && (!downValid || dot(backY,backY)<dot(dy,dy))) dy=backY;
    float3 n = cross(dy,dx);
    float area = length(n);
    if (area < 1e-10) return;
    n /= area;
    float3 nearPoint;
    float2 uv = (float2(id.xy)+0.5)/float2(width,height);
    float4 nearH = mul(float4(uv*float2(2,-2)+float2(-1,1),0,1),inverseViewProjection);
    if (abs(nearH.w)<1e-8) return;
    nearPoint = nearH.xyz/nearH.w;
    if (dot(n,nearPoint-p)<0) n=-n;
    float pixelSize = min(length(dx),length(dy));
    float occlusion = 0;
    float3 irradiance = 0;
    bool sampleRay = collectHits && ((id.x | id.y) & 7) == 0;
    uint material = 0;
    float3 shadingNormal = n;
    if (materialPitch) {
        material = materialBytes.Load(id.y*materialPitch + 4*id.x);
        bool decoded = decodeShadingNormal(material,n,shadingNormal);
        if (sampleRay && decoded) {
            uint unused;
            hitCounters.InterlockedAdd(40,1,unused);
        }
    }
    if (contact || bounce) {
        float3 tangent = normalize(cross(abs(n.y)<0.9 ? float3(0,1,0) : float3(1,0,0),n));
        float3 bitangent = cross(n,tangent);
        float bias = clamp(pixelSize,0.003,0.04);
        [unroll] for (uint i=0;i<2;++i) {
            RayDesc ray;
            ray.Origin=p+n*bias;
            ray.Direction=normalize(n + (i==0 ? tangent : -tangent)*0.75 + bitangent*0.25);
            ray.TMin=bias;
            ray.TMax=bounce ? 2.5 : 0.35;
            RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
            q.TraceRayInline(scene,0,255,ray);
            while(q.Proceed()) {}
            if(q.CommittedStatus()!=COMMITTED_TRIANGLE_HIT) continue;
            float distanceToHit = q.CommittedRayT();
            if (contact && distanceToHit < 0.35) {
                occlusion += 0.08 * (1-distanceToHit/0.35);
                if (sampleRay && (q.CommittedInstanceID() != 0 || q.CommittedGeometryIndex() != 0))
                    countOffscreenHit(ray.Origin+ray.Direction*distanceToHit,q.CommittedInstanceID(),0);
            }
            if (bounce) {
                float3 radiance;
                if (sampleHitColor(q.CommittedInstanceID(),q.CommittedGeometryIndex(),
                                   q.CommittedPrimitiveIndex(),q.CommittedTriangleBarycentrics(),radiance)) {
                    // Baked albedo has no measured lighting for off-screen geometry.
                    float weight = q.CommittedInstanceID() == 0 ? 0.10 : 0.035;
                    irradiance += weight * saturate(1-distanceToHit/2.5) * radiance;
                }
            }
        }
    }
    if (sunIntensity > 0) {
        float3 sun = float3(sunX,sunY,sunZ);
        float facing = dot(n,sun);
        if (facing > 0.05) {
            float bias = clamp(pixelSize * 2.0,0.008,0.07);
            if (realSceneOccludes(p+n*bias,sun,bias,35,7,sampleRay)) {
                // This visibility replaces the native cascade. Keep some of
                // the composed lighting, which also includes indirect light.
                float directionalOcclusion = 0.65 * sunIntensity * smoothstep(0.05,0.4,facing);
                occlusion = 1 - (1-occlusion) * (1-directionalOcclusion);
            }
        }
    }
    float4 color=sceneColor[id.xy];
    float3 shaded=color.rgb*(1-occlusion);
    if(bounce) shaded=sqrt(saturate(shaded*shaded + irradiance*color.rgb*color.rgb));
    if (spotlightCount) {
        float3 local = spotlightLighting(p,n,shadingNormal,pixelSize,sampleRay);
        shaded = sqrt(saturate(shaded*shaded + local*color.rgb*color.rgb));
    }
    if (!reflections) {
        sceneColor[id.xy]=float4(shaded,color.a);
        return;
    }
    RayDesc reflection;
    reflection.Origin=p+n*max(0.002,pixelSize*1.5);
    float3 view=normalize(p-nearPoint);
    reflection.Direction=reflect(view,n);
    float materialWeight=1;
    if (materialPitch) {
        float2 traits=reflectionMaterial(material);
        float3 direction=spreadReflection(reflect(view,shadingNormal),n,traits.y,id.xy);
        if (dot(direction,n)>0) reflection.Direction=direction;
        materialWeight=lerp(0.20,1.25,sqrt(traits.x))*(1-0.65*traits.y);
        if (sampleRay) {
            uint unused;
            hitCounters.InterlockedAdd(28,1,unused);
            if (traits.y > 0.35 || traits.x < 0.10)
                hitCounters.InterlockedAdd(32,1,unused);
            else if (traits.y < 0.22 && traits.x > 0.16)
                hitCounters.InterlockedAdd(36,1,unused);
        }
    }
    reflection.TMin=0.001; reflection.TMax=30;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> mirror;
    mirror.TraceRayInline(scene,0,255,reflection);
    while(mirror.Proceed()) {}
    if (mirror.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        float3 radiance;
        if (sampleHitColor(mirror.CommittedInstanceID(),mirror.CommittedGeometryIndex(),
                           mirror.CommittedPrimitiveIndex(),mirror.CommittedTriangleBarycentrics(),radiance)) {
            if (sampleRay)
                countOffscreenHit(reflection.Origin+reflection.Direction*mirror.CommittedRayT(),
                                  mirror.CommittedInstanceID(),2);
            float fresnel = 0.04 + 0.46*pow(1-saturate(dot(-view,n)),5);
            shaded = sqrt(lerp(shaded*shaded,radiance,saturate(fresnel*materialWeight)));
        }
    }
    sceneColor[id.xy]=float4(shaded,color.a);
}
