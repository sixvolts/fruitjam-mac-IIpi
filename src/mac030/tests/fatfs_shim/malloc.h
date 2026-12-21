#pragma once
#include <stdlib.h>
struct mallinfo { int fordblks; };
static inline struct mallinfo mallinfo(void) { struct mallinfo m = { 1 << 20 }; return m; }
