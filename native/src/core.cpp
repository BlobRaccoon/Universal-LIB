#include "core.h"

#include <android/log.h>

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace {

char gDataDir[384] = {};
char gOverlayError[160] = "NONE";
std::mutex gStatusMutex;

}  // namespace

const char* data_dir() {
    static std::once_flag once;
    std::call_once(once, [] {
        char name[256] = {};
        std::ifstream cmd("/proc/self/cmdline");
        cmd.getline(name, sizeof(name), '\0');
        if (char* colon = std::strchr(name, ':')) *colon = '\0';
        char base[320];
        std::snprintf(base, sizeof(base), "/sdcard/Android/data/%s", name);
        mkdir(base, 0770);
        std::snprintf(gDataDir, sizeof(gDataDir), "%s/files", base);
        mkdir(gDataDir, 0770);
    });
    return gDataDir;
}

void report(const char* format, ...) {
    char message[384];
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    __android_log_print(ANDROID_LOG_INFO, "UniversalLIB", "STATUS: %s", message);
    std::lock_guard<std::mutex> lock(gStatusMutex);
    static char lastMessage[sizeof(message)] = {};
    if (std::strcmp(message, lastMessage) == 0) return;
    std::snprintf(lastMessage, sizeof(lastMessage), "%s", message);
    if (std::strncmp(message, "CANNOT RUN", 10) == 0 ||
        std::strncmp(message, "STOPPED", 7) == 0 ||
        std::strncmp(message, "ERROR", 5) == 0) {
        std::snprintf(gOverlayError, sizeof(gOverlayError), "%s", message);
    }
    static int statusFd = -1;
    if (statusFd < 0) {
        char path[448];
        std::snprintf(path, sizeof(path), "%s/universal-lib-status.txt", data_dir());
        statusFd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0660);
    }
    if (statusFd >= 0) {
        timespec now{};
        clock_gettime(CLOCK_REALTIME, &now);
        tm local{};
        localtime_r(&now.tv_sec, &local);
        char line[448];
        const int length = std::snprintf(line, sizeof(line),
            "[%04d-%02d-%02d %02d:%02d:%02d.%03ld] %s\n",
            local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour,
            local.tm_min, local.tm_sec, now.tv_nsec / 1000000, message);
        if (length < 0 || static_cast<size_t>(length) >= sizeof(line) ||
            write(statusFd, line, static_cast<size_t>(length)) != length) {
            __android_log_print(ANDROID_LOG_ERROR, "UniversalLIB",
                                "Status file write failed: %d", errno);
        }
    } else {
        __android_log_print(ANDROID_LOG_ERROR, "UniversalLIB",
                            "Could not open status file in %s: %d", data_dir(), errno);
    }
}

void clear_overlay_error() {
    std::lock_guard<std::mutex> lock(gStatusMutex);
    std::snprintf(gOverlayError, sizeof(gOverlayError), "NONE");
}

void copy_overlay_error(char* destination, std::size_t size) {
    std::lock_guard<std::mutex> lock(gStatusMutex);
    std::snprintf(destination, size, "%s", gOverlayError);
}

void core_init() {
    static std::once_flag once;
    std::call_once(once, start_openxr_hooks);
}
