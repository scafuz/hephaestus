#include "hep/engine/spsc_queue.hpp"

#include <gtest/gtest.h>

#include <thread>

using hep::SpscQueue;

TEST(SpscQueue, FifoOrderAndCapacity) {
    SpscQueue<int, 4> q;
    EXPECT_EQ(q.front(), nullptr);
    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(q.push(i));
    }
    EXPECT_TRUE(q.full());
    EXPECT_FALSE(q.push(99));
    ASSERT_NE(q.front(), nullptr);
    EXPECT_EQ(*q.front(), 0);
    q.popFront();
    for (int i = 1; i < 4; ++i) {
        EXPECT_EQ(q.pop(), i);
    }
    EXPECT_FALSE(q.pop().has_value());
}

TEST(SpscQueue, ConcurrentProducerConsumerLosesNothing) {
    constexpr int kCount = 200000;
    SpscQueue<int, 256> q;
    std::thread producer([&] {
        for (int i = 0; i < kCount;) {
            if (q.push(i)) {
                ++i;
            }
        }
    });
    int expected = 0;
    while (expected < kCount) {
        if (auto v = q.pop()) {
            ASSERT_EQ(*v, expected);
            ++expected;
        }
    }
    producer.join();
}
