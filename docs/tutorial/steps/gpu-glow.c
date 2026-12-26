/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float d = length(f.at);
        return float4(f.theme.glow(1.0 - d), 1);
    }
);
