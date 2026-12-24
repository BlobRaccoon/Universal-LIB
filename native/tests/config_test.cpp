#include "../src/config.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <unistd.h>

void report(const char*, ...) {}

int main() {
    assert(unsetenv("UNIVERSAL_LIB_RENDERER") == 0);
    char directory[] = "/tmp/universal-lib-config-test-XXXXXX";
    assert(mkdtemp(directory));
    char path[128];
    std::snprintf(path, sizeof(path), "%s/universal-lib.ini", directory);
    {
        std::ofstream file(path);
        file << "x=-2\ny=3\nwidth_m=8\nupdate_ms=1\nvisible=0\n"
                "renderer=gles\nbackend=openxr\n";
    }
    Config config;
    load_config(directory, config);
    assert(config.x == 0.0F && config.y == 1.0F);
    assert(config.widthMeters == 1.5F && config.updateMs == 16);
    assert(!config.visible);
    assert(config.renderer == Renderer::Gles && config.backend == Backend::OpenXR);
    assert(setenv("UNIVERSAL_LIB_RENDERER", "auto", 1) == 0);
    load_config(directory, config);
    assert(config.renderer == Renderer::Auto);
    assert(unsetenv("UNIVERSAL_LIB_RENDERER") == 0);
    load_config(directory, config);
    assert(config.renderer == Renderer::Gles);
    {
        std::ofstream file(path);
        file << "x=nan\nwidth_m=0.01\nupdate_ms=9000\nvisible=1\n"
                "renderer=unknown\nbackend=unknown\n";
    }
    load_config(directory, config);
    assert(config.x == 0.0F && config.y == 1.0F);
    assert(config.widthMeters == 0.1F && config.updateMs == 5000);
    assert(config.visible);
    assert(config.renderer == Renderer::Auto && config.backend == Backend::Auto);
    assert(setenv("UNIVERSAL_LIB_RENDERER", "surface", 1) == 0);
    load_config(directory, config);
    assert(config.renderer == Renderer::Surface);
    assert(setenv("UNIVERSAL_LIB_RENDERER", "gles", 1) == 0);
    load_config(directory, config);
    assert(config.renderer == Renderer::Gles);
    assert(setenv("UNIVERSAL_LIB_RENDERER", "invalid", 1) == 0);
    load_config(directory, config);
    assert(config.renderer == Renderer::Auto);
    assert(unsetenv("UNIVERSAL_LIB_RENDERER") == 0);
    assert(unlink(path) == 0);
    assert(rmdir(directory) == 0);
}
