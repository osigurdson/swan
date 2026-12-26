/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float d = length(f.at);
        float t = d - 0.2 * f.time;
        return float4(f.theme.bands(t), 1);
    }
);
