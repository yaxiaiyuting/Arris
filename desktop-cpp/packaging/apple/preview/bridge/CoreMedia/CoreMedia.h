#pragma once
#include <stdint.h>
typedef struct { int64_t value; int32_t timescale; uint32_t flags; int64_t epoch; } CMTime;
extern "C" double CMTimeGetSeconds(CMTime);
extern "C" CMTime CMTimeMake(int64_t,int32_t);
