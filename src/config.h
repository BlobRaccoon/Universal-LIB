#pragma once

#include <cstdint>

struct Config {
    float x = 0.5F;
    float y = 0.5F;
    float widthMeters = 0.52F;
    uint32_t updateMs = 250;
    bool visible = true;
};

void load_config(const char* directory, Config& config);
