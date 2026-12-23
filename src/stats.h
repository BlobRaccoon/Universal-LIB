#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

class FrameStats {
public:
    static constexpr uint32_t kHistorySize = 300;

    void reset() {
        count_ = 0;
        cursor_ = 0;
    }

    void add(double milliseconds) {
        times_[cursor_] = milliseconds;
        cursor_ = (cursor_ + 1) % kHistorySize;
        count_ = std::min(count_ + 1, kHistorySize);
    }

    double average_ms() const {
        if (count_ == 0) return 0.0;
        double sum = 0.0;
        for (uint32_t i = 0; i < count_; ++i) sum += times_[i];
        return sum / count_;
    }

    double latest_ms() const {
        if (count_ == 0) return 0.0;
        return times_[(cursor_ + kHistorySize - 1) % kHistorySize];
    }

    double one_percent_low() const {
        if (count_ == 0) return 0.0;
        auto sorted = times_;
        const uint32_t worst = std::max(1U, count_ / 100U);
        std::partial_sort(sorted.begin(), sorted.begin() + worst, sorted.begin() + count_,
                          [](double first, double second) { return first > second; });
        double sum = 0.0;
        for (uint32_t i = 0; i < worst; ++i) sum += sorted[i];
        return sum > 0.0 ? 1000.0 * worst / sum : 0.0;
    }

private:
    std::array<double, kHistorySize> times_{};
    uint32_t count_ = 0;
    uint32_t cursor_ = 0;
};
