// What the Arduino core normally supplies to RadioLibWrappers.cpp.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <algorithm>
#include <cmath>
inline long random(long lo, long hi) { (void)hi; return lo; }
#ifndef min
#define min(a,b) ((a)<(b)?(a):(b))
#endif
#ifndef max
#define max(a,b) ((a)>(b)?(a):(b))
#endif
