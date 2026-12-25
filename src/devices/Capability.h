#pragma once

#include <cstdint>

/**
 * @brief What an entity can do, asked with `EntityBase::as<T>()`. RAM only, never stored.
 *
 * Replaces dynamic_cast: the ESP32 builds with -fno-rtti.
 */
enum class Capability : uint8_t
{
    RELAY,
    MEASUREMENT,
};