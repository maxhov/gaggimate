// Nothing stored, like on a new board.
#pragma once

#include <Arduino.h>

class Preferences {
  public:
    bool begin(const char *, bool = false) { return false; }
    void end() {}
    bool isKey(const char *) { return false; }
    size_t getBytesLength(const char *) { return 0; }
    size_t getBytes(const char *, void *, size_t) { return 0; }
    size_t putBytes(const char *, const void *, size_t) { return 0; }

    int getInt(const char *, int value) { return value; }
    unsigned long getULong(const char *, unsigned long value) { return value; }
    bool getBool(const char *, bool value) { return value; }
    float getFloat(const char *, float value) { return value; }
    double getDouble(const char *, double value) { return value; }
    String getString(const char *, const String &value) { return value; }
    size_t putInt(const char *, int) { return 0; }
    size_t putULong(const char *, unsigned long) { return 0; }
    size_t putBool(const char *, bool) { return 0; }
    size_t putFloat(const char *, float) { return 0; }
    size_t putDouble(const char *, double) { return 0; }
    size_t putString(const char *, const String &) { return 0; }
};
