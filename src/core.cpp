#include "core.h"

#include <mutex>

void core_init() {
    static std::once_flag once;
    std::call_once(once, start_openxr_hooks);
}
