/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float d = length(f.at);
        float a = 1.0 - smoothstep(0.3, 0.8, d);
        return float4(f.theme.primary, a);
    }
);
