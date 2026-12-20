/* SRAM-resident TinyUSB FIFO helpers and bounds-safe HID report descriptor
 * parser, linked via -Wl,--wrap=... so the lib/tinyusb submodule stays clean.
 *
 * 1. __wrap_tu_fifo_write / __wrap_tu_fifo_read:
 *    Called by TinyUSB's osal_queue_send/receive while Core 0 holds a critical
 *    section (PRIMASK=1).  Running from SRAM with an inline byte copy (no
 *    Flash memcpy) prevents XIP cache misses from stalling Core 0 IRQs.
 * 2. __wrap_tuh_hid_parse_report_descriptor:
 *    Fixes three upstream bounds bugs in lib/tinyusb hid_host.c:
 *    - HID 1.11 item size code 3 encodes 4 bytes, not 3.
 *    - Bounds-checks desc_len >= size before reading data or subtracting
 *      (preventing uint16_t underflow -> SRAM walk / HardFault).
 *    - Clamps usage_page copy to sizeof(info->usage_page). */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "pico.h"
#include "tusb.h"
#include "common/tusb_fifo.h"

static inline __attribute__((always_inline)) void sram_copy(uint8_t *dst, const uint8_t *src, uint16_t n)
{
	while (n--)
		*dst++ = *src++;
}

static inline __attribute__((always_inline)) uint16_t sram_ff_count(uint16_t depth, uint16_t wr_idx, uint16_t rd_idx)
{
	if (wr_idx >= rd_idx)
		return (uint16_t)(wr_idx - rd_idx);
	return (uint16_t)(2u * depth - (rd_idx - wr_idx));
}

static inline __attribute__((always_inline)) uint16_t sram_advance_index(uint16_t depth, uint16_t idx, uint16_t offset)
{
	uint16_t new_idx = (uint16_t)(idx + offset);
	if (idx > new_idx || new_idx >= (uint16_t)(2u * depth)) {
		uint16_t non_used = (uint16_t)(UINT16_MAX - (2u * depth - 1u));
		new_idx = (uint16_t)(new_idx + non_used);
	}
	return new_idx;
}

static inline __attribute__((always_inline)) uint16_t sram_idx2ptr(uint16_t depth, uint16_t idx)
{
	while (idx >= depth)
		idx -= depth;
	return idx;
}

bool __not_in_flash_func(__wrap_tu_fifo_write)(tu_fifo_t *f, const void *data)
{
	uint16_t const depth = f->depth;
	uint16_t const wr_idx = f->wr_idx;
	uint16_t const rd_idx = f->rd_idx;

	if (sram_ff_count(depth, wr_idx, rd_idx) == depth && !f->overwritable)
		return false;

	uint16_t wr_ptr = sram_idx2ptr(depth, wr_idx);
	uint16_t item_size = f->item_size;
	sram_copy(f->buffer + (uint32_t)wr_ptr * item_size, (const uint8_t *)data, item_size);
	f->wr_idx = sram_advance_index(depth, wr_idx, 1u);
	return true;
}

bool __not_in_flash_func(__wrap_tu_fifo_read)(tu_fifo_t *f, void *buffer)
{
	uint16_t const depth = f->depth;
	uint16_t const wr_idx = f->wr_idx;
	uint16_t rd_idx = f->rd_idx;
	uint16_t cnt = sram_ff_count(depth, wr_idx, rd_idx);

	if (cnt == 0)
		return false;

	if (cnt > depth) {
		rd_idx = (wr_idx >= depth) ? (uint16_t)(wr_idx - depth) : (uint16_t)(wr_idx + depth);
		f->rd_idx = rd_idx;
	}

	uint16_t rd_ptr = sram_idx2ptr(depth, rd_idx);
	uint16_t item_size = f->item_size;
	sram_copy((uint8_t *)buffer, f->buffer + (uint32_t)rd_ptr * item_size, item_size);
	f->rd_idx = sram_advance_index(depth, rd_idx, 1u);
	return true;
}

uint8_t __wrap_tuh_hid_parse_report_descriptor(tuh_hid_report_info_t *report_info_arr,
					       uint8_t arr_count,
					       uint8_t const *desc_report,
					       uint16_t desc_len)
{
	if (!report_info_arr || !arr_count || !desc_report)
		return 0;

	memset(report_info_arr, 0, (size_t)arr_count * sizeof(tuh_hid_report_info_t));

	uint8_t report_num = 0;
	tuh_hid_report_info_t *info = report_info_arr;
	uint8_t ri_collection_depth = 0;

	while (desc_len > 0 && report_num < arr_count) {
		uint8_t b = *desc_report++;
		desc_len--;

		/* Long item (0xFE): 1 byte data size + 1 byte long item tag + payload */
		if (b == 0xFEu) {
			if (desc_len < 2u)
				break;
			uint8_t long_len = desc_report[0];
			uint16_t skip = (uint16_t)(2u + long_len);
			if (desc_len < skip)
				break;
			desc_report += skip;
			desc_len = (uint16_t)(desc_len - skip);
			continue;
		}

		uint8_t const raw_size = b & 0x03u;
		uint8_t const size = (raw_size == 3u) ? 4u : raw_size;
		uint8_t const type = (b >> 2) & 0x03u;
		uint8_t const tag  = (b >> 4) & 0x0Fu;

		if (desc_len < size)
			break;

		uint8_t const data8 = (size > 0) ? desc_report[0] : 0;

		switch (type) {
		case RI_TYPE_MAIN:
			if (tag == RI_MAIN_COLLECTION) {
				ri_collection_depth++;
			} else if (tag == RI_MAIN_COLLECTION_END && ri_collection_depth > 0) {
				ri_collection_depth--;
				if (ri_collection_depth == 0) {
					info++;
					report_num++;
				}
			}
			break;

		case RI_TYPE_GLOBAL:
			if (tag == RI_GLOBAL_USAGE_PAGE) {
				if (ri_collection_depth == 0 && size > 0) {
					uint8_t n = size > sizeof(info->usage_page)
						? (uint8_t)sizeof(info->usage_page) : size;
					info->usage_page = 0;
					memcpy(&info->usage_page, desc_report, n);
				}
			} else if (tag == RI_GLOBAL_REPORT_ID && size > 0) {
				info->report_id = data8;
			}
			break;

		case RI_TYPE_LOCAL:
			if (tag == RI_LOCAL_USAGE && ri_collection_depth == 0 && size > 0) {
				info->usage = data8;
			}
			break;

		default:
			break;
		}

		desc_report += size;
		desc_len = (uint16_t)(desc_len - size);
	}

	return report_num;
}
