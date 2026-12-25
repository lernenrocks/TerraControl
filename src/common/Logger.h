#pragma once
#include <Arduino.h>

/**
 * @brief Log output of the whole firmware, currently to the serial console.
 *
 * Every line starts with the local time, or "boot+<seconds>s" while the clock is not set.
 * Takes the time from time() instead of Clock, so common/ depends on no other module.
 * Called from both tasks. log() may block on a full serial buffer.
 */
namespace Logger
{
    enum class ErrorLevel
    {
        MESSAGE, /**< log a Message */
        WARN, /**< low concern for logfile */
        ERROR /**< high concern for logfile and console */
    };

    void log(ErrorLevel err, const char* msg);
}
