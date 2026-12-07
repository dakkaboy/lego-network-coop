// All distances below are in units of the canvas height.
float4 scene : register(c0);
float4 globe : register(c1);

float hash(float2 cell) {
    float3 p = frac(cell.xyx * float3(.1031, .1030, .0973));
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float stars(float2 p, float density, float threshold) {
    p *= density;
    float2 cell = floor(p);
    float seed = hash(cell);
    float2 delta = frac(p) - .2 - .6 * float2(seed, hash(cell + 19.7));
    return step(threshold, seed) * exp2(-38 * dot(delta, delta));
}

float noise(float2 p) {
    float2 cell = floor(p);
    float2 f = frac(p);
    f = f * f * (3 - 2 * f);
    float low = lerp(hash(cell), hash(cell + float2(1, 0)), f.x);
    float high = lerp(hash(cell + float2(0, 1)), hash(cell + 1), f.x);
    return lerp(low, high, f.y);
}

float stroke(float d, float thickness) {
    return 1 - smoothstep(thickness * .33, thickness, abs(d));
}

float4 main(float2 uv : TEXCOORD0) : COLOR0 {
    float t = scene.x * 6.2831853;
    float2 drift = float2(sin(t), cos(t));
    float2 p = (uv - globe.xy) * float2(scene.z, 1);
    float radius = globe.z;
    float strength = globe.w;
    float d = length(p);
    float2 star_pos = uv * float2(scene.z, 1);
    float dust_band = p.y * .8 + p.x * .24;
    float dust = exp2(-13 * dust_band * dust_band - 2.5 * dot(p, p));
    float3 rgb = lerp(float3(.016, .022, .043), float3(.034, .073, .102), dust);
    rgb += stars(star_pos + drift * .006, 90, .76) * float3(.09, .14, .19);
    rgb += stars(star_pos - drift * .012, 29, .94) * float3(.36, .49, .54);
    rgb *= lerp(.37, 1, smoothstep(0, 1.24, 1.22 - d));

    // The globe hides the far side of the orbital tracks.
    float2 q = float2(dot(p, float2(.95, -.31)), dot(p, float2(.31, .95)));
    float2 orbit = q * float2(1, 2.65);
    float ring_d = length(orbit);
    float ring_gap = ring_d - radius * 1.67;
    float ring = stroke(ring_gap, .0038) * .64 + stroke(ring_gap - radius * .23, .0017) * .26;
    float halo = exp2(-abs(ring_gap) * 74) * .10;
    float2 satellite = radius * 1.67 * float2(cos(t), sin(t));
    float satellite_glow = length(orbit - satellite);
    float spark = exp2(-satellite_glow * 39) * .32 + exp2(-satellite_glow * 184) * .68;
    float ticks = step(.88, frac(34 * (abs(orbit.x) + abs(orbit.y) * .7)));
    ring += ticks * stroke(ring_gap + radius * .11, .0044) * .18;
    float3 ring_light = (ring + halo + spark) * float3(.53, .53, .40) * strength;
    rgb += ring_light;

    float surface = 1 - smoothstep(radius - .001, radius + .002, d);
    float2 n = p / max(radius, .001);
    float nz = sqrt(max(.00001, 1 - dot(n, n)));
    float3 normal = float3(n, nz);
    float sun = dot(normal, float3(-.64, -.58, .50));
    float daylight = smoothstep(-.09, .16, sun);
    float latitude = dot(normal, float3(.29, .91, -.29));
    float longitude = dot(normal, float3(.94, -.28, .16));
    float2 wind = float2(longitude + drift.x * .013, latitude);

    // Latitude drives the jets. A broader noise field bends the fine cloud filaments.
    float weather = noise(wind * float2(7, 8));
    float2 eddy = (wind - float2(-.26, -.29)) * float2(4.7, 9.2);
    float eddy_strength = exp2(-dot(eddy, eddy) * 1.3);
    float shear = latitude * 35 + (weather - .5) * 3.2 +
                  .9 * sin(longitude * 9 + latitude * 13) + 4 * eddy.x * eddy_strength;
    float clouds = noise(float2(wind.x * 10 + .45 * sin(shear), shear * .46));
    float filaments = noise(float2(wind.x * 23, shear * 1.04 + clouds));
    float jet = .5 + .5 * sin(shear);
    float crests = smoothstep(.36, .76, clouds * .52 + filaments * .48 + (jet - .5) * .23);
    float pigment = smoothstep(.12, .85, jet * .57 + weather * .28 + clouds * .15);
    float3 belts = lerp(float3(.14, .30, .38), float3(.66, .40, .25), pigment);
    float3 albedo = lerp(belts, float3(.89, .80, .64), saturate(crests * .62 + eddy_strength * .33));
    float cloud_shadow = .72 + .28 * smoothstep(.2, .75, clouds);
    float reflected = smoothstep(-1, -.25, -sun) * .018;
    float3 planet = albedo * cloud_shadow * daylight * (.20 + .80 * sqrt(max(.001, sun)));
    planet += float3(.024, .056, .088) * (reflected + .22 + .7 * (1 - daylight));

    float rim = pow(1 - nz, 2.8);
    float rim_day = smoothstep(-.44, .54, sun);
    planet += rim * lerp(float3(.035, .087, .15), float3(.35, .48, .48), rim_day);
    float scanner = .62 * sin(t * 2) - latitude + .11 * (1 - nz);
    planet += float3(.10, .33, .41) * exp2(-abs(scanner) * 48) * (.30 + .65 * rim);
    rgb = lerp(rgb, planet, surface * strength);
    float atmosphere = exp2(-max(0, d - radius) * 115) + .18 * exp2(-max(0, d - radius) * 51);
    rgb += atmosphere * (1 - surface) * strength *
           lerp(float3(.015, .065, .12), float3(.19, .30, .35), rim_day);
    rgb += ring_light * surface * smoothstep(-.008, .015, q.y);

    return float4(rgb, scene.y);
}
