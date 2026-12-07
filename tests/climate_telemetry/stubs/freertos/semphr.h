#pragma once
#include <assert.h>
typedef int *SemaphoreHandle_t;
static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) { static int held; return &held; }
static inline int xSemaphoreTake(SemaphoreHandle_t m, unsigned t) { (void)t; assert(!*m); *m=1; return 1; }
static inline int xSemaphoreGive(SemaphoreHandle_t m) { assert(*m); *m=0; return 1; }
