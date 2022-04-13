#pragma once

#include "types.h"

typedef u32 mutex_t;

void mutex_lock(mutex_t *mutex);
void mutex_release(mutex_t *mutex);
int mutex_islocked(mutex_t* mutex);