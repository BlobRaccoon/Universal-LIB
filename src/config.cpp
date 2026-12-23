#include "config.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

void load_config(const char* directory, Config& config) {
    char path[448];
    std::snprintf(path, sizeof(path), "%s/universal-lib.ini", directory);
    std::ifstream input(path);
    if (!input) {
        std::ofstream output(path);
        output << "x=0.5\ny=0.5\nwidth_m=0.52\nupdate_ms=250\nvisible=1\n";
    }
    char line[256];
    while (input && input.getline(line, sizeof(line))) {
        char* equals = std::strchr(line, '=');
        if (!equals) continue;
        *equals++ = '\0';
        const float number = std::strtof(equals, nullptr);
        if (!std::isfinite(number)) continue;
        if (std::strcmp(line, "x") == 0) config.x = std::clamp(number, 0.0F, 1.0F);
        else if (std::strcmp(line, "y") == 0) config.y = std::clamp(number, 0.0F, 1.0F);
        else if (std::strcmp(line, "width_m") == 0) config.widthMeters = std::clamp(number, 0.1F, 1.5F);
        else if (std::strcmp(line, "update_ms") == 0)
            config.updateMs = static_cast<uint32_t>(std::clamp(number, 16.0F, 5000.0F));
        else if (std::strcmp(line, "visible") == 0) config.visible = number != 0.0F;
    }
}
