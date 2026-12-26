/* 240x150 */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float d = length(f.at);
        float wave = sin(30.0 * d);
        float light = 0.4 + 0.4 * wave;
        return float4(f.theme.glow(light), 1);
    }
);
