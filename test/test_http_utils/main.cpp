/**
 * @file main.cpp
 * @brief Entry point of the native unit tests (pio test -e native), runs all TEST() blocks.
 */

#include <gtest/gtest.h>

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
