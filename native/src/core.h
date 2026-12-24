#pragma once

#include <cstddef>

void core_init();
void start_openxr_hooks();
const char* data_dir();
void report(const char* format, ...);
void clear_overlay_error();
void copy_overlay_error(char* destination, std::size_t size);
