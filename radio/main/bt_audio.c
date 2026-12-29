// Copyright (C) 2026 DIYLAB-DE
// This file is part of CYD-Radio, licensed under the GNU General Public License version 3, see LICENSE. Additional permissions under section 7 apply, see ADDITIONAL-PERMISSION.md.

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "esp_a2dp_api.h"
#include "esp_a2dp_legacy_api.h"
#include "esp_attr.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board.h"
#include "bt_audio.h"
#include "settings.h"

static const char *TAG = "bt";

#define CONNECT_TIMEOUT_MS 15000       ///< an attempt to connect is given up after this time
#define RETRY_MS           12000       ///< pause after an attempt that has failed or timed out
#define FIRST_TRY_MS       2000        ///< time between start-up and the first attempt to connect
#define SELECT_PAUSE_MS    1500        ///< time between the selection of a device and the attempt to connect, a running search ends in the meantime
#define MEDIA_RETRY_MS     1000        ///< interval between requests while the audio channel is not open
#define MEDIA_TIMEOUT_MS   5000        ///< an unanswered request for the audio channel is repeated after this time
#define STACK_TIMEOUT_MS   3000        ///< longest wait for the stack, for the start of the profile, for the disconnection and for the end of the profile
#define STACK_POLL_MS      20          ///< interval between two checks during that time
#define SCAN_MS            60000       ///< duration of the search
#define SCAN_NAMES_MS      62000       ///< time since the start of the search after which no more names are queried
#define PASS_UNITS         8           ///< duration of a pass of the search in units of INQUIRY_UNIT_MS. After this time, all frequencies have been covered twice
#define INQUIRY_UNIT_MS    1280        ///< unit for the duration of an inquiry
#define PASS_GRACE_MS      400         ///< time after a pass in which the stack may end it by itself. Afterwards it queries the name of every device that did not send one, for up to 5 s each and regardless of its kind
#define PASS_LOST_MS       3000        ///< a pass without a report of its end counts as ended after this additional time
#define PASS_RETRY_MS      1000        ///< shortest time between the starts of two passes, effective if the stack rejects one
#define NAME_TIMEOUT_MS    6000        ///< longest wait for the name of a device, the stack gives up after 5.1 s
#define RSSI_UNKNOWN       (-128)      ///< no signal strength available
#define POWER_STEP_DB      3           ///< difference between two transmit power levels
#define RETRY_PAUSE_MS     8000        ///< pause after a connection attempt has ended, during which the device can connect on its own
#define PEER_GRACE_MS      8000        ///< time the device gets to set up the audio connection after connecting on its own
#define HEAP_RESERVE       (12 * 1024) ///< free memory in bytes below which data_cb() delivers no audio data
#define TONE_PKT_SIZE      4112        ///< size in bytes the stack requests for the buffer of an audio packet
#define TONE_PKTS_MAX      3           ///< number of audio packets held at the same time above which data_cb() delivers no audio data
#define TONE_PKTS_SLOTS    8           ///< slots for the addresses of audio packets in use
#define STACK_LOG_TAG      "BT_APPL"   ///< tag the stack uses to log the audio path
#define AVRC_VOL_MAX       127         ///< highest volume in the value range of the device
#define AVRC_ROUNDING      4           ///< largest amount by which a device with 16 volume levels rounds up
#define AVRC_TL_COUNT      16          ///< number of labels the stack knows for commands to the device
#define VOL_ACK_TIMEOUT_MS 1000        ///< time for the confirmation of a volume that has been set
#define VOL_TRIES          3           ///< highest number of attempts per step if the confirmation does not arrive
#define CAPS_RETRY_MS      2000        ///< interval between queries while the device has not named its notifications
#define CAPS_TRIES         4           ///< highest number of these queries per connection

static bt_pcm_cb_t s_pcm;
static bt_key_cb_t s_keys;
static bt_vol_cb_t s_vol_cb;
static volatile bt_state_t s_state = BT_NO_DEVICE;
static uint8_t s_peer[6];
static char s_peer_name[BT_NAME_SIZE];
static bool s_have_peer;
static int64_t s_state_since; ///< ms
static int64_t s_next_try;    ///< ms

static volatile bool s_media_req; ///< start of the audio channel requested, changed in a callback and in bt_audio_poll()

static volatile bool s_a2d_running; ///< the A2DP profile runs, as reported by the stack

static volatile bool s_peer_dirty; ///< device or name changed in a callback, bt_audio_poll() stores both

static volatile uint32_t s_throttled; ///< cycles in which data_cb() delivered nothing because memory was low or too many audio packets were in use

// Record of the stack's audio packets: the heap hooks change it from any task and from interrupts
static portMUX_TYPE s_pkt_mux = portMUX_INITIALIZER_UNLOCKED;
static void *s_pkt[TONE_PKTS_SLOTS]; ///< addresses of the audio packets in use
static volatile uint8_t s_pkt_n;     ///< number of audio packets in use
static volatile uint8_t s_pkt_peak;  ///< highest number since start-up
static TaskHandle_t s_pkt_task;      ///< task of the stack that allocates the audio packets, known from the first call of data_cb()

static volatile bool s_link_up; ///< link to the selected device is up, no matter which side established it
static int64_t s_link_since;    ///< ms
static bool s_calling;          ///< an outgoing connection attempt is in progress, incoming connections are not accepted during that time

// Volume of the device: flags between the callbacks of the stack and the controller task
static volatile bool s_rc_up;       ///< control channel to the device is up
static volatile bool s_rc_new;      ///< control channel newly established, volume_service() starts its records afresh
static volatile bool s_caps_due;    ///< query for the notifications of the device is due
static volatile bool s_rn_due;      ///< registration for the next change notification is due
static volatile bool s_vol_cap;     ///< the device reports changes of its volume, which shows that its volume can be set over Bluetooth
static volatile bool s_vol_remote;  ///< the volume of the device is not above the requested one, or it was changed on the device itself. Only then does the audio leave the board at full level
static volatile bool s_vol_busy;    ///< a command is under way, the confirmation is pending
static volatile int s_vol_now = -1; ///< volume most recently reported by the device from 0 to AVRC_VOL_MAX, -1 unknown
static atomic_int s_vol_peer = -1;  ///< volume changed on the device that the controller has not fetched yet, -1 none

static portMUX_TYPE s_vol_mux = portMUX_INITIALIZER_UNLOCKED; ///< keeps requested, sent and reported volume consistent with s_vol_remote between the controller and the callbacks

// Volume of the device: only the controller task changes these values
static int s_step_want = -1;     ///< requested step, -1 none yet
static int s_step_sent = -1;     ///< step most recently sent to or adopted from the device, -1 none yet
static int64_t s_vol_busy_since; ///< ms
static int s_vol_tries;          ///< attempts for the requested step since the last confirmation
static int64_t s_caps_next;      ///< ms
static int s_caps_tries;
static uint8_t s_tl; ///< label of the most recently sent command

static portMUX_TYPE s_found_mux = portMUX_INITIALIZER_UNLOCKED; ///< protects the search results
static RTC_SLOW_ATTR bt_dev_t s_found[BT_SCAN_MAX];
static int s_nfound;

// Search: the controller task starts and ends the passes and queries, the callbacks of the stack only report their end
static volatile bool s_scanning;       ///< a search is running, from the first pass to the last one
static volatile bool s_pass_active;    ///< a pass has been started and the stack has not reported its end yet
static volatile bool s_name_active;    ///< the name of a device is being queried
static volatile int s_pass;            ///< number of the current pass, starting at 1
static volatile int s_answers;         ///< answers of all devices during the search
static volatile uint32_t s_scan_start; ///< start of the search in ms, for the log
static int64_t s_pass_start;           ///< ms
static int s_pass_ms;                  ///< intended duration of the current pass
static bool s_pass_cancelled;          ///< the end of the current pass has been requested
static int64_t s_name_start;           ///< ms
static uint8_t s_name_bda[6];          ///< device whose name is being queried
static uint8_t s_name_asked;           ///< devices whose name has been queried in this search, one bit per place in s_found
static bool s_scan_exclusive = true;   ///< no incoming connections during a search
static bool s_high_power = true;       ///< highest transmit power 9 dBm instead of 3 dBm
static bool s_connectable;             ///< the board accepts incoming connections at the moment
_Static_assert(BT_SCAN_MAX <= 8, "s_name_asked has one bit per search result");

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void set_state(bt_state_t st)
{
    if (st != s_state)
    {
        s_state = st;
        s_state_since = now_ms();
    }
}

bt_state_t bt_audio_state(void)
{
    return s_state;
}

uint32_t bt_audio_streaming_ms(void)
{
    if (s_state != BT_STREAMING)
        return 0;
    const int64_t ms = now_ms() - s_state_since;
    return ms > 0 ? (uint32_t)ms : 0;
}

const char *bt_audio_peer_name(void)
{
    return s_have_peer ? s_peer_name : "";
}

bool bt_audio_scanning(void)
{
    return s_scanning;
}

uint32_t bt_audio_throttled(void)
{
    return s_throttled;
}

int bt_audio_tone_pkts(int *peak)
{
    if (peak)
        *peak = s_pkt_peak;
    return s_pkt_n;
}

bool bt_audio_link_up(void)
{
    return s_link_up;
}

bool bt_audio_volume_remote(void)
{
    return s_vol_remote;
}

int bt_audio_volume_reported(void)
{
    return s_vol_now;
}

// ===================================================================
// Counting the audio packets of the stack
// ===================================================================

#ifndef CONFIG_HEAP_USE_HOOKS
#error "Die Zählung der Tonpakete braucht CONFIG_HEAP_USE_HOOKS. Nach einer Änderung an sdkconfig.defaults die Datei sdkconfig löschen."
#endif

// The IDF calls this function after every successful memory allocation. Only blocks of the size of an audio packet that are requested by the task of the audio path are counted.
void esp_heap_trace_alloc_hook(void *ptr, size_t size, uint32_t caps)
{
    (void)caps;
    // In an interrupt xTaskGetCurrentTaskHandle() returns the interrupted task, whose allocations these are not
    if (size != TONE_PKT_SIZE || !s_pkt_task || xPortInIsrContext() || xTaskGetCurrentTaskHandle() != s_pkt_task)
        return;
    portENTER_CRITICAL_SAFE(&s_pkt_mux);
    if (s_pkt_n < TONE_PKTS_SLOTS)
    {
        s_pkt[s_pkt_n] = ptr;
        s_pkt_n = s_pkt_n + 1;
        if (s_pkt_n > s_pkt_peak)
        {
            s_pkt_peak = s_pkt_n;
        }
    }
    portEXIT_CRITICAL_SAFE(&s_pkt_mux);
}

// The IDF calls this function after every release, the size of the block can no longer be queried then. An audio packet is therefore recognised by its address.
void esp_heap_trace_free_hook(void *ptr)
{
    if (s_pkt_n == 0)
        return;
    portENTER_CRITICAL_SAFE(&s_pkt_mux);
    for (int i = 0; i < s_pkt_n; i++)
    {
        if (s_pkt[i] == ptr)
        {
            s_pkt_n = s_pkt_n - 1;
            s_pkt[i] = s_pkt[s_pkt_n];
            break;
        }
    }
    portEXIT_CRITICAL_SAFE(&s_pkt_mux);
}

// ===================================================================
// PCM to the stack
// ===================================================================

static int32_t data_cb(uint8_t *data, int32_t len)
{
    if (!data || len <= 0)
        return 0;
    s_pkt_task = xTaskGetCurrentTaskHandle();
    // Without audio data, the stack creates no packet in this cycle and immediately returns the 4112 byte buffer allocated for it. Otherwise its queue grows to as many as 27 packets when the Bluetooth link is congested, more than fits into memory. The stack allocates the buffer before it asks for audio data here, s_pkt_n already includes it. Checking the free memory alone does not limit the packets: the check passes as soon as another part of the firmware briefly returns memory, and in a congestion the packet then stays queued.
    if (s_pkt_n > TONE_PKTS_MAX || heap_caps_get_free_size(MALLOC_CAP_DEFAULT) < HEAP_RESERVE)
    {
        s_throttled++;
        return 0;
    }
    size_t n = s_pcm ? s_pcm(data, (size_t)len) : 0;
    if (n < (size_t)len)
        memset(data + n, 0, (size_t)len - n);
    return len;
}

// ===================================================================
// A2DP
// ===================================================================

// Disconnects a device and deletes its pairing. Both only place a request with the stack and return immediately.
static void drop_device(uint8_t bda[6])
{
    esp_a2d_source_disconnect(bda);
    esp_bt_gap_remove_bond_device(bda);
}

static void a2d_cb(esp_a2d_cb_event_t event, esp_a2d_cb_param_t *p)
{
    switch (event)
    {
    case ESP_A2D_CONNECTION_STATE_EVT:
        if (p->conn_stat.state == ESP_A2D_CONNECTION_STATE_CONNECTED)
        {
            if (!s_have_peer)
            {
                // The stack ignores a disconnect while a connection is being set up, so the device just deleted can still arrive here
                ESP_LOGI(TAG, "Kein Gerät gewählt, Verbindung wird abgewiesen");
                drop_device(p->conn_stat.remote_bda);
                break;
            }
            ESP_LOGI(TAG, "A2DP verbunden");
            if (memcmp(s_peer, p->conn_stat.remote_bda, 6) != 0)
            {
                // Another device has connected on its own - adopt it
                memcpy(s_peer, p->conn_stat.remote_bda, 6);
                // Placeholder until the device answers with its name in ESP_BT_GAP_READ_REMOTE_NAME_EVT
                snprintf(s_peer_name, sizeof s_peer_name, "Gerät %02X%02X", s_peer[4], s_peer[5]);
                s_peer_dirty = true;
                esp_bt_gap_read_remote_name(s_peer);
            }
            if (!s_link_up)
            {
                s_link_since = now_ms();
                s_link_up = true;
            }
            s_media_req = false;
            set_state(BT_CONNECTED);
            esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);
        }
        else if (p->conn_stat.state == ESP_A2D_CONNECTION_STATE_DISCONNECTED)
        {
            ESP_LOGI(TAG, "A2DP getrennt");
            if (s_state == BT_CONNECTING && s_link_up)
                ESP_LOGW(TAG, "Verbindungsaufbau gescheitert, obwohl die Funkverbindung zum Gerät besteht");
            s_media_req = false;
            set_state(s_have_peer ? BT_DISCONNECTED : BT_NO_DEVICE);
            s_next_try = now_ms() + RETRY_PAUSE_MS;
        }
        break;
    case ESP_A2D_MEDIA_CTRL_ACK_EVT:
        if (p->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY)
        {
            if (p->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS)
            {
                // If the order could not be placed, bt_audio_poll() tries again
                s_media_req = esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_START) == ESP_OK;
            }
        }
        else if (p->media_ctrl_stat.cmd == ESP_A2D_MEDIA_CTRL_START)
        {
            if (p->media_ctrl_stat.status == ESP_A2D_MEDIA_CTRL_ACK_SUCCESS)
            {
                ESP_LOGI(TAG, "Tonkanal offen");
                if (s_state == BT_CONNECTED)
                    set_state(BT_STREAMING);
            }
            else
            {
                s_media_req = false; // bt_audio_poll() tries again
            }
        }
        break;
    case ESP_A2D_AUDIO_STATE_EVT:
        if (p->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED)
        {
            if (s_state == BT_CONNECTED)
            {
                set_state(BT_STREAMING);
            }
        }
        else if (s_state == BT_STREAMING)
        {
            // The remote side has paused: restart while connected
            set_state(BT_CONNECTED);
            s_media_req = false;
        }
        break;
    case ESP_A2D_PROF_STATE_EVT:
        if (p->a2d_prof_stat.init_state == ESP_A2D_INIT_SUCCESS)
            s_a2d_running = true;
        else if (p->a2d_prof_stat.init_state == ESP_A2D_DEINIT_SUCCESS)
            s_a2d_running = false;
        break;
    default:
        break;
    }
}

// ===================================================================
// AVRCP: keys on the speaker
// ===================================================================

static void avrc_tg_cb(esp_avrc_tg_cb_event_t event, esp_avrc_tg_cb_param_t *p)
{
    if (event != ESP_AVRC_TG_PASSTHROUGH_CMD_EVT || !s_keys)
        return;
    if (p->psth_cmd.key_state != ESP_AVRC_PT_CMD_STATE_PRESSED)
        return;
    switch (p->psth_cmd.key_code)
    {
    case ESP_AVRC_PT_CMD_PLAY: s_keys(BT_KEY_PLAY); break;
    case ESP_AVRC_PT_CMD_PAUSE: s_keys(BT_KEY_PAUSE); break;
    case ESP_AVRC_PT_CMD_STOP: s_keys(BT_KEY_STOP); break;
    case ESP_AVRC_PT_CMD_FORWARD: s_keys(BT_KEY_NEXT); break;
    case ESP_AVRC_PT_CMD_BACKWARD: s_keys(BT_KEY_PREV); break;
    default: break;
    }
}

// ===================================================================
// AVRCP: volume of the device
// ===================================================================

static int step_to_avrc(int step)
{
    return (step * AVRC_VOL_MAX + VOLUME_MAX / 2) / VOLUME_MAX;
}

// Step 0 stands for silence. It therefore only results from volume 0, any other volume gives at least step 1.
static int avrc_to_step(int vol)
{
    if (vol <= 0)
        return 0;
    int step = (vol * VOLUME_MAX + AVRC_VOL_MAX / 2) / AVRC_VOL_MAX;
    return step < 1 ? 1 : step;
}

static uint8_t next_tl(void)
{
    s_tl = (uint8_t)((s_tl + 1) % AVRC_TL_COUNT);
    return s_tl;
}

// Returns whether a volume of the device is at most the one of a step, apart from the rounding of the device. Step 0 is silence and allows no rounding.
static bool volume_allowed(int vol, int step)
{
    return vol <= step_to_avrc(step) + (step > 0 ? AVRC_ROUNDING : 0);
}

// Sends the pending volume commands to the device. Runs in the controller task, the callbacks of the stack only set flags.
static void volume_service(void)
{
    if (!s_rc_up)
        return;
    int64_t now = now_ms();
    if (s_rc_new)
    {
        s_rc_new = false;
        s_step_sent = -1;
        s_vol_tries = 0;
        s_caps_tries = 0;
        s_caps_next = now + CAPS_RETRY_MS;
    }
    if (!s_vol_cap)
    {
        // The query is sent as soon as the stack reports the capabilities of the device, before that the stack discards it silently. If that report or the answer does not arrive, the query is repeated.
        if (s_caps_due || (s_caps_tries < CAPS_TRIES && now >= s_caps_next))
        {
            s_caps_due = false;
            s_caps_tries++;
            s_caps_next = now + CAPS_RETRY_MS;
            esp_avrc_ct_send_get_rn_capabilities_cmd(next_tl());
        }
        return;
    }
    if (s_rn_due)
    {
        s_rn_due = false;
        esp_avrc_ct_send_register_notification_cmd(next_tl(), ESP_AVRC_RN_VOLUME_CHANGE, 0);
    }
    if (s_vol_busy)
    {
        if (now - s_vol_busy_since < VOL_ACK_TIMEOUT_MS)
            return;
        ESP_LOGW(TAG, "Gerät hat die Lautstärke nicht bestätigt (Stufe %d)", s_step_sent);
        s_vol_busy = false;
        if (s_vol_tries < VOL_TRIES)
        {
            s_step_sent = -1;
        }
        else if (s_vol_remote)
        {
            // The device no longer follows: until the next confirmation the source attenuates the audio itself
            s_vol_remote = false;
            if (s_vol_cb)
            {
                s_vol_cb();
            }
        }
    }
    if (s_step_want < 0 || s_step_want == s_step_sent)
    {
        s_vol_tries = 0;
        return;
    }
    s_step_sent = s_step_want;
    s_vol_tries++;
    s_vol_busy_since = now;
    s_vol_busy = true;
    // A rejected command counts as a missing confirmation and is repeated after the same time
    esp_err_t e = esp_avrc_ct_send_set_absolute_volume_cmd(next_tl(), (uint8_t)step_to_avrc(s_step_sent));
    if (e != ESP_OK)
        ESP_LOGW(TAG, "Kommando zur Lautstärke nicht abgeschickt: %s", esp_err_to_name(e));
}

static void avrc_ct_cb(esp_avrc_ct_cb_event_t event, esp_avrc_ct_cb_param_t *p)
{
    switch (event)
    {
    case ESP_AVRC_CT_CONNECTION_STATE_EVT:
        ESP_LOGI(TAG, "Steuerkanal zum Gerät %s", p->conn_stat.connected ? "steht" : "beendet");
        s_vol_cap = false;
        s_vol_remote = false;
        s_vol_busy = false;
        s_rn_due = false;
        s_vol_now = -1;
        atomic_store(&s_vol_peer, -1);
        s_caps_due = false;
        s_rc_new = p->conn_stat.connected;
        s_rc_up = p->conn_stat.connected;
        break;
    case ESP_AVRC_CT_REMOTE_FEATURES_EVT:
        ESP_LOGI(TAG, "Fähigkeiten des Geräts: 0x%lx, als Ziel von Kommandos 0x%x",
                 (unsigned long)p->rmt_feats.feat_mask, (unsigned)p->rmt_feats.tg_feat_flag);
        s_caps_due = true;
        break;
    case ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT:
    {
        bool cap = esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST, &p->get_rn_caps_rsp.evt_set,
                                                      ESP_AVRC_RN_VOLUME_CHANGE);
        ESP_LOGI(TAG, "Gerät nennt %d Meldungen, Lautstärke über Bluetooth: %s", (int)p->get_rn_caps_rsp.cap_count,
                 cap ? "ja" : "nein");
        if (cap && !s_vol_cap)
        {
            s_rn_due = true;
            s_vol_cap = true;
        }
        break;
    }
    case ESP_AVRC_CT_SET_ABSOLUTE_VOLUME_RSP_EVT:
    {
        const int vol = p->set_volume_rsp.volume & AVRC_VOL_MAX;
        portENTER_CRITICAL(&s_vol_mux);
        const int want = s_step_want;
        const bool before = s_vol_remote, allowed = volume_allowed(vol, want);
        s_vol_remote = allowed;
        s_vol_now = vol;
        // A confirmation above the volume sent counts as missing, the command is repeated after VOL_ACK_TIMEOUT_MS. If a lower volume has been requested since, its command follows right away.
        if (volume_allowed(vol, s_step_sent))
            s_vol_busy = false;
        portEXIT_CRITICAL(&s_vol_mux);
        if (!allowed)
            ESP_LOGW(TAG, "Gerät bestätigt Lautstärke %d statt höchstens %d von %d, das Board dämpft selbst", vol, step_to_avrc(want), AVRC_VOL_MAX);
        else if (!before)
            ESP_LOGI(TAG, "Gerät stellt die Lautstärke, bestätigt %d von %d", vol, AVRC_VOL_MAX);
        break;
    }
    case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
    {
        if (p->change_ntf.event_id != ESP_AVRC_RN_VOLUME_CHANGE)
            return;
        int vol = p->change_ntf.event_parameter.volume & AVRC_VOL_MAX;
        // The registration is valid for exactly one notification
        s_rn_due = true;
        // A notification with the previously confirmed value or during a pending command stems from bt_audio_set_volume(). Treated as a change made on the device, it would overwrite the selected step with the rounded value of the device. While the board attenuates the audio itself, a change on the device is not adopted: the attenuation would follow it, and turning the device down from a high volume could make the audio louder.
        portENTER_CRITICAL(&s_vol_mux);
        if (s_vol_remote && !s_vol_busy && vol != s_vol_now)
            atomic_store(&s_vol_peer, vol);
        s_vol_now = vol;
        portEXIT_CRITICAL(&s_vol_mux);
        break;
    }
    default:
        return;
    }
    if (s_vol_cb)
        s_vol_cb();
}

// ===================================================================
// GAP: search and pairing
// ===================================================================

// Copies a name of up to len bytes. A name that is too long is cut off in front of a character.
static void copy_name(char dst[BT_NAME_SIZE], const void *src, size_t len)
{
    const char *const s = src;
    size_t n = strnlen(s, len);
    if (n >= BT_NAME_SIZE)
    {
        n = BT_NAME_SIZE - 1;
        while (n > 0 && (s[n] & 0xC0) == 0x80)
            n--;
    }
    memcpy(dst, s, n);
    dst[n] = 0;
}

// Updates a search result. A device that is not in the list yet is only added if add is set.
static void store_found(const uint8_t *bda, const char *name, int rssi, bool add)
{
    char text[BT_NAME_SIZE];
    copy_name(text, name, strlen(name));
    portENTER_CRITICAL(&s_found_mux);
    int i;
    for (i = 0; i < s_nfound; i++)
    {
        if (memcmp(s_found[i].bda, bda, 6) == 0)
        {
            break;
        }
    }
    if (add && i == s_nfound && s_nfound < BT_SCAN_MAX)
    {
        memset(&s_found[i], 0, sizeof s_found[i]);
        memcpy(s_found[i].bda, bda, 6);
        s_nfound++;
    }
    if (i < s_nfound)
    {
        if (text[0])
            memcpy(s_found[i].name, text, sizeof text);
        if (rssi > RSSI_UNKNOWN)
            s_found[i].rssi = (int8_t)rssi;
    }
    portEXIT_CRITICAL(&s_found_mux);
}

// Queries the name of the next device that did not send one, once per device and search. Returns false if there is none left.
static bool request_next_name(void)
{
    bool found = false;
    portENTER_CRITICAL(&s_found_mux);
    for (int i = 0; i < s_nfound && !found; i++)
    {
        if (!s_found[i].name[0] && !(s_name_asked & 1 << i))
        {
            s_name_asked |= (uint8_t)(1 << i);
            memcpy(s_name_bda, s_found[i].bda, 6);
            found = true;
        }
    }
    portEXIT_CRITICAL(&s_found_mux);
    if (!found)
        return false;
    s_name_start = now_ms();
    s_name_active = true;
    if (esp_bt_gap_read_remote_name(s_name_bda) != ESP_OK)
        s_name_active = false;
    return true;
}

static bool pass_running(int64_t now)
{
    return s_pass_active && now - s_pass_start < s_pass_ms + PASS_GRACE_MS + PASS_LOST_MS;
}

static bool name_running(int64_t now)
{
    return s_name_active && now - s_name_start < NAME_TIMEOUT_MS;
}

// Accepts incoming connections if a device is selected, except during an outgoing call, with which they would collide, and during a search. Runs in the controller task.
static void update_connectable(void)
{
    const bool on = s_have_peer && !s_calling && !(s_scanning && s_scan_exclusive);
    if (on != s_connectable && esp_bt_gap_set_scan_mode(on ? ESP_BT_CONNECTABLE : ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE) == ESP_OK)
        s_connectable = on;
}

static void end_scan(const char *reason)
{
    const int ms = (int)((uint32_t)now_ms() - s_scan_start);
    s_scanning = false;
    update_connectable();
    ESP_LOGI(TAG, "Suche %s nach %d,%d s: %d Durchläufe, %d Antworten, %d Audio-Geräte", reason, ms / 1000, ms % 1000 / 100, s_pass, s_answers, s_nfound);
}

// Continues a running search: ends the current pass, then queries missing names, then starts the next pass.
static void scan_service(void)
{
    const int64_t now = now_ms();
    if (!s_scanning)
        return;
    if (pass_running(now))
    {
        if (!s_pass_cancelled && now - s_pass_start >= s_pass_ms + PASS_GRACE_MS)
        {
            s_pass_cancelled = true;
            esp_bt_gap_cancel_discovery();
        }
        return;
    }
    if (name_running(now))
        return;
    const int elapsed = (int)((uint32_t)now - s_scan_start);
    if (elapsed < SCAN_NAMES_MS && request_next_name())
        return;
    const int left = (SCAN_MS - elapsed) / INQUIRY_UNIT_MS, units = left < PASS_UNITS ? left : PASS_UNITS;
    if (units < 1)
    {
        end_scan("beendet");
        return;
    }
    if (now - s_pass_start < PASS_RETRY_MS)
        return;
    s_pass = s_pass + 1;
    s_pass_start = now;
    s_pass_ms = units * INQUIRY_UNIT_MS;
    s_pass_cancelled = false;
    s_pass_active = true;
    if (esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, (uint8_t)units, 0) != ESP_OK)
    {
        s_pass_active = false;
        end_scan("abgelehnt");
    }
}

static void gap_cb(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *p)
{
    switch (event)
    {
    case ESP_BT_GAP_DISC_RES_EVT:
    {
        uint32_t cod = 0;
        bool has_cod = false;
        int rssi = RSSI_UNKNOWN;
        char name[BT_NAME_SIZE] = "";
        for (int i = 0; i < p->disc_res.num_prop; i++)
        {
            esp_bt_gap_dev_prop_t *pr = p->disc_res.prop + i;
            if (pr->type == ESP_BT_GAP_DEV_PROP_COD)
            {
                cod = *(uint32_t *)pr->val;
                has_cod = true;
            }
            else if (pr->type == ESP_BT_GAP_DEV_PROP_RSSI)
            {
                rssi = *(int8_t *)pr->val;
            }
            else if (pr->type == ESP_BT_GAP_DEV_PROP_BDNAME)
            {
                copy_name(name, pr->val, (size_t)pr->len);
            }
            else if (pr->type == ESP_BT_GAP_DEV_PROP_EIR && !name[0])
            {
                uint8_t len = 0;
                uint8_t *d = esp_bt_gap_resolve_eir_data(pr->val, ESP_BT_EIR_TYPE_CMPL_LOCAL_NAME, &len);
                if (!d)
                    d = esp_bt_gap_resolve_eir_data(pr->val, ESP_BT_EIR_TYPE_SHORT_LOCAL_NAME, &len);
                if (d)
                    copy_name(name, d, len);
            }
        }
        if (!has_cod)
        {
            // Answer to a query for the name that the stack makes on its own after a pass
            store_found(p->disc_res.bda, name, RSSI_UNKNOWN, false);
            break;
        }
        // Audio devices only, such as speakers and headphones
        bool audio = esp_bt_gap_is_valid_cod(cod) &&
                     ((esp_bt_gap_get_cod_srvc(cod) & (ESP_BT_COD_SRVC_RENDERING | ESP_BT_COD_SRVC_AUDIO)) ||
                      esp_bt_gap_get_cod_major_dev(cod) == ESP_BT_COD_MAJOR_DEV_AV);
        const int ms = (int)((uint32_t)now_ms() - s_scan_start);
        s_answers = s_answers + 1;
        ESP_LOGI(TAG, "gefunden nach %d,%d s in Durchlauf %d: %02x:%02x:%02x:%02x:%02x:%02x cod=0x%06lx rssi=%d '%s'%s", ms / 1000, ms % 1000 / 100, s_pass,
                 p->disc_res.bda[0], p->disc_res.bda[1], p->disc_res.bda[2], p->disc_res.bda[3],
                 p->disc_res.bda[4], p->disc_res.bda[5], (unsigned long)cod, rssi, name,
                 audio ? "" : " (kein Audio-Gerät)");
        if (audio)
            store_found(p->disc_res.bda, name, rssi, true);
        break;
    }
    case ESP_BT_GAP_DISC_STATE_CHANGED_EVT:
        if (p->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED)
            s_pass_active = false;
        break;
    case ESP_BT_GAP_READ_REMOTE_NAME_EVT:
        if (p->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS)
        {
            store_found(p->read_rmt_name.bda, (const char *)p->read_rmt_name.rmt_name, RSSI_UNKNOWN, false);
            if (s_have_peer && memcmp(p->read_rmt_name.bda, s_peer, 6) == 0 &&
                p->read_rmt_name.rmt_name[0])
            {
                copy_name(s_peer_name, p->read_rmt_name.rmt_name, sizeof p->read_rmt_name.rmt_name);
                s_peer_dirty = true;
            }
        }
        if (memcmp(p->read_rmt_name.bda, s_name_bda, 6) == 0)
            s_name_active = false;
        break;
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (p->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS)
        {
            ESP_LOGI(TAG, "gekoppelt mit '%s'", p->auth_cmpl.device_name);
            if (s_have_peer && memcmp(p->auth_cmpl.bda, s_peer, 6) == 0 && p->auth_cmpl.device_name[0] &&
                strcmp(s_peer_name, (const char *)p->auth_cmpl.device_name) != 0)
            {
                copy_name(s_peer_name, p->auth_cmpl.device_name, sizeof p->auth_cmpl.device_name);
                s_peer_dirty = true;
            }
        }
        else
        {
            ESP_LOGW(TAG, "Kopplung fehlgeschlagen (%d)", p->auth_cmpl.stat);
        }
        break;
    case ESP_BT_GAP_PIN_REQ_EVT:
    {
        // Devices without "Secure Simple Pairing" expect the usual PIN 0000
        esp_bt_pin_code_t pin = { '0', '0', '0', '0' };
        esp_bt_gap_pin_reply(p->pin_req.bda, true, 4, pin);
        break;
    }
    case ESP_BT_GAP_CFM_REQ_EVT:
        esp_bt_gap_ssp_confirm_reply(p->cfm_req.bda, true);
        break;
    case ESP_BT_GAP_ACL_CONN_CMPL_STAT_EVT:
        if (p->acl_conn_cmpl_stat.stat == ESP_BT_STATUS_SUCCESS && s_have_peer &&
            memcmp(p->acl_conn_cmpl_stat.bda, s_peer, 6) == 0)
        {
            ESP_LOGI(TAG, "Funkverbindung zum Gerät steht");
            s_link_since = now_ms();
            s_link_up = true;
        }
        break;
    case ESP_BT_GAP_ACL_DISCONN_CMPL_STAT_EVT:
        if (s_have_peer && memcmp(p->acl_disconn_cmpl_stat.bda, s_peer, 6) == 0)
        {
            ESP_LOGI(TAG, "Funkverbindung zum Gerät beendet (Grund 0x%x)", (unsigned)p->acl_disconn_cmpl_stat.reason);
            s_link_up = false;
        }
        break;
    default:
        break;
    }
}

// ===================================================================
// Operation
// ===================================================================

static int power_dbm(esp_power_level_t level)
{
    return ((int)level - (int)ESP_PWR_LVL_N0) * POWER_STEP_DB;
}

// Only possible while the controller is running, start_stack() catches up on it.
static void apply_power(void)
{
    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED)
        esp_bredr_tx_power_set(ESP_PWR_LVL_N0, s_high_power ? ESP_PWR_LVL_P9 : ESP_PWR_LVL_P3);
}

void bt_audio_scan_start(void)
{
    if (s_scanning)
        return;
    portENTER_CRITICAL(&s_found_mux);
    s_nfound = 0;
    portEXIT_CRITICAL(&s_found_mux);
    s_name_asked = 0;
    s_pass = 0;
    s_answers = 0;
    s_scan_start = (uint32_t)now_ms();
    s_scanning = true;
    update_connectable();
    esp_power_level_t low = ESP_PWR_LVL_N12, high = ESP_PWR_LVL_N12;
    esp_bredr_tx_power_get(&low, &high);
    ESP_LOGI(TAG, "Suche beginnt, eingehende Verbindungen %s, Sendeleistung %d bis %d dBm", s_connectable ? "erlaubt" : "gesperrt", power_dbm(low), power_dbm(high));
    scan_service();
}

void bt_audio_scan_stop(void)
{
    if (!s_scanning)
        return;
    if (pass_running(now_ms()) && !s_pass_cancelled)
    {
        s_pass_cancelled = true;
        esp_bt_gap_cancel_discovery();
    }
    end_scan("abgebrochen");
}

void bt_audio_scan_exclusive(bool on)
{
    s_scan_exclusive = on;
}

void bt_audio_high_power(bool high)
{
    s_high_power = high;
    apply_power();
}

int bt_audio_scan_results(bt_dev_t *out, int max)
{
    portENTER_CRITICAL(&s_found_mux);
    int n = s_nfound < max ? s_nfound : max;
    memcpy(out, s_found, (size_t)n * sizeof(bt_dev_t));
    portEXIT_CRITICAL(&s_found_mux);
    for (int i = 0; i < n; i++)
    {
        if (!out[i].name[0])
        {
            snprintf(out[i].name, sizeof out[i].name, "%02X:%02X:%02X:%02X:%02X:%02X", out[i].bda[0],
                     out[i].bda[1], out[i].bda[2], out[i].bda[3], out[i].bda[4], out[i].bda[5]);
        }
    }
    return n;
}

void bt_audio_select(const bt_dev_t *dev)
{
    bt_audio_scan_stop();
    if (s_have_peer && s_state >= BT_CONNECTING && memcmp(s_peer, dev->bda, 6) != 0)
        esp_a2d_source_disconnect(s_peer);
    if (!s_have_peer || memcmp(s_peer, dev->bda, 6) != 0)
        s_link_up = false;
    memcpy(s_peer, dev->bda, 6);
    snprintf(s_peer_name, sizeof s_peer_name, "%s", dev->name);
    s_have_peer = true;
    settings_set_bt_peer(s_peer, s_peer_name);
    ESP_LOGI(TAG, "Gerät gewählt: %s", s_peer_name);
    if (s_state < BT_CONNECTING)
        set_state(BT_DISCONNECTED);
    s_next_try = now_ms() + SELECT_PAUSE_MS;
}

void bt_audio_forget(void)
{
    const bool had_peer = s_have_peer;
    s_have_peer = false;
    // Must come before the disconnect, otherwise the device can call back at once
    update_connectable();
    if (had_peer)
        drop_device(s_peer);
    s_link_up = false;
    s_peer_name[0] = 0;
    settings_clear_bt_peer();
    set_state(BT_NO_DEVICE);
}

void bt_audio_set_volume(int step)
{
    if (step != s_step_want)
        s_vol_tries = 0;
    portENTER_CRITICAL(&s_vol_mux);
    s_step_want = step;
    // Until the device has confirmed a lower volume, it plays at the previous one or at the one just sent. A change made on the device that is still to be fetched is no reason to attenuate, bt_audio_volume_take() adopts it as the requested volume.
    const bool above = !volume_allowed(s_vol_now, step) && atomic_load(&s_vol_peer) < 0;
    if (above || (s_vol_busy && !volume_allowed(step_to_avrc(s_step_sent), step)))
        s_vol_remote = false;
    portEXIT_CRITICAL(&s_vol_mux);
    volume_service();
}

int bt_audio_volume_take(void)
{
    portENTER_CRITICAL(&s_vol_mux);
    const int vol = atomic_exchange(&s_vol_peer, -1);
    if (vol >= 0)
        s_step_want = s_step_sent = avrc_to_step(vol);
    portEXIT_CRITICAL(&s_vol_mux);
    return vol < 0 ? -1 : s_step_sent;
}

void bt_audio_poll(void)
{
    int64_t now = now_ms();
    volume_service();
    scan_service();
    if (s_peer_dirty)
    {
        // Clear before storing, a change during the write sets the flag again
        s_peer_dirty = false;
        if (s_have_peer)
        {
            settings_set_bt_peer(s_peer, s_peer_name);
        }
    }
    if (s_state != BT_CONNECTING)
        s_calling = false;
    update_connectable();
    switch (s_state)
    {
    case BT_DISCONNECTED:
    {
        // If the device connects on its own, it also sets up the audio connection. The outgoing attempt is held back for that long.
        bool peer_busy = s_link_up && now - s_link_since < PEER_GRACE_MS;
        if (s_have_peer && !s_scanning && !pass_running(now) && !name_running(now) && now >= s_next_try && !peer_busy)
        {
            ESP_LOGI(TAG, "verbinde mit '%s' ...%s", s_peer_name, s_link_up ? " (Funkverbindung besteht)" : "");
            set_state(BT_CONNECTING);
            if (!s_link_up)
            {
                s_calling = true;
                update_connectable();
            }
            if (esp_a2d_source_connect(s_peer) != ESP_OK)
            {
                set_state(BT_DISCONNECTED);
                s_next_try = now + RETRY_MS;
            }
        }
        break;
    }
    case BT_CONNECTING:
        if (now - s_state_since > CONNECT_TIMEOUT_MS)
        {
            set_state(BT_DISCONNECTED);
            s_next_try = now + RETRY_MS;
        }
        break;
    case BT_CONNECTED:
        // Audio channel not open yet: ask again
        if (!s_media_req && now - s_state_since > MEDIA_RETRY_MS)
        {
            esp_a2d_media_ctrl(ESP_A2D_MEDIA_CTRL_CHECK_SRC_RDY);
            s_state_since = now;
        }
        else if (s_media_req && now - s_state_since > MEDIA_TIMEOUT_MS)
        {
            s_media_req = false;
            s_state_since = now;
        }
        break;
    default:
        break;
    }
}

static bool link_closed(void)
{
    return s_state < BT_CONNECTING;
}

static bool profile_running(void)
{
    return s_a2d_running;
}

static bool profile_ended(void)
{
    return !s_a2d_running;
}

// Waits for the stack and returns whether the condition was met in time. The text says what is still missing otherwise.
static bool wait_until(bool (*done)(void), const char *missing)
{
    const int64_t end = now_ms() + STACK_TIMEOUT_MS;
    while (!done() && now_ms() < end)
        vTaskDelay(pdMS_TO_TICKS(STACK_POLL_MS));
    if (done())
        return true;
    ESP_LOGW(TAG, "%s, %d ms gewartet", missing, STACK_TIMEOUT_MS);
    return false;
}

// Stops everything that is running. Steps that were never started only report an error.
static void stop_stack(void)
{
    esp_bluedroid_disable();
    esp_bluedroid_deinit();
    esp_bt_controller_disable();
    esp_bt_controller_deinit();
}

// Starts the Bluetooth controller and the stack on top of it. After an error, everything started so far is stopped again.
static bool start_stack(void)
{
    static bool ble_released;
    if (!ble_released)
    {
        // Classic only: the BLE memory of the Bluetooth controller goes back to the heap for good
        esp_bt_controller_mem_release(ESP_BT_MODE_BLE);
        ble_released = true;
    }
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_bluedroid_config_t bcfg = BT_BLUEDROID_INIT_CONFIG_DEFAULT();
    esp_err_t e = esp_bt_controller_init(&cfg);
    if (e == ESP_OK)
        e = esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT);
    apply_power();
    if (e == ESP_OK)
        e = esp_bluedroid_init_with_cfg(&bcfg);
    if (e == ESP_OK)
        e = esp_bluedroid_enable();
    if (e == ESP_OK)
        return true;
    ESP_LOGE(TAG, "Bluetooth startet nicht: %s", esp_err_to_name(e));
    stop_stack();
    return false;
}

bool bt_audio_init(bt_pcm_cb_t pcm, bt_key_cb_t keys, bt_vol_cb_t vol)
{
    s_pcm = pcm;
    s_keys = keys;
    s_vol_cb = vol;
    s_throttled = 0;
    s_pkt_peak = 0;
    if (!start_stack())
        return false;
    s_have_peer = settings_bt_peer(s_peer, s_peer_name, sizeof s_peer_name);
    // The stack reports every cycle without audio data with two warnings. The output runs in the Bluetooth task and holds it up for several milliseconds per cycle.
    esp_log_level_set(STACK_LOG_TAG, ESP_LOG_ERROR);

    // Pairing without confirmation, the board presents itself as a device without input and output
    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_NONE;
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &iocap, sizeof iocap);
    esp_bt_pin_code_t pin = { 0 };
    esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_VARIABLE, 0, pin);

    esp_bt_gap_set_device_name(APP_NAME);
    esp_err_t e = esp_bt_gap_register_callback(gap_cb);

    // Initialise AVRCP before A2DP (required by the stack)
    if (e == ESP_OK)
        e = esp_avrc_ct_init();
    if (e == ESP_OK)
        e = esp_avrc_ct_register_callback(avrc_ct_cb);
    if (e == ESP_OK)
        e = esp_avrc_tg_init();
    if (e == ESP_OK)
        e = esp_avrc_tg_register_callback(avrc_tg_cb);
    esp_avrc_psth_bit_mask_t keyset = { 0 };
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &keyset, ESP_AVRC_PT_CMD_PLAY);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &keyset, ESP_AVRC_PT_CMD_PAUSE);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &keyset, ESP_AVRC_PT_CMD_STOP);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &keyset, ESP_AVRC_PT_CMD_FORWARD);
    esp_avrc_psth_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &keyset, ESP_AVRC_PT_CMD_BACKWARD);
    if (e == ESP_OK)
        e = esp_avrc_tg_set_psth_cmd_filter(ESP_AVRC_PSTH_FILTER_SUPPORTED_CMD, &keyset);

    s_a2d_running = false;
    if (e == ESP_OK)
        e = esp_a2d_register_callback(a2d_cb);
    if (e == ESP_OK)
        e = esp_a2d_source_init();
    // Up to here, the start is only queued. If the stack then lacks memory for the profile, it reports nothing. bt_audio_deinit() must know whether the profile runs, so nothing else may fail before that.
    if (e == ESP_OK && !wait_until(profile_running, "A2DP nicht gestartet"))
        e = ESP_ERR_TIMEOUT;
    if (e == ESP_OK)
        e = esp_a2d_source_register_data_callback(data_cb);
    if (e != ESP_OK)
    {
        ESP_LOGE(TAG, "Bluetooth-Profile starten nicht: %s", esp_err_to_name(e));
        bt_audio_deinit();
        return false;
    }

    // With a stored device connectable, because a speaker may connect on its own when switched on, but never discoverable
    update_connectable();

    set_state(s_have_peer ? BT_DISCONNECTED : BT_NO_DEVICE);
    s_next_try = now_ms() + FIRST_TRY_MS;
    const uint8_t *a = esp_bt_dev_get_address();
    ESP_LOGI(TAG, "Bluetooth bereit, eigene Adresse %02x:%02x:%02x:%02x:%02x:%02x, Gerät: %s",
             a[0], a[1], a[2], a[3], a[4], a[5], s_have_peer ? s_peer_name : "(keins)");
    return true;
}

void bt_audio_deinit(void)
{
    if (s_pass_active)
        esp_bt_gap_cancel_discovery();
    if (s_state >= BT_CONNECTING)
        esp_a2d_source_disconnect(s_peer);
    wait_until(link_closed, "Verbindung nicht getrennt");
    // AVRCP must end before A2DP, and the profile must have ended completely before the stack stops
    esp_avrc_tg_deinit();
    esp_avrc_ct_deinit();
    // For a profile that never started, the stack would follow a null pointer
    if (s_a2d_running && esp_a2d_source_deinit() == ESP_OK)
        wait_until(profile_ended, "A2DP nicht beendet");
    stop_stack();

    s_scanning = false;
    s_pass_active = false;
    s_name_active = false;
    s_connectable = false;
    s_calling = false;
    s_link_up = false;
    s_rc_up = false;
    s_vol_remote = false;
    s_vol_now = -1;
    s_step_want = -1;
    atomic_store(&s_vol_peer, -1);
    s_pkt_task = NULL;
    s_pkt_n = 0;
    set_state(BT_NO_DEVICE);
    ESP_LOGI(TAG, "Bluetooth beendet");
}
