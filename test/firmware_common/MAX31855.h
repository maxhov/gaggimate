// The thermometer chip. A test sets what it measures.
#pragma once

#include <cstdint>

#define STATUS_OK 0
#define STATUS_OPEN_CIRCUIT 1

class MAX31855 {
  public:
    inline static float measured = 0.0f;
    inline static int status = STATUS_OK;

    MAX31855(int, int, int) {}
    void begin() {}
    void setSPIspeed(uint32_t) {}
    int read() { return status; }
    float getTemperature() { return measured; }
};
