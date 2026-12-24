#include "core.h"

namespace {

__attribute__((constructor)) void on_load() {
    core_init();
}

}  // namespace

struct CModInfo {
    const char* id;
    const char* version;
    unsigned long long version_long;
};

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) {
    info->id = "universal-lib";
    info->version = "1.1.0";
    info->version_long = 10100;
}

extern "C" __attribute__((visibility("default"))) void load() {
    core_init();
}
