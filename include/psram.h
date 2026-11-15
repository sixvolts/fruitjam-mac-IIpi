#ifndef PSRAM_H
#define PSRAM_H

#include <stddef.h>

/* PIN_PSRAM_CS and USE_PSRAM come from the build */
extern size_t _psram_size;
void setup_psram(void);

#endif
