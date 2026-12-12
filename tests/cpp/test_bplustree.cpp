#include <gtest/gtest.h>
#include "BPlusTree.h"
#include <algorithm>
#include <random>

TEST(BPlusTree, EmptyTree) {
    BPlusTree<int, int> tree(4);
    int value;
    EXPECT_FALSE(tree.search(1, value));
    EXPECT_EQ(tree.firstLeaf(), nullptr);
}

TEST(BPlusTree, FindsEveryKeyAfterManySplits) {
    std::vector<int> keys(5000);
    for (int i = 0; i < 5000; ++i) keys[i] = i * 3 - 7000;
    std::shuffle(keys.begin(), keys.end(), std::mt19937(42));

    BPlusTree<int, int> tree(4); // small order = many splits and a deep tree
    for (int k : keys) tree.insert(k, k * 10);

    for (int k : keys) {
        int value = 0;
        ASSERT_TRUE(tree.search(k, value)) << k;
        EXPECT_EQ(value, k * 10);
    }
    int value;
    EXPECT_FALSE(tree.search(1, value)); // 1 is not a multiple of 3 minus 7000
}

TEST(BPlusTree, LinkedLeavesVisitKeysInSortedOrder) {
    std::vector<int> keys(1000);
    for (int i = 0; i < 1000; ++i) keys[i] = i;
    std::shuffle(keys.begin(), keys.end(), std::mt19937(7));

    BPlusTree<int, int> tree(5);
    for (int k : keys) tree.insert(k, k);

    std::vector<int> visited;
    for (auto* leaf = tree.firstLeaf(); leaf != nullptr; leaf = leaf->next) {
        visited.insert(visited.end(), leaf->keys.begin(), leaf->keys.end());
    }
    std::sort(keys.begin(), keys.end());
    EXPECT_EQ(visited, keys);
}

TEST(BPlusTree, FindLeafReturnsLeafWhereKeyBelongs) {
    BPlusTree<int, int> tree(4);
    for (int k = 0; k < 100; k += 2) tree.insert(k, k);

    auto* leaf = tree.findLeaf(51); // 51 is missing: its leaf holds neighbours
    ASSERT_NE(leaf, nullptr);
    EXPECT_LE(leaf->keys.front(), 52);
    EXPECT_GE(leaf->keys.back(), 50);
}
