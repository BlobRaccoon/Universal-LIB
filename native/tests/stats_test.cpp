#include "../src/stats.h"

#include <cassert>
#include <cmath>

int main() {
    FrameStats stats;
    assert(stats.average_ms() == 0.0);
    assert(stats.latest_ms() == 0.0);
    assert(stats.one_percent_low() == 0.0);
    for (int i = 0; i < 297; ++i) stats.add(10.0);
    stats.add(20.0);
    stats.add(30.0);
    stats.add(50.0);
    assert(stats.latest_ms() == 50.0);
    assert(std::fabs(stats.one_percent_low() - 30.0) < 0.0001);
    for (int i = 0; i < 300; ++i) stats.add(25.0);
    assert(stats.average_ms() == 25.0);
    assert(stats.one_percent_low() == 40.0);
    stats.reset();
    assert(stats.average_ms() == 0.0);
    stats.add(20.0);
    assert(stats.latest_ms() == 20.0);
    assert(stats.one_percent_low() == 50.0);
}
