#pragma once

// HLSL sources, compiled at startup with D3DCompile.

namespace pd::shaders {

// Soft-edged lasers and dots. Vertices arrive already in clip space.
inline constexpr char kPrimitives[] = R"(
struct VSIn  { float4 pos : POSITION; float4 col : COLOR; float3 uvk : TEXCOORD0; };
struct PSIn  { float4 pos : SV_Position; float4 col : COLOR; float3 uvk : TEXCOORD0; };
PSIn vs(VSIn i) { PSIn o; o.pos = i.pos; o.col = i.col; o.uvk = i.uvk; return o; }
float4 ps(PSIn i) : SV_Target {
    // Distance from the ribbon's center line or the dot's center, 0..1 at the edge.
    float d = i.uvk.z > 0.5 ? length(i.uvk.xy) : abs(i.uvk.y);
    float a = i.col.a * (1.0 - smoothstep(0.55, 1.0, d));
    return float4(i.col.rgb * a, a);  // premultiplied alpha
}
)";

// Flat textured quads (screens, panels) drawn into an eye buffer. Vertices arrive in clip space, so the
// rasterizer interpolates uv perspective-correctly. Source textures hold sRGB-encoded, premultiplied
// BGRA (desktop captures and Direct2D canvases); the render target is sRGB, so decode to linear here.
inline constexpr char kTextured[] = R"(
Texture2D tex : register(t0);
SamplerState smp : register(s0);
struct VSIn { float4 pos : POSITION; float2 uv : TEXCOORD0; };
struct PSIn { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
PSIn vs(VSIn i) { PSIn o; o.pos = i.pos; o.uv = i.uv; return o; }
float3 srgbToLinear(float3 c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
float4 ps(PSIn i) : SV_Target {
    float4 c = tex.Sample(smp, i.uv);
    float a = c.a;
    float3 rgb = a > 0.0 ? srgbToLinear(c.rgb / a) * a : 0.0;
    return float4(rgb, a);
}
)";

// Lit, textured meshes (the controller models). Same off-axis projection as projectToClip, but with real
// depth so the model occludes itself correctly.
inline constexpr char kMesh[] = R"(
cbuffer MeshConstants : register(b0) {
    row_major float4x4 modelToEye;    // eye space: -Z forward
    row_major float4x4 modelToWorld;  // for lighting
    float4 tans;                      // FOV tangents: left, right, up, down
    float4 depthRange;                // near, far
};
Texture2D albedo : register(t0);
SamplerState smp : register(s0);
struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float2 uv : TEXCOORD0; };
struct PSIn { float4 pos : SV_Position; float3 nrm : NORMAL; float2 uv : TEXCOORD0; float3 nrmEye : TEXCOORD1;
              float3 posEye : TEXCOORD2; };
PSIn vs(VSIn i) {
    float3 e = mul(float4(i.pos, 1), modelToEye).xyz;
    float n = depthRange.x, f = depthRange.y;
    PSIn o;
    o.pos = float4((2 * e.x + (tans.y - tans.x) * e.z) / (tans.x + tans.y),
                   (2 * e.y + (tans.z - tans.w) * e.z) / (tans.z + tans.w),
                   f / (n - f) * e.z + n * f / (n - f), -e.z);
    o.nrm = mul(float4(i.nrm, 0), modelToWorld).xyz;
    o.nrmEye = mul(float4(i.nrm, 0), modelToEye).xyz;
    o.posEye = e;
    o.uv = i.uv;
    return o;
}
float4 ps(PSIn i) : SV_Target {
    float3 n = normalize(i.nrm);
    float key = saturate(dot(n, normalize(float3(0.3, 1.0, 0.45))));     // soft light from above
    float fill = saturate(dot(n, normalize(float3(-0.5, -0.2, 0.6)))) * 0.25;
    float3 c = albedo.Sample(smp, i.uv).rgb;                             // sRGB texture: already linear
    // Cool rim light so the black plastic still reads against a dark sky.
    float facing = abs(dot(normalize(i.nrmEye), normalize(-i.posEye)));
    float rim = pow(1.0 - facing, 3.0);
    return float4(c * (0.32 + 0.8 * key + fill) + 0.015 + float3(0.10, 0.13, 0.18) * rim, 1.0);
}
)";

// "Above the clouds": dusk sky with a warm afterglow and first stars, over a sea of clouds far below
// (hundreds of meters, so your real floor height never matters). Every pixel casts a view ray;
// colors are linear (the render target is sRGB).
inline constexpr char kEnvironment[] = R"(
cbuffer Env : register(b0) {
    float4 eyeRight;   // world-space eye basis
    float4 eyeUp;
    float4 eyeBack;
    float4 eyePos;     // xyz
    float4 tans;       // FOV tangents: left, right, up, down
    float4 anchor;     // x, z, yaw, time (s)
    float4 viewport;   // width, height, brightness
};

static const float kCloudDepth = 380.0;   // meters below the eyes
static const float kSunHeading = 0.9;     // radians left of the screens' forward direction

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);       // full-screen triangle
    return float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);
}

float hash13(float3 p) {
    p = frac(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return frac((p.x + p.y) * p.z);
}

float hash12(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}

float valueNoise(float2 p) {
    float2 i = floor(p), f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(hash12(i), hash12(i + float2(1, 0)), u.x),
                lerp(hash12(i + float2(0, 1)), hash12(i + float2(1, 1)), u.x), u.y);
}

// Fractal noise that fades out octaves finer than a pixel (footprint = noise units per pixel), so the
// cloud sea doesn't shimmer towards the horizon.
float fbm(float2 p, float footprint) {
    float sum = 0.0, amp = 0.5, freq = 1.0;
    [unroll] for (int i = 0; i < 6; ++i) {
        float keep = saturate(1.5 - footprint * freq * 2.0);
        sum += amp * lerp(0.5, valueNoise(p * freq), keep);
        freq *= 2.03;
        amp *= 0.5;
        p += float2(17.1, 9.3);
    }
    return sum;
}

// Heading relative to the screens' forward direction, so the scenery is laid out around them.
float azimuth(float3 d) { return atan2(-d.x, -d.z) - anchor.z; }

float3 sky(float3 d, bool stars) {
    float h = d.y;
    float az = azimuth(d);
    float3 zenith  = float3(0.004, 0.007, 0.022);
    float3 mid     = float3(0.020, 0.032, 0.080);
    float3 horizon = float3(0.120, 0.090, 0.140);
    float3 col = lerp(horizon, mid, saturate(h * 3.0));
    col = lerp(col, zenith, saturate((h - 0.25) * 1.4));

    // Warm afterglow where the sun just set.
    float toward = saturate(cos(az - kSunHeading));
    col += float3(0.42, 0.17, 0.06) * pow(toward, 4.0) * exp(-abs(h) * 5.0) * 0.6;
    col += float3(0.10, 0.05, 0.05) * pow(toward, 1.5) * exp(-abs(h) * 2.0) * 0.3;

    if (stars) {
        float3 p = d * 210.0;
        float3 cell = floor(p);
        float rnd = hash13(cell);
        if (rnd > 0.985 && h > 0.08) {
            float3 center = float3(hash13(cell + 1.7), hash13(cell + 3.1), hash13(cell + 5.3)) * 0.6 + 0.2;
            float s = smoothstep(0.25, 0.0, length((p - cell) - center));
            float brightness = (rnd - 0.985) / 0.015;
            // Stars come out away from the afterglow and higher up.
            col += s * brightness * float3(0.85, 0.9, 1.0) * saturate((h - 0.08) * 4.0) * (1.0 - toward * 0.7) * 0.9;
        }
    }
    return col;
}

float4 ps(float4 pos : SV_Position) : SV_Target {
    float2 uv = pos.xy / viewport.xy;
    float tx = lerp(-tans.x, tans.y, uv.x);
    float ty = lerp(tans.z, -tans.w, uv.y);
    float3 d = normalize(tx * eyeRight.xyz + ty * eyeUp.xyz - eyeBack.xyz);
    float time = anchor.w;

    float3 skyCol = sky(d, true);

    // Cloud sea: intersect a plane far below (computed for every pixel so derivatives stay valid).
    float down = max(-d.y, 1e-3);
    float dist = kCloudDepth / down;
    float2 world = d.xz * dist;
    float2 cp = world / 380.0 + float2(time * 0.003, time * 0.0012);   // ~400 m cloud cells, slow drift
    float footprint = max(length(ddx(cp)), length(ddy(cp)));

    float n = fbm(cp, footprint);
    float cover = smoothstep(0.42, 0.58, n);

    // Fake lighting: compare density a little towards the sun, so cloud edges facing it catch light.
    float sunYaw = anchor.z + kSunHeading;
    float2 sunDir = float2(-sin(sunYaw), -cos(sunYaw));
    float n2 = fbm(cp + sunDir * 0.04, footprint);
    float lit = saturate(0.5 + (n - n2) * 7.0);

    // Warm tint grows towards the afterglow and with distance (light skims the far cloud tops).
    float toward = saturate(cos(azimuth(d) - kSunHeading));
    float warm = pow(toward, 2.0) * saturate(dist / 2500.0);

    float3 shadowCol = float3(0.026, 0.030, 0.062);
    float3 litCol = lerp(float3(0.10, 0.10, 0.17), float3(0.42, 0.21, 0.13), warm);
    float3 cloudCol = lerp(shadowCol, litCol, lit);
    float3 gapCol = float3(0.006, 0.009, 0.022);          // dusk-dark depths between clouds
    float3 seaCol = lerp(gapCol, cloudCol, cover);

    // Haze towards the horizon blends the clouds into the sky.
    float haze = 1.0 - exp(-dist * 0.00028);
    seaCol = lerp(seaCol, sky(normalize(float3(d.x, 0.0, d.z)), false), haze);

    float below = saturate(-d.y / max(fwidth(d.y), 1e-5) + 0.5);
    float3 col = lerp(skyCol, seaCol, below) * viewport.z;

    // Dither to hide banding in the dark gradients.
    col += (hash13(float3(pos.xy, 7.0)) - 0.5) * 0.0012;
    return float4(max(col, 0.0), 1.0);
}
)";

// The user's own picture in place of the scenery. A 2:1 picture is taken as a 360 degree panorama. Any other one
// wraps around you like a tall cylinder, centered behind the screens, and is mirrored to go all the way around
// without a seam; above and below it, its edges blur and darken into a plain ceiling and floor.
inline constexpr char kPicture[] = R"(
cbuffer Env : register(b0) {
    float4 eyeRight;   // world-space eye basis
    float4 eyeUp;
    float4 eyeBack;
    float4 eyePos;     // xyz
    float4 tans;       // FOV tangents: left, right, up, down
    float4 anchor;     // x, z, yaw, time (s)
    float4 viewport;   // width, height, brightness
    float4 picture;    // angle it spans (rad), half height (tangent; 0 = panorama), texels per radian, detail level
                       // of the softest blur
};
Texture2D tex : register(t0);
SamplerState samp : register(s0);   // across: wrap for a panorama, mirror otherwise; up and down: clamp

static const float PI = 3.14159265;

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);       // full-screen triangle
    return float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);
}

float4 ps(float4 pos : SV_Position) : SV_Target {
    float2 uv = pos.xy / viewport.xy;
    float tx = lerp(-tans.x, tans.y, uv.x);
    float ty = lerp(tans.z, -tans.w, uv.y);
    float3 d = normalize(tx * eyeRight.xyz + ty * eyeUp.xyz - eyeBack.xyz);

    // The detail level from the angle a pixel covers: the texture coordinates jump behind you, the angle doesn't.
    float pixelAngle = max(length(ddx(d)), length(ddy(d)));
    float lod = max(0.0, log2(max(pixelAngle * picture.z, 1e-6)));

    float across = 0.5 - (atan2(-d.x, -d.z) - anchor.z) / picture.x;
    float3 col;
    if (picture.y <= 0.0) {
        col = tex.SampleLevel(samp, float2(across, 0.5 - asin(clamp(d.y, -1.0, 1.0)) / PI), lod).rgb;
    } else {
        float height = d.y / max(length(d.xz), 1e-4) / picture.y;   // -1 .. 1 on the picture
        float beyond = max(abs(height) - 1.0, 0.0);
        float blur = lerp(lod, max(lod, picture.w), smoothstep(0.0, 0.35, beyond));
        col = tex.SampleLevel(samp, float2(across, 0.5 - 0.5 * clamp(height, -1.0, 1.0)), blur).rgb;
        col *= 0.15 + 0.85 / (1.0 + 2.5 * beyond * beyond);
    }
    return float4(col * viewport.z, 1.0);
}
)";

}  // namespace pd::shaders
