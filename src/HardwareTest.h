#pragma once

/**
 * @brief TEST ONLY: timed test sequence for the relay of device 0, compiled in with
 *        -D HW_TEST_SEQUENCE (platformio.ini). Parameters and expected behaviour: HardwareTest.cpp.
 */
namespace HardwareTest
{
    void prepareRelay();         ///< after ApDeviceRegistry::init(): failsafe 30 s, mode AUTO
    void run(unsigned long now); ///< from loop(), before the controller: sets the mode of the current step
}
