#include "hyprwin_shader_api.hlsl"

struct VSOut {
    float4 pos : SV_Position;
};

VSOut vs_main(uint id : SV_VertexID) {
    float2 uv = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return o;
}

float rounded_box_distance(float2 p, float2 halfSize, float radius) {
    float2 q = abs(p) - halfSize + radius;
    return length(max(q, 0.0f)) + min(max(q.x, q.y), 0.0f) - radius;
}

// Core Animation's continuous corner (macOS window shape), ported from
// AppleUIKit clip.hlsl continuousDistance, itself traced from QuartzCore's
// supercircle_sdf. Exact on the edge, approximately Euclidean off it. When a
// side is too short for the full curve, that axis blends toward circular.
float continuous_box_distance(float2 position, float2 halfSize, float cornerRadius) {
    float r = clamp(cornerRadius, 0.0f, min(halfSize.x, halfSize.y));
    float2 p = abs(position);
    if (r <= 0.0f) {
        float2 q = p - halfSize;
        return max(q.x, q.y);
    }
    const float k = 1.5286649f;
    float2 w = saturate((2.0f * k * r - 2.0f * halfSize) / ((2.0f * k - 2.0f) * r));
    float r0 = r * k;
    float re = lerp(r0, r, max(w.x, w.y));
    float2 q = p - halfSize + re;
    float2 a = max(0.0f, (p - halfSize + r0) / r0);
    float maximum = max(a.x, a.y);
    float t = maximum == 0.0f ? 0.0f : saturate(min(a.x, a.y) / maximum);
    float L = length(a);
    float P = (((-0.926054f * t + 3.15601f) * t - 3.64122f) * t + 1.26803f) * t + 0.268531f;
    float continuous = L + 1.0f - 1.0f / (1.0f - t * t * saturate(L) * P);
    float circular = 0.6541656f * length(max(0.0f, a * k - 0.528665f)) + 0.3458344f;
    float fx = lerp(continuous, circular, w.x);
    float fy = lerp(continuous, circular, w.y);
    float u = a.y > a.x ? saturate(t - 0.5f) : saturate(1.5f - t);
    return min(max(q.x, q.y), 0.0f) + r0 * (lerp(fx, fy, u) - 1.0f);
}

float4 hyprwin_pixel(HyprWinPixelInput input) {
    float2 p = input.screenPosition - runtime.rectCenter;
    float d = settings.cornerStyle == HYPRWIN_CORNER_CONTINUOUS
                ? continuous_box_distance(p, runtime.rectHalfSize, settings.cornerRadius)
                : rounded_box_distance(p, runtime.rectHalfSize, settings.cornerRadius);

    float t = saturate(dot(p, settings.gradientDirection) / (runtime.gradientScale * 2.0f) + 0.5f);
    float4 color = hyprwin_sample_palette(t);

    float borderDistance = d + 1.0f;
    float thickness = max(settings.borderThickness, 1.0f);
    float aa = max(fwidth(borderDistance), 0.5f);
    float borderMask = smoothstep(-aa, 0.0f, borderDistance) *
                       smoothstep(thickness + aa, thickness - aa, borderDistance);
    float opaqueWidth = min(thickness, 1.0f);
    float fadeWidth = max(thickness - opaqueWidth, 1.0f);
    float borderFade = saturate((borderDistance - opaqueWidth) / fadeWidth);
    float borderAlpha = lerp(1.0f, settings.outerAlpha, borderFade);

    float glowDistance = max(borderDistance - thickness, 0.0f);
    float glowMask = smoothstep(thickness - aa, thickness + aa, borderDistance);
    float glow = exp(-glowDistance * max(settings.glowFalloff, 0.001f)) *
                 glowMask *
                 settings.outerAlpha;

    float alpha = saturate(color.a * (borderMask * borderAlpha + glow));
    return float4(color.rgb * alpha, alpha);
}
