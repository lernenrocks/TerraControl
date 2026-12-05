#pragma once


namespace Clock
{
    bool init();
    void startNtp();
    bool isValid();
    void update();
}