#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// Equi-width histogram over an integer column.
//
// The range [min, max] is split into NUM_BUCKETS buckets of equal width,
// and each bucket counts how many values fall into it. To estimate how many
// rows match "low <= value <= high", add up the overlapping buckets,
// assuming values are spread evenly inside each bucket.
//
// Example: values 1..1000, 10 buckets of width 100, 100 values each.
//   WHERE id BETWEEN 1 AND 50  -> half of bucket 0 -> estimate 50 rows
class Histogram {
public:
    static constexpr int NUM_BUCKETS = 64;

    // Builds the histogram from sorted values
    void build(const std::vector<int>& sortedValues) {
        totalCount = sortedValues.size();
        counts.assign(NUM_BUCKETS, 0);
        if (sortedValues.empty()) return;

        minValue = sortedValues.front();
        maxValue = sortedValues.back();
        bucketWidth = (static_cast<double>(maxValue) - minValue + 1) / NUM_BUCKETS;

        for (int value : sortedValues) {
            counts[bucketFor(value)]++;
        }
    }

    // Estimated number of values in [low, high] (both inclusive)
    double estimate(long long low, long long high) const {
        if (totalCount == 0 || low > high) return 0;

        // Treat value v as covering [v, v + 1), so a bucket spans
        // [start, start + bucketWidth) on the number line.
        double rangeStart = static_cast<double>(low);
        double rangeEnd = static_cast<double>(high) + 1;

        double estimated = 0;
        for (int b = 0; b < NUM_BUCKETS; ++b) {
            double bucketStart = minValue + b * bucketWidth;
            double bucketEnd = bucketStart + bucketWidth;
            double overlap = std::min(rangeEnd, bucketEnd) - std::max(rangeStart, bucketStart);
            if (overlap > 0) {
                estimated += counts[b] * (overlap / bucketWidth);
            }
        }
        return estimated;
    }

    // How many values the histogram was built from
    uint64_t getTotalCount() const { return totalCount; }

private:
    std::vector<uint64_t> counts;
    uint64_t totalCount = 0;
    int minValue = 0;
    int maxValue = 0;
    double bucketWidth = 1;

    int bucketFor(int value) const {
        int b = static_cast<int>((static_cast<double>(value) - minValue) / bucketWidth);
        return std::min(std::max(b, 0), NUM_BUCKETS - 1);
    }
};
