/* 240x150 240x150:light 240x150:synthwave 240x150:gruvbox */
SW_SHADER(pond,
    float4 main(SwanFragment f) {
        float d = length(f.at);
        float wave = sin(30.0 * d);
        float fade = exp(-1.5 * d);
        float light = 0.4 + 0.4 * wave * fade;
        return float4(f.theme.glow(light), 1);
    }
);
