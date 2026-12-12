#include <gtest/gtest.h>
#include "Histogram.h"

TEST(Histogram, EmptyHistogramEstimatesZero) {
    Histogram h;
    h.build({});
    EXPECT_EQ(h.estimate(0, 100), 0);
}

TEST(Histogram, UniformDataGivesAccurateEstimates) {
    std::vector<int> values;
    for (int i = 1; i <= 10000; ++i) values.push_back(i);
    Histogram h;
    h.build(values);

    EXPECT_EQ(h.getTotalCount(), 10000u);
    EXPECT_NEAR(h.estimate(1, 10000), 10000, 1);
    EXPECT_NEAR(h.estimate(1, 5000), 5000, 50);
    EXPECT_NEAR(h.estimate(2001, 3000), 1000, 20);
    EXPECT_NEAR(h.estimate(500, 500), 1, 0.5);
}

TEST(Histogram, RangesOutsideTheDataEstimateZero) {
    std::vector<int> values;
    for (int i = 100; i < 200; ++i) values.push_back(i);
    Histogram h;
    h.build(values);

    EXPECT_EQ(h.estimate(0, 50), 0);
    EXPECT_EQ(h.estimate(500, 900), 0);
    EXPECT_EQ(h.estimate(150, 100), 0); // empty range
}

TEST(Histogram, SkewedDataIsReflectedInTheBuckets) {
    std::vector<int> values;
    for (int i = 0; i < 900; ++i) values.push_back(i);           // dense: 900 values in [0, 900)
    for (int i = 0; i < 100; ++i) values.push_back(10000 + i * 900); // sparse tail up to ~99100
    Histogram h;
    h.build(values);

    // The dense first bucket must be estimated far higher than an equally wide later range
    double dense = h.estimate(0, 1500);
    double sparse = h.estimate(50000, 51500);
    EXPECT_GT(dense, 800);
    EXPECT_LT(sparse, 10);
}
