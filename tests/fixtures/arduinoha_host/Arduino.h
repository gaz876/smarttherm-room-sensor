#pragma once
#include <stdint.h>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cmath>
using byte=uint8_t;
struct __FlashStringHelper;
#define PROGMEM
#define strlen_P strlen
#define strcmp_P strcmp
#define strcpy_P strcpy
#define strcat_P strcat
#define memcpy_P memcpy
#define memcmp_P memcmp
#define pgm_read_byte(p) (*(const unsigned char*)(p))
#define pgm_read_ptr(p) (*(p))
#define PGM_P const char*
#define F(s) reinterpret_cast<const __FlashStringHelper*>(s)
inline unsigned long millis(){ return 42000; }
inline char *dtostrf(double v,signed char width,unsigned char p,char *s) {
    std::sprintf(s,"%*.*f",(int)width,(int)p,v); return s;
}
inline char *itoa(int v,char *s,int radix) {
    if(radix==10) std::sprintf(s,"%d",v);else std::sprintf(s,"%x",v);return s;
}
inline char *ultoa(unsigned long v,char *s,int radix) {
    if(radix==10) std::sprintf(s,"%lu",v);else std::sprintf(s,"%lx",v);return s;
}
inline char *ltoa(long v,char *s,int radix) {
    if(radix==10) std::sprintf(s,"%ld",v);else std::sprintf(s,"%lx",(unsigned long)v);return s;
}
using boolean=bool;
inline void yield(){}
