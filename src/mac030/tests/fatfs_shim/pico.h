/* Just enough of the Pico SDK to build pico/files_fatfs.c on the host */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define __not_in_flash_func(f) f
