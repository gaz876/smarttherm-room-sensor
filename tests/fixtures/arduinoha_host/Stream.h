#pragma once
#include "Arduino.h"
class Print {
public:
    virtual size_t write(uint8_t)=0;
    virtual size_t write(const uint8_t *b,size_t n) {
        size_t z=0; for(size_t i=0;i<n;++i)z+=write(b[i]); return z;
    }
    size_t print(const __FlashStringHelper *b) {
        return write(reinterpret_cast<const uint8_t*>(b),strlen(reinterpret_cast<const char*>(b)));
    }
};
class Stream : public Print {};
