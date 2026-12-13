/*
 * Derived from pico-examples/usb/host/host_cdc_msc_hid/hid_app.c, which is
 * Copyright (c) 2021, Ha Thach (tinyusb.org)
 * Further changes are Copyright 2024 Matt Evans
 *
 * The MIT License (MIT)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "bsp/rp2040/boards/adafruit_fruit_jam/board.h"
#include "tusb.h"

#include "kbd.h"

//--------------------------------------------------------------------+
// MACRO TYPEDEF CONSTANT ENUM DECLARATION
//--------------------------------------------------------------------+

// If your host terminal support ansi escape code such as TeraTerm
// it can be use to simulate mouse cursor movement within terminal
#define USE_ANSI_ESCAPE   0

#define MAX_REPORT  4

static uint8_t const keycode2ascii[128][2] =  { HID_KEYCODE_TO_ASCII };

// Each HID instance can has multiple reports
static struct
{
        uint8_t report_count;
        tuh_hid_report_info_t report_info[MAX_REPORT];
} hid_info[CFG_TUH_HID];

/* Reports per HID interface, zero-length ones (a failed transfer is still
 * passed up) and failed re-arms, for the 030 machine's once-a-second log
 * (mac030_input_report): to tell a mouse that stops sending from one whose
 * transfers fail */
volatile uint32_t hid_reports[CFG_TUH_HID], hid_empty_reports[CFG_TUH_HID], hid_rearm_failures;

/* These callbacks run in tuh_task on core 0, which also keeps the video
 * line ring (about 0.5ms) full, and a UART printf past the 32-byte FIFO
 * blocks for milliseconds at 115200 baud.  Queue the lines here; core 1
 * prints them from mac030_input_poll (hid_log_drain). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "hardware/sync.h"
enum { HID_LOG_LINES = 16, HID_LOG_LEN = 64 };
static char hid_log_buf[HID_LOG_LINES][HID_LOG_LEN];
static volatile uint32_t hid_log_head, hid_log_tail;

static void hid_log(const char *fmt, ...)
{
        uint32_t h = hid_log_head;
        if (h - hid_log_tail >= HID_LOG_LINES)
                return;		/* full: drop the line rather than block */
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(hid_log_buf[h % HID_LOG_LINES], HID_LOG_LEN, fmt, ap);
        va_end(ap);
        __dmb();
        hid_log_head = h + 1;
}

void hid_log_drain(void)
{
        while (hid_log_tail != hid_log_head) {
                __dmb();
                fputs(hid_log_buf[hid_log_tail % HID_LOG_LINES], stdout);
                __dmb();
                hid_log_tail++;
        }
}
#define HID_PRINTF hid_log
const int hid_interfaces = CFG_TUH_HID;

static void process_kbd_report(uint8_t dev_addr, uint8_t instance, hid_keyboard_report_t const *report);
static void process_mouse_report(uint8_t dev_addr, uint8_t instance, hid_mouse_report_t const * report);
static void process_generic_report(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len);
static void kbd_unplugged(uint8_t dev_addr, uint8_t instance);
static void mouse_unplugged(uint8_t dev_addr, uint8_t instance);

void hid_app_task(void)
{
        // nothing to do
}

//--------------------------------------------------------------------+
// TinyUSB Callbacks
//--------------------------------------------------------------------+

// Invoked when device with hid interface is mounted
// Report descriptor is also available for use. tuh_hid_parse_report_descriptor()
// can be used to parse common/simple enough descriptor.
// Note: if report descriptor length > CFG_TUH_ENUMERATION_BUFSIZE, it will be skipped
// therefore report_desc = NULL, desc_len = 0
void tuh_hid_mount_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* desc_report, uint16_t desc_len)
{
        HID_PRINTF("HID device address = %d, instance = %d is mounted\r\n", dev_addr, instance);

        // Interface protocol (hid_interface_protocol_enum_t)
        const char* protocol_str[] = { "None", "Keyboard", "Mouse" };
        uint8_t const itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);

        HID_PRINTF("HID Interface Protocol = %s\r\n",
                   itf_protocol < 3 ? protocol_str[itf_protocol] : "Unknown");

        // By default host stack will use activate boot protocol on supported interface.
        // Therefore for this simple example, we only need to parse generic report descriptor (with built-in parser)
        if ( itf_protocol == HID_ITF_PROTOCOL_NONE && instance < CFG_TUH_HID )
        {
                hid_info[instance].report_count = tuh_hid_parse_report_descriptor(hid_info[instance].report_info, MAX_REPORT, desc_report, desc_len);
                HID_PRINTF("HID has %u reports \r\n", hid_info[instance].report_count);
        }

        // request to receive report
        // tuh_hid_report_received_cb() will be invoked when report is available
        if ( !tuh_hid_receive_report(dev_addr, instance) )
        {
                HID_PRINTF("Error: cannot request to receive report\r\n");
        }
}

// Invoked when device with hid interface is un-mounted
void tuh_hid_umount_cb(uint8_t dev_addr, uint8_t instance)
{
        HID_PRINTF("HID device address = %d, instance = %d is unmounted\r\n", dev_addr, instance);
        kbd_unplugged(dev_addr, instance);
        mouse_unplugged(dev_addr, instance);
}

// Invoked when received report from device via interrupt endpoint
void tuh_hid_report_received_cb(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len)
{
        uint8_t const itf_protocol = tuh_hid_interface_protocol(dev_addr, instance);

        if (instance < CFG_TUH_HID) {
                hid_reports[instance]++;
                if (len == 0)
                        hid_empty_reports[instance]++;
        }

        /* Log the first few reports, to tell "enumerated but silent" from
         * "reports arrive" when debugging over the UART.  Not on the 030
         * machine: core 0 also feeds its scan-out, and 12ms of blocking UART
         * output there makes lines late. */

        /* A failed transfer is passed up with len 0 and the previous report
         * still in the buffer: never apply it, or the last mouse delta
         * repeats every few frames */
        if (len > 0) switch (itf_protocol)
        {
        case HID_ITF_PROTOCOL_KEYBOARD:
                TU_LOG2("HID receive boot keyboard report\r\n");
                if (len >= sizeof(hid_keyboard_report_t))
                        process_kbd_report(dev_addr, instance, (hid_keyboard_report_t const*) report);
                break;

        case HID_ITF_PROTOCOL_MOUSE:
                TU_LOG2("HID receive boot mouse report\r\n");
                if (len >= 3)   /* buttons, x, y */
                        process_mouse_report(dev_addr, instance, (hid_mouse_report_t const*) report);
                break;

        default:
                // Generic report requires matching ReportID and contents with previous parsed report info
                process_generic_report(dev_addr, instance, report, len);
                break;
        }

        // continue to request to receive report
        if ( !tuh_hid_receive_report(dev_addr, instance) )
        {
                hid_rearm_failures++;
                HID_PRINTF("Error: cannot request to receive report\r\n");
        }
}

//--------------------------------------------------------------------+
// Keyboard
//--------------------------------------------------------------------+

/* One report state per keyboard interface, so two keyboards (or a
 * composite device) don't release each other's keys */
#define KBD_SLOTS 4
static struct {
        bool used;
        uint8_t dev_addr, instance;
        kbd_report_state_t state;
} kbds[KBD_SLOTS];

static kbd_report_state_t *kbd_state(uint8_t dev_addr, uint8_t instance)
{
        int free_slot = -1;
        for (int i = 0; i < KBD_SLOTS; i++) {
                if (kbds[i].used && kbds[i].dev_addr == dev_addr && kbds[i].instance == instance)
                        return &kbds[i].state;
                if (!kbds[i].used && free_slot < 0)
                        free_slot = i;
        }
        if (free_slot < 0)
                return NULL;
        kbds[free_slot].used = true;
        kbds[free_slot].dev_addr = dev_addr;
        kbds[free_slot].instance = instance;
        memset(&kbds[free_slot].state, 0, sizeof kbds[free_slot].state);
        return &kbds[free_slot].state;
}

static void process_kbd_report(uint8_t dev_addr, uint8_t instance, hid_keyboard_report_t const *report)
{
        kbd_report_state_t *s = kbd_state(dev_addr, instance);
        if (s)
                kbd_report(s, report->modifier, report->keycode);
}

/* A keyboard went away: release what it held */
static void kbd_unplugged(uint8_t dev_addr, uint8_t instance)
{
        for (int i = 0; i < KBD_SLOTS; i++)
                if (kbds[i].used && kbds[i].dev_addr == dev_addr && kbds[i].instance == instance) {
                        kbd_report_release_all(&kbds[i].state);
                        kbds[i].used = false;
                }
}

//--------------------------------------------------------------------+
// Mouse
//--------------------------------------------------------------------+

/* Read by core 1 (src/mac030/input.cpp); written only here, on core 0.
 * cursor_x/y wrap as uint32_t; button transitions are queued in a lock-free
 * ring so quick clicks or clicks during SD I/O stalls are never dropped. */
volatile uint32_t cursor_x = 0;
volatile uint32_t cursor_y = 0;
volatile int cursor_button = 0;

enum { BTN_Q_SIZE = 32, BTN_Q_MASK = BTN_Q_SIZE - 1 };
static uint8_t btn_q[BTN_Q_SIZE];
static unsigned int btn_q_prod, btn_q_cons;

static void btn_q_push(bool down)
{
        unsigned int next = (btn_q_prod + 1) & BTN_Q_MASK;
        if (next == __atomic_load_n(&btn_q_cons, __ATOMIC_ACQUIRE))
                return;
        btn_q[btn_q_prod] = down ? 1 : 0;
        __atomic_store_n(&btn_q_prod, next, __ATOMIC_RELEASE);
}

bool hid_mouse_button_pop(bool *down)
{
        unsigned int prod = __atomic_load_n(&btn_q_prod, __ATOMIC_ACQUIRE);
        unsigned int cons = __atomic_load_n(&btn_q_cons, __ATOMIC_RELAXED);
        if (prod == cons)
                return false;
        *down = btn_q[cons] != 0;
        __atomic_store_n(&btn_q_cons, (cons + 1) & BTN_Q_MASK, __ATOMIC_RELEASE);
        return true;
}

#define MOUSE_SLOTS 4
static struct {
        bool used;
        uint8_t dev_addr, instance;
        bool down;
} mice[MOUSE_SLOTS];

static void update_mouse_button(void)
{
        int any = 0;
        for (int i = 0; i < MOUSE_SLOTS; i++)
                if (mice[i].used && mice[i].down)
                        any = 1;
        if (any != cursor_button) {
                cursor_button = any;
                btn_q_push(any != 0);
        }
}

static void process_mouse_report(uint8_t dev_addr, uint8_t instance, hid_mouse_report_t const * report)
{
        /* Either button clicks, and the whole movement goes to the Mac,
         * whose Mouse control panel sets the tracking speed */
        bool down = (report->buttons & (MOUSE_BUTTON_LEFT | MOUSE_BUTTON_RIGHT)) != 0;
        int slot = -1, free_slot = -1;
        for (int i = 0; i < MOUSE_SLOTS; i++) {
                if (mice[i].used && mice[i].dev_addr == dev_addr && mice[i].instance == instance) {
                        slot = i;
                        break;
                }
                if (!mice[i].used && free_slot < 0)
                        free_slot = i;
        }
        if (slot < 0 && free_slot >= 0) {
                slot = free_slot;
                mice[slot].used = true;
                mice[slot].dev_addr = dev_addr;
                mice[slot].instance = instance;
        }
        if (slot >= 0) {
                mice[slot].down = down;
                update_mouse_button();
        } else if ((int)down != cursor_button) {
                cursor_button = down ? 1 : 0;
                btn_q_push(down);
        }
        cursor_x = cursor_x + (uint32_t)(int32_t)report->x;
        cursor_y = cursor_y + (uint32_t)(int32_t)report->y;
}

static void mouse_unplugged(uint8_t dev_addr, uint8_t instance)
{
        for (int i = 0; i < MOUSE_SLOTS; i++)
                if (mice[i].used && mice[i].dev_addr == dev_addr && mice[i].instance == instance) {
                        mice[i].used = false;
                        mice[i].down = false;
                }
        update_mouse_button();
}

//--------------------------------------------------------------------+
// Generic Report
//--------------------------------------------------------------------+
static void process_generic_report(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len)
{
        if (len == 0 || instance >= CFG_TUH_HID)
                return;

        uint8_t const rpt_count = hid_info[instance].report_count;
        tuh_hid_report_info_t* rpt_info_arr = hid_info[instance].report_info;
        tuh_hid_report_info_t* rpt_info = NULL;

        if ( rpt_count == 1 && rpt_info_arr[0].report_id == 0)
        {
                // Simple report without report ID as 1st byte
                rpt_info = &rpt_info_arr[0];
        }else
        {
                // Composite report, 1st byte is report ID, data starts from 2nd byte
                uint8_t const rpt_id = report[0];

                // Find report id in the arrray
                for(uint8_t i=0; i<rpt_count; i++)
                {
                        if (rpt_id == rpt_info_arr[i].report_id )
                        {
                                rpt_info = &rpt_info_arr[i];
                                break;
                        }
                }

                report++;
                len--;
        }

        if (!rpt_info)
        {
                HID_PRINTF("Couldn't find the report info for this report !\r\n");
                return;
        }

        // For complete list of Usage Page & Usage checkout src/class/hid/hid.h. For examples:
        // - Keyboard                     : Desktop, Keyboard
        // - Mouse                        : Desktop, Mouse
        // - Gamepad                      : Desktop, Gamepad
        // - Consumer Control (Media Key) : Consumer, Consumer Control
        // - System Control (Power key)   : Desktop, System Control
        // - Generic (vendor)             : 0xFFxx, xx
        if ( rpt_info->usage_page == HID_USAGE_PAGE_DESKTOP )
        {
                switch (rpt_info->usage)
                {
                case HID_USAGE_DESKTOP_KEYBOARD:
                        TU_LOG1("HID receive keyboard report\r\n");
                        // Assume keyboard follow boot report layout
                        if (len >= sizeof(hid_keyboard_report_t))
                                process_kbd_report(dev_addr, instance, (hid_keyboard_report_t const*) report);
                        break;

                case HID_USAGE_DESKTOP_MOUSE:
                        TU_LOG1("HID receive mouse report\r\n");
                        // Assume mouse follow boot report layout
                        if (len >= 3)   /* buttons, x, y */
                                process_mouse_report(dev_addr, instance, (hid_mouse_report_t const*) report);
                        break;

                default: break;
                }
        }
}
