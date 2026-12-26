/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float light = 0.4;
        for (int i = 0; i < 3; i++) {
            float2 drop = float2(i - 1, 0.3 * i);
            float d = distance(f.at, drop);
            light += 0.2 * sin(25 * d - 5 * f.time);
        }
        return float4(f.theme.glow(light), 1);
    }
);
