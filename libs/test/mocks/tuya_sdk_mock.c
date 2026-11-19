#include "tuya_sdk_mock.h"

#include "protocol.h" /* ahead of mcu_api.h, as in tuya_link.c */
#include "mcu_api.h"
#include "tuya_link.h"
#include "wifi.h"

#include <string.h>

/* Past this, DPs are counted but not kept, and tuyaSdkMockLastDpValue sees
 * only the first ones: a test of many windows would read stale values. Six or
 * so DPs a window, so this covers twenty windows. */
#define DP_CAPACITY 128
#define RX_CAPACITY 256

#define STRING_CAPACITY 32
#define STRING_MAX      47

static char strings[STRING_CAPACITY][STRING_MAX + 1];
static int  string_count;

static TuyaSdkMockSyncAnswer sync_answer;

/* Synchronous reports sent and not yet answered. */
static int sync_pending;

static uint8_t wifi_state;

/* The scripted boot: `schedule_state` takes effect once wifi_uart_service has
 * been called `schedule_calls` times counting from `schedule_base`.
 *
 * Re-armed by wifi_protocol_init, because that is what the real module forces:
 * it is power-gated, so every report window is a cold boot that has to
 * associate again from nothing. A schedule that only fired once would model a
 * module that stays connected between windows, which this one never is.
 */
static int     schedule_calls;
static uint8_t schedule_state;
static int     schedule_base;
static bool    schedule_set;
static bool    schedule_armed;

static int service_calls;
static int protocol_init_calls;
static int reset_wifi_calls;

/* A frame on every wifi_uart_service() pass: see tuyaSdkMockSetHeartbeats. */
static bool heartbeats;

/* How long a module that takes the reset command takes to say it is pairing. */
#define PAIRING_CALLS 3

static TuyaSdkMockResetAnswer reset_answer;
static int                    resets_to_lose;

/* What mcu_get_reset_wifi_flag() returns, and an answer still on its way to
 * it: it arrives on the next wifi_uart_service() pass, as a frame would. */
static u8   reset_flag;
static bool reset_answer_due;

/* A module restarting into pairing: AP_STATE once wifi_uart_service has been
 * called `pairing_at` times. */
static bool pairing_due;
static int  pairing_at;

static uint8_t rx_bytes[RX_CAPACITY];
static int     rx_byte_count;

static TuyaSdkMockDp dps[DP_CAPACITY];
static int           dp_count;

/* The frame being built: what set_wifi_uart_byte and set_wifi_uart_buffer
 * write, as the real ones write it into wifi_uart_tx_buf past the header. The
 * same room the SDK has, so a write past its end is caught, where on the
 * target it would land on whatever follows the buffer. */
static uint8_t tx_data[WIFIR_UART_SEND_BUF_LMT];
static bool    tx_overrun;

static int frame_count;
static int bad_frame_count;

void tuyaSdkMockReset(void)
{
    wifi_state = WIFI_SATE_UNKNOW;

    schedule_calls = 0;
    schedule_state = WIFI_SATE_UNKNOW;
    schedule_base  = 0;
    schedule_set   = false;
    schedule_armed = false;

    service_calls       = 0;
    protocol_init_calls = 0;
    reset_wifi_calls    = 0;
    heartbeats          = false;

    reset_answer     = TUYA_MOCK_RESET_PAIRS;
    resets_to_lose   = 0;
    reset_flag       = RESET_WIFI_ERROR;
    reset_answer_due = false;
    pairing_due      = false;
    pairing_at       = 0;

    memset(rx_bytes, 0, sizeof(rx_bytes));
    rx_byte_count = 0;

    memset(dps, 0, sizeof(dps));
    dp_count = 0;

    memset(strings, 0, sizeof(strings));
    string_count = 0;

    memset(tx_data, 0, sizeof(tx_data));
    tx_overrun      = false;
    frame_count     = 0;
    bad_frame_count = 0;

    sync_answer  = TUYA_MOCK_SYNC_SILENT;
    sync_pending = 0;
}

void tuyaSdkMockSetSyncAnswer(TuyaSdkMockSyncAnswer answer)
{
    sync_answer = answer;
}

void tuyaSdkMockSetResetAnswer(TuyaSdkMockResetAnswer answer)
{
    reset_answer = answer;
}

void tuyaSdkMockLoseResets(int count)
{
    resets_to_lose = count;
}

void tuyaSdkMockSetHeartbeats(bool on)
{
    heartbeats = on;
}

void tuyaSdkMockSetWifiState(uint8_t state)
{
    wifi_state     = state;
    schedule_set   = false;
    schedule_armed = false;
}

void tuyaSdkMockSetWifiStateAfter(int calls, uint8_t state)
{
    schedule_calls = calls;
    schedule_state = state;
    schedule_base  = service_calls;
    schedule_set   = true;
    schedule_armed = true;
}

/* --- SDK entry points the glue calls -------------------------------------- */

/* The module starts over from nothing: the cached work state is forgotten and
 * the scripted boot runs again from the top. */
static void ModuleRestarts(void)
{
    wifi_state = WIFI_SATE_UNKNOW;

    if (schedule_set)
    {
        schedule_base  = service_calls;
        schedule_armed = true;
    }
}

void wifi_protocol_init(void)
{
    protocol_init_calls++;

    /* The module that owed an answer has been powered off. */
    sync_pending     = 0;
    reset_answer_due = false;
    pairing_due      = false;

    /* The real one drops the ring and resets the cached work state, which is
     * exactly why Tuya_PowerOn has to call it on every window. Modelled,
     * because a test that asserts "the glue does not believe a cold-booting
     * module is already connected" needs this to actually happen. The module
     * is unpowered between windows, so it associates again from nothing every
     * time. */
    ModuleRestarts();
}

void wifi_uart_service(void)
{
    service_calls++;

    /* Everything below that the module says is a frame, and on the target
     * data_handle (system.c) tells the glue of each one before acting on it. */
    if (heartbeats)
    {
        Tuya_OnFrame();
    }

    if (reset_answer_due)
    {
        reset_answer_due = false;
        reset_flag       = RESET_WIFI_SUCCESS;
        Tuya_OnFrame();
    }

    /* Ahead of the scripted boot, which is timed from this moment: whatever it
     * says comes after the pairing, never in the same pass. */
    if (pairing_due && (service_calls >= pairing_at))
    {
        pairing_due = false;
        wifi_state  = AP_STATE;
        Tuya_OnFrame();
    }

    if (schedule_armed && ((service_calls - schedule_base) >= schedule_calls))
    {
        wifi_state     = schedule_state;
        schedule_armed = false;

        /* A schedule of "unknown" is a module that never says anything. */
        if (schedule_state != WIFI_SATE_UNKNOW)
        {
            Tuya_OnFrame();
        }
    }

    /* One answer per pass, as the real one parses one 0x23 frame per answer.
     * On the target, system.c hands it to get_upload_syn_result (protocol.c),
     * which forwards it here unchanged. */
    if ((sync_pending > 0) && (sync_answer != TUYA_MOCK_SYNC_SILENT))
    {
        sync_pending--;
        Tuya_OnFrame();
        Tuya_OnSyncResult((sync_answer == TUYA_MOCK_SYNC_TAKEN) ? 1u : 0u);
    }
}

void uart_receive_input(u8 value)
{
    if (rx_byte_count < RX_CAPACITY)
    {
        rx_bytes[rx_byte_count] = (uint8_t) value;
    }

    rx_byte_count++;
}

u8 mcu_get_wifi_work_state(void)
{
    return wifi_state;
}

u8 mcu_get_reset_wifi_flag(void)
{
    return reset_flag;
}

void mcu_reset_wifi(void)
{
    reset_wifi_calls++;

    /* The real mcu_reset_wifi() clears the answer and forgets the cached
     * state before it transmits (PORTED, ../../../tuya/mcu_api.c), whatever
     * becomes of the command. So a module that was already online when the
     * button was pressed is not online any more until it says so again --
     * which is what keeps a pairing window from taking the old connection for
     * the new one. */
    reset_flag = RESET_WIFI_ERROR;
    wifi_state = WIFI_SATE_UNKNOW;

    if ((resets_to_lose > 0) || (reset_answer == TUYA_MOCK_RESET_LOST))
    {
        if (resets_to_lose > 0)
        {
            resets_to_lose--;
        }

        return;
    }

    /* The real module answers, then restarts and comes back in pairing mode. */
    reset_answer_due = true;
    ModuleRestarts();

    if (reset_answer == TUYA_MOCK_RESET_PAIRS)
    {
        pairing_due   = true;
        pairing_at    = service_calls + PAIRING_CALLS;
        schedule_base = pairing_at;
    }
}

/* --- The DP frames ----------------------------------------------------------
 *
 * tuya_link builds its reports itself, with the SDK's byte writers, and sends
 * each as one frame. So what is captured is the frame, and it is taken apart
 * here the way the module reads it: DP after DP, each an id, a type, two
 * bytes of length and the value. That checks the layout as well as the
 * values, which the SDK's own one-DP senders used to be trusted with. */

u16 set_wifi_uart_byte(u16 dest, u8 byte)
{
    if (dest < WIFIR_UART_SEND_BUF_LMT)
    {
        tx_data[dest] = (uint8_t) byte;
    }
    else
    {
        tx_overrun = true;
    }

    return (u16) (dest + 1u);
}

u16 set_wifi_uart_buffer(u16 dest, const u8* src, u16 len)
{
    for (u16 i = 0u; i < len; i++)
    {
        dest = set_wifi_uart_byte(dest, src[i]);
    }

    return dest;
}

static void RecordString(const uint8_t* text, uint16_t len)
{
    if (string_count < STRING_CAPACITY)
    {
        uint16_t kept = (len > STRING_MAX) ? STRING_MAX : len;

        memcpy(strings[string_count], text, kept);
        strings[string_count][kept] = '\0';
    }

    string_count++;
}

static void RecordDp(uint8_t dpid, uint8_t type, bool sync, int frame, uint32_t value)
{
    if (dp_count < DP_CAPACITY)
    {
        dps[dp_count].dpid  = dpid;
        dps[dp_count].type  = type;
        dps[dp_count].sync  = sync;
        dps[dp_count].frame = frame;
        dps[dp_count].value = value;
    }

    dp_count++;
}

/* The size a DP of this type must have, or 0 for any (a string), or -1 for a
 * type this product does not use. */
static int SizeOfType(uint8_t type)
{
    switch (type)
    {
    case DP_TYPE_VALUE:  return 4;
    case DP_TYPE_ENUM:   return 1;
    case DP_TYPE_BOOL:   return 1;
    case DP_TYPE_STRING: return 0;
    default:             return -1;
    }
}

/* The type each DP has on the platform (the product's DP list, tuya/protocol.h),
 * or -1 for an id it does not have. The cloud drops a DP sent as another type. */
static int TypeOfDp(uint8_t dpid)
{
    switch (dpid)
    {
    case DPID_TEMP_CURRENT:            return DP_TYPE_VALUE;
    case DPID_HUMIDITY_VALUE:          return DP_TYPE_VALUE;
    case DPID_BATTERY_STATE:           return DP_TYPE_ENUM;
    case DPID_BATTERY_PERCENTAGE:      return DP_TYPE_VALUE;
    case DPID_BATTERY_MIN_VOLTAGE:     return DP_TYPE_VALUE;
    case DPID_BATTERY_DAMAGED:         return DP_TYPE_BOOL;
    case DPID_BATTERY_AVG_MIN_VOLTAGE: return DP_TYPE_VALUE;
    case DPID_DIAG:                    return DP_TYPE_STRING;
    default:                           return -1;
    }
}

/* Takes the frame's DPs apart and records them. False, with whatever came
 * before the fault recorded, if they are not exactly the frame's `len` bytes
 * of well-formed DPs, each of the product's and of its type. */
static bool ParseDps(uint16_t len, bool sync, int frame)
{
    uint16_t at = 0u;

    while (at < len)
    {
        if ((len - at) < 4u)
        {
            return false;
        }

        uint8_t  dpid = tx_data[at];
        uint8_t  type = tx_data[at + 1u];
        uint16_t size = (uint16_t) ((tx_data[at + 2u] << 8) | tx_data[at + 3u]);
        int      must = SizeOfType(type);

        at = (uint16_t) (at + 4u);

        if ((TypeOfDp(dpid) != (int) type) || (must < 0) || ((must > 0) && (size != (uint16_t) must)) ||
            (size > (len - at)))
        {
            return false;
        }

        uint32_t value = 0u;

        if (type == DP_TYPE_STRING)
        {
            /* A string's "value" is its length; the text is kept apart. */
            RecordString(&tx_data[at], size);
            value = size;
        }
        else
        {
            /* At wire width, high byte first, which is what lets a test
             * assert the two's-complement form of a sub-zero temperature. */
            for (uint16_t i = 0u; i < size; i++)
            {
                value = (value << 8) | tx_data[at + i];
            }

            if ((type == DP_TYPE_BOOL) && (value > 1u))
            {
                return false;
            }
        }

        RecordDp(dpid, type, sync, frame, value);

        at = (uint16_t) (at + size);
    }

    return true;
}

void wifi_uart_write_frame(u8 fr_type, u8 fr_ver, u16 len)
{
    bool sync  = (fr_type == STATE_UPLOAD_SYN_CMD);
    int  frame = frame_count++;

    /* A report, plain or synchronous, from the MCU, with something in it and
     * nothing written past the buffer. */
    bool ok = ((fr_type == STATE_UPLOAD_CMD) || sync) && (fr_ver == MCU_TX_VER) && (len > 0u) &&
              (len <= WIFIR_UART_SEND_BUF_LMT) && !tx_overrun;

    if (!ok || !ParseDps((uint16_t) len, sync, frame))
    {
        bad_frame_count++;
    }

    tx_overrun = false;

    if (sync)
    {
        sync_pending++;
    }
}

/* --- Accessors ------------------------------------------------------------ */

int tuyaSdkMockServiceCalls(void)
{
    return service_calls;
}

int tuyaSdkMockProtocolInitCalls(void)
{
    return protocol_init_calls;
}

int tuyaSdkMockResetWifiCalls(void)
{
    return reset_wifi_calls;
}

int tuyaSdkMockRxByteCount(void)
{
    return rx_byte_count;
}

uint8_t tuyaSdkMockRxByteAt(int index)
{
    if ((index < 0) || (index >= rx_byte_count) || (index >= RX_CAPACITY))
    {
        return 0u;
    }

    return rx_bytes[index];
}

int tuyaSdkMockDpCount(void)
{
    return dp_count;
}

int tuyaSdkMockFrameCount(void)
{
    return frame_count;
}

int tuyaSdkMockBadFrameCount(void)
{
    return bad_frame_count;
}

bool tuyaSdkMockDpAt(int index, TuyaSdkMockDp* out)
{
    if ((index < 0) || (index >= dp_count) || (index >= DP_CAPACITY) || (out == NULL))
    {
        return false;
    }

    *out = dps[index];

    return true;
}

int tuyaSdkMockStringCount(void)
{
    return string_count;
}

const char* tuyaSdkMockStringAt(int index)
{
    if ((index < 0) || (index >= string_count) || (index >= STRING_CAPACITY))
    {
        return "";
    }

    return strings[index];
}

bool tuyaSdkMockLastDpValue(uint8_t dpid, uint32_t* out_value)
{
    int limit = (dp_count < DP_CAPACITY) ? dp_count : DP_CAPACITY;

    for (int i = limit - 1; i >= 0; i--)
    {
        if (dps[i].dpid == dpid)
        {
            if (out_value != NULL)
            {
                *out_value = dps[i].value;
            }

            return true;
        }
    }

    return false;
}
