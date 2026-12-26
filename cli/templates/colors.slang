// Shader-facing colours are encoded sRGB, just like the CPU canvas.
float3 swanLinear(float3 rgb) {
    return select(rgb <= 0.04045, rgb / 12.92, pow((rgb + 0.055) / 1.055, 2.4));
}

float3 swanSRGB(float3 rgb) {
    rgb = saturate(rgb);
    return select(rgb <= 0.0031308, 12.92 * rgb, 1.055 * pow(rgb, 1.0 / 2.4) - 0.055);
}

// Björn Ottosson's Oklab matrices, https://bottosson.github.io/posts/oklab/
float3 toOKLab(float3 rgb) {
    float3 lms = mul(float3x3(
        0.4122214708, 0.5363325363, 0.0514459929,
        0.2119034982, 0.6806995451, 0.1073969566,
        0.0883024619, 0.2817188376, 0.6299787005), swanLinear(saturate(rgb)));
    return mul(float3x3(
        0.2104542553, 0.7936177850, -0.0040720468,
        1.9779984951, -2.4285922050, 0.4505937099,
        0.0259040371, 0.7827717662, -0.8086757660), pow(lms, 1.0 / 3.0));
}

float3 swanLabLinear(float3 lab) {
    float3 lms = mul(float3x3(
        1, 0.3963377774, 0.2158037573,
        1, -0.1055613458, -0.0638541728,
        1, -0.0894841775, -1.2914855480), lab);
    return mul(float3x3(
        4.0767416621, -3.3077115913, 0.2309699292,
        -1.2684380046, 2.6097574011, -0.3413193965,
        -0.0041960863, -0.7034186147, 1.7076147010), lms * lms * lms);
}

// Reduce OKLCH chroma along a constant hue ray until the colour fits sRGB.
float3 fromOKLab(float3 lab) {
    lab.x = saturate(lab.x);
    float3 rgb = swanLabLinear(lab);
    if (all(rgb >= -0.00001) && all(rgb <= 1.00001)) return swanSRGB(rgb);
    float lo = 0, hi = 1;
    for (int i = 0; i < 10; ++i) {
        float mid = (lo + hi) * 0.5;
        rgb = swanLabLinear(float3(lab.x, lab.yz * mid));
        if (all(rgb >= 0) && all(rgb <= 1)) lo = mid;
        else hi = mid;
    }
    return swanSRGB(swanLabLinear(float3(lab.x, lab.yz * lo)));
}

float3 toOKLCH(float3 rgb) {
    float3 lab = toOKLab(rgb);
    float c = length(lab.yz);
    return float3(lab.x, c, c < 1e-6 ? 0.0 : atan2(lab.z, lab.y));
}

float3 fromOKLCH(float3 lch) {
    return fromOKLab(float3(lch.x, lch.y * float2(cos(lch.z), sin(lch.z))));
}

float3 mixOKLab(float3 a, float3 b, float t) {
    return fromOKLab(lerp(toOKLab(a), toOKLab(b), saturate(t)));
}

float3 lighten(float3 rgb, float amount) {
    float3 lab = toOKLab(rgb);
    lab.x += amount;
    return fromOKLab(lab);
}

float3 darken(float3 rgb, float amount) {
    return lighten(rgb, -amount);
}

float3 saturateColor(float3 rgb, float amount) {
    float3 lab = toOKLab(rgb);
    lab.yz *= max(0.0, 1.0 + amount);
    return fromOKLab(lab);
}

// Build once per palette. Borrow secondary hue for the halo but let primary
// determine its lightness. Reverse the lightness progression on pale surfaces.
float3 swanGlowStop(SwanTheme theme, float t) {
    if (t <= 0) return theme.base100;
    float3 base = toOKLab(theme.base100);
    float3 primary = toOKLab(theme.primary);
    float3 halo = lerp(primary, toOKLab(theme.secondary), 0.55);
    float3 core = float3(base.x > 0.65 ? 0.22 : 0.98, primary.yz * 0.35);
    halo.x = lerp(base.x, primary.x, 0.49);
    if (t < 0.35) return fromOKLab(lerp(base, halo, t / 0.35));
    if (t < 0.75) return fromOKLab(lerp(halo, primary, (t - 0.35) / 0.4));
    return fromOKLab(lerp(primary, core, (t - 0.75) / 0.25));
}

// A loop through primary, secondary and accent, from shadow to light and
// back. The hues are the theme's, and the lightness gives the bands depth.
float3 swanBandStop(SwanTheme theme, float t) {
    float surface = toOKLab(theme.base100).x;
    float3 a = toOKLab(theme.primary) * float3(1, 1.35, 1.35);
    float3 b = toOKLab(theme.secondary) * float3(1, 1.35, 1.35);
    float3 c = toOKLab(theme.accent) * float3(1, 1.25, 1.25);
    float3 stops[6] = {
        float3(lerp(surface, a.x, 0.2), a.yz * 0.7), a,
        float3(lerp(b.x, 0.97, 0.75), b.yz * 0.4), b,
        float3(lerp(surface, c.x, 0.25), c.yz * 0.7), c
    };
    t = frac(t) * 6;
    int i = min(int(t), 5);
    return fromOKLab(lerp(stops[i], stops[(i + 1) % 6], smoothstep(0, 1, t - i)));
}
