/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float d = length(f.at);
        float3 color = f.theme.base300;
        if (d < 0.6)
            color = f.theme.primary;
        return float4(color, 1);
    }
);
