/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float2 cell = frac(4.0 * f.at) - 0.5;
        float d = length(cell);
        return float4(f.theme.glow(1.0 - 2.0 * d), 1);
    }
);
