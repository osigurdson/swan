/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float3 color = mixOKLab(f.theme.primary,
                                f.theme.accent,
                                f.uv.x);
        return float4(color, 1);
    }
);
