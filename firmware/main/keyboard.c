/* A Bluetooth keyboard, for a ROM's text: the hardware under KBD
 * (nesp_hal_t's kbd_*, docs/PROTOCOL.md).
 *
 * A StickS3's chip has Bluetooth LE and no Classic, so a keyboard has to be
 * an LE one. The nesp32 is a central, NimBLE's host runs in a task of its
 * own, and esp_hid's host reads a keyboard's services and sends what comes
 * from it to hid_event. (firmware/components/esp_hid is ESP-IDF's, with a
 * fix its NimBLE host needs.)
 *
 * Bluetooth is on only while a ROM has KBD in use, and a keyboard is paired
 * or one is being looked for: it shares the radio with Wi-Fi, and takes
 * some 75 KB of the chip's own memory. A SCAN with Bluetooth off turns it
 * on, and is BUSY until it is, so a ROM that asks again has its scan a
 * second or so later; it stays on through the pairing, and from then on
 * there is a keyboard paired. It is turned off OFF_MS after KBD was last
 * let go of, so that a hello that asks for KBD again, which lets go of it
 * and takes it again at once, leaves the keyboard connected.
 *
 * Everything that waits is the keyboard's task's, run(). What the console
 * asks only leaves an order for it and wakes it. The one wait it cannot
 * leave by itself is for the paired keyboard to wake (a connection that is
 * made only when a key is pressed on it, or given up after 30 s);
 * keyboard_poll, from the main task, calls that off whenever there is an
 * order to see to.
 *
 * Pairing is "Just Works": the nesp32 says it has no screen and no keys,
 * and asks the keyboard to type nothing. One keyboard is paired at a time.
 * Its bond is NimBLE's, kept in NVS, and its name is kept beside the
 * nesp32's other settings.
 *
 * Keys are kept, as characters, until KBD takes them: printable ASCII with
 * Shift and Caps Lock (a US layout), and NESP_KEY_*; a key with Ctrl or Alt
 * after NESP_KEY_WITH_CTRL or _ALT, for KBD's KEYS_ALL (Family BASIC's CTR
 * and GRPH), which KEYS leaves out. A key held down is
 * typed again after REPEAT_DELAY_MS, and every REPEAT_EVERY_MS from then
 * on, as a computer does: the keyboard says only which keys are down. The
 * last key to go down is the one repeated, and Enter and Escape never are,
 * since each is an order to a ROM. A repeat is kept only once KBD has taken
 * everything kept before it, so that a ROM slower than the repeats (Family
 * BASIC's types 15 keys a second) is not left with a run of them to type
 * after the key is let go. What is typed goes to the log only at
 * the debug level, as it may be a password.
 */
#include "keyboard.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "sdkconfig.h"

#if CONFIG_BT_NIMBLE_ENABLED

#include "esp_hidh.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "radio.h"

#define SETTINGS "nesp32"           /* radio.c's and conn.c's too */
#define SETTING_KEYBOARD "keyboard" /* the paired keyboard's name */
#define SETTING_LAYOUT "kbdlayout"  /* and its layout (esp_ble_hidh_nesp_layout) */
#define SETTING_ADDRESS "kbdaddress" /* the nesp32's own address, for that keyboard */
#define LAYOUT_MAX 2048

#define OFF_MS 2000
#define SCAN_MS 5000
#define SCANNED_MS 60000            /* what a scan found is offered this long */
#define CLOSE_MS 3000
#define SYNC_MS 3000
#define WAKE_MS 100                 /* the task looks at its orders at least this often */
#define HELD 64                     /* keys typed and not yet taken */
#define TASK_STACK 6144             /* opening a keyboard reads its services in this task */
#define HID_STACK 4096
#define TASK_PRIORITY 2
#define REPEAT_DELAY_MS 500
#define REPEAT_EVERY_MS 40
#define PAIR_TRIES 3                /* a connection to a keyboard being paired, each up to 5 s */
#define LISTEN_MS 1500              /* between them, what is heard of it */
/* How the paired keyboard is looked for while it sleeps: for EAGER_MS after
 * Bluetooth turns on, when a ROM that wants keys has just started and a key
 * is likely to be pressed, half the time; then 10%, which leaves Wi-Fi most
 * of the radio. */
#define EAGER_MS 10000
#define EAGER_EVERY_MS 120
#define EAGER_WINDOW_MS 60
#define LOOK_EVERY_MS 200
#define LOOK_WINDOW_MS 20
#define LOOK_MS 30000

/* HID's usages (the USB HID usage tables, the keyboard page). */
#define USAGE_A 0x04
#define USAGE_ENTER 0x28
#define USAGE_ESCAPE 0x29
#define USAGE_SLASH 0x38            /* the last with a character */
#define USAGE_CAPS_LOCK 0x39
#define USAGE_F1 0x3A
#define USAGE_F8 0x41
#define USAGE_F12 0x45
#define USAGE_INSERT 0x49
#define USAGE_HOME 0x4A
#define USAGE_PAGE_UP 0x4B
#define USAGE_DELETE 0x4C
#define USAGE_PAGE_DOWN 0x4E
#define USAGE_RIGHT 0x4F
#define USAGE_UP 0x52
#define USAGE_ROLLOVER 0x01         /* too many keys down: the report means nothing */
#define SHIFT 0x22                  /* the left and right Shift in the modifiers' byte */
#define CHORD 0xDD                  /* Ctrl, Alt and GUI: a key with one does not repeat */
#define CTRL 0x11                   /* the left and right Ctrl */
#define ALT 0x44                    /* and Alt */
#define GUI 0x88                    /* and the Windows or Command key: a key with it is none */

/* Appearances (Bluetooth's assigned numbers). A scan offers what says it is
 * a keyboard, and what offers HID and says nothing more of itself. */
#define APPEARANCE_HID 0x03C0
#define APPEARANCE_KEYBOARD 0x03C1
#define UUID_HID 0x1812
#define VENDOR_LOGITECH 0x046D       /* the PnP ID's, a USB vendor ID */

#define OPENED BIT0
#define CLOSED BIT1
#define SCANNED BIT2
#define ENCRYPTED BIT3

static const char *TAG = "keyboard";

/* BLE_HCI_ADV_RPT_EVTYPE_*, for the log. */
static const char *const ADVERTISING[8] = {"to connect", "directed", "to be scanned",
                                           "not to connect", "a scan's answer", "?", "?", "?"};

/* Each usage from USAGE_A to USAGE_SLASH, and with Shift. Caps Lock is for
 * the letters alone. */
static const char PLAIN[] = "abcdefghijklmnopqrstuvwxyz1234567890"
                            "\n\x1b\b\t -=[]\\#;'`,./";
static const char SHIFTED[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()"
                              "\n\x1b\b\t _+{}|~:\"~<>?";
_Static_assert(sizeof(PLAIN) - 1 == USAGE_SLASH - USAGE_A + 1, "a character for every usage");
_Static_assert(sizeof(SHIFTED) == sizeof(PLAIN), "a shifted character for every usage");
_Static_assert('\n' == NESP_KEY_ENTER && '\b' == NESP_KEY_BACKSPACE && '\t' == NESP_KEY_TAB
               && '\x1b' == NESP_KEY_ESCAPE, "the control keys are KBD's");
/* Right, Left, Down and Up, as the usages run. */
static const uint8_t ARROWS[] = {NESP_KEY_RIGHT, NESP_KEY_LEFT, NESP_KEY_DOWN, NESP_KEY_UP};
/* F1 to F8, as the usages run. */
static const uint8_t FUNCTIONS[] = {NESP_KEY_F1, NESP_KEY_F2, NESP_KEY_F3, NESP_KEY_F4,
                                    NESP_KEY_F5, NESP_KEY_F6, NESP_KEY_F7, NESP_KEY_F8};
_Static_assert(sizeof(FUNCTIONS) == USAGE_F8 - USAGE_F1 + 1, "a key for every usage");

typedef struct {
    ble_addr_t addr;
    nesp_keyboard_t shown;
} seen_t;

/* What the link's task and this file's both touch, under the lock. */
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static bool want_on;
static bool looking;                /* a SCAN has asked for Bluetooth with none paired */
static int64_t let_go_at;           /* when KBD was last let go of, in microseconds */
static bool scan_asked;
static int pair_asked = -1;         /* the index of the one to pair with */
static bool forget_asked;
static bool running;                /* Bluetooth is on */
static bool connected;
static bool paired;
static nesp_keyboard_t paired_one;
static uint8_t doing;               /* SCANNING, PAIRING, SCANNED, FAILED, or 0 */
static int64_t scanned_at;
static seen_t found[NESP_KBD_FOUND_MAX];
static uint8_t found_count;
static uint8_t held[HELD];
static uint8_t held_first;
static uint8_t held_count;
static bool opening;                /* run() waits for a connection */
static bool cancelled;              /* keyboard_poll has called this wait off */
static uint8_t repeating;           /* the usage of the key held down that repeats, or 0 */
static uint8_t repeat_modifiers;    /* and the modifiers down with it now */

/* The keyboard's task's own. */
static TaskHandle_t task;
static EventGroupHandle_t happened;
static esp_hidh_dev_t *device;      /* the keyboard connected */
static struct ble_gap_event_listener listener;
static seen_t heard[NESP_KBD_FOUND_MAX];
static uint8_t heard_count;
static uint8_t down[6];             /* the keys of the last report */
static bool caps;
static esp_timer_handle_t repeater; /* the next repeat */
static int64_t started_at;          /* when Bluetooth was last turned on */
static int64_t opened_at;           /* when the keyboard connected was set up, for the log */
static bool reported;               /* a report has come since */
static bool have_layout;            /* the paired keyboard's layout is kept */

void ble_store_config_init(void);

/* --- what is typed ------------------------------------------------------------ */

static void keep(uint8_t key)
{
    portENTER_CRITICAL(&lock);
    if (held_count < HELD) {
        held[(held_first + held_count) % HELD] = key;
        held_count++;
    }
    portEXIT_CRITICAL(&lock);
    ESP_LOGD(TAG, "typed $%02x", key);
}

/* What a key types with these modifiers, Ctrl and Alt aside: a character
 * or a NESP_KEY_*, or 0 for nothing. */
static uint8_t typed(uint8_t usage, uint8_t modifiers)
{
    if (usage >= USAGE_RIGHT && usage <= USAGE_UP) {
        return ARROWS[usage - USAGE_RIGHT];
    }
    if (usage == USAGE_PAGE_UP || usage == USAGE_PAGE_DOWN) {
        return usage == USAGE_PAGE_UP ? NESP_KEY_PAGE_UP : NESP_KEY_PAGE_DOWN;
    }
    if (usage >= USAGE_F1 && usage <= USAGE_F8) {
        return FUNCTIONS[usage - USAGE_F1];
    }
    switch (usage) {
    case USAGE_F12:
        return NESP_KEY_F12;
    case USAGE_HOME:
        return (modifiers & SHIFT) != 0 ? NESP_KEY_SHIFT_HOME : NESP_KEY_HOME;
    case USAGE_INSERT:
        return NESP_KEY_INSERT;
    case USAGE_DELETE:
        return NESP_KEY_DELETE;
    default:
        break;
    }
    if (usage < USAGE_A || usage > USAGE_SLASH) {
        return 0;
    }
    char plain = PLAIN[usage - USAGE_A];
    bool shift = (modifiers & SHIFT) != 0;
    if (caps && plain >= 'a' && plain <= 'z') {
        shift = !shift;
    }
    return (uint8_t)(shift ? SHIFTED[usage - USAGE_A] : plain);
}

/* A key that has gone down. With Ctrl or Alt it is kept after WITH_CTRL or
 * WITH_ALT, which KBD's KEYS leaves out with it; but Ctrl with Enter or
 * Escape, and nothing else, is the controller's Start or Select. */
static void pressed(uint8_t usage, uint8_t modifiers)
{
    if (usage == USAGE_CAPS_LOCK) {
        caps = !caps;
        return;
    }
    if ((modifiers & GUI) != 0) {
        return;
    }
    if ((modifiers & CHORD) == (modifiers & CTRL) && (modifiers & CTRL) != 0
        && (usage == USAGE_ENTER || usage == USAGE_ESCAPE)) {
        keep(usage == USAGE_ENTER ? NESP_KEY_START : NESP_KEY_SELECT);
        return;
    }
    uint8_t key = typed(usage, modifiers);
    if (key == 0) {
        return;
    }
    if ((modifiers & CTRL) != 0) {
        keep(NESP_KEY_WITH_CTRL);
    }
    if ((modifiers & ALT) != 0) {
        keep(NESP_KEY_WITH_ALT);
    }
    keep(key);
}

/* Whether a key held down is typed again: one that types something, and
 * is not Enter or Escape. */
static bool repeats(uint8_t usage, uint8_t modifiers)
{
    if ((modifiers & CHORD) != 0) {
        return false;
    }
    if ((usage >= USAGE_RIGHT && usage <= USAGE_UP) || usage == USAGE_PAGE_UP
        || usage == USAGE_PAGE_DOWN || usage == USAGE_DELETE || usage == USAGE_INSERT) {
        return true;
    }
    if (usage < USAGE_A || usage > USAGE_SLASH) {
        return false;
    }
    char plain = PLAIN[usage - USAGE_A];
    return plain != '\n' && plain != '\x1b';
}

/* The key held down is typed again, if it still is and what was typed
 * before has been taken, and the next repeat is after REPEAT_EVERY_MS. In
 * esp_timer's task. */
static void repeat(void *arg)
{
    (void)arg;
    portENTER_CRITICAL(&lock);
    uint8_t usage = repeating;
    uint8_t modifiers = repeat_modifiers;
    bool waiting = held_count != 0;
    portEXIT_CRITICAL(&lock);
    if (usage != 0) {
        if (!waiting) {
            pressed(usage, modifiers);
        }
        esp_timer_start_once(repeater, (uint64_t)REPEAT_EVERY_MS * 1000);
    }
}

/* This key is the one that repeats now, or none (0). */
static void repeat_from(uint8_t usage, uint8_t modifiers)
{
    esp_timer_stop(repeater);       /* an error if it was not waiting, which is nothing */
    portENTER_CRITICAL(&lock);
    repeating = usage;
    repeat_modifiers = modifiers;
    portEXIT_CRITICAL(&lock);
    if (usage != 0) {
        esp_timer_start_once(repeater, (uint64_t)REPEAT_DELAY_MS * 1000);
    }
}

/* A keyboard's input report: its modifiers, and the keys down. The boot
 * report has a byte that is nothing between the two, and is 8 bytes; a
 * report of the keyboard's own may leave the byte out (an MX Keys S's is
 * 7). A key is typed when it is in a report and was not in the one
 * before, and the last of those that repeats is the key that does. */
static void report(const uint8_t *data, size_t length)
{
    size_t first = length >= 8 ? 2 : 1;
    if (length <= first) {
        return;
    }
    uint8_t modifiers = data[0];
    const uint8_t *keys = data + first;
    size_t count = length - first < sizeof(down) ? length - first : sizeof(down);
    for (size_t at = 0; at < count; at++) {
        if (keys[at] == USAGE_ROLLOVER) {
            return;
        }
    }
    uint8_t newest = 0;
    for (size_t at = 0; at < count; at++) {
        if (keys[at] != 0 && memchr(down, keys[at], sizeof(down)) == NULL) {
            pressed(keys[at], modifiers);
            newest = keys[at];
        }
    }
    memset(down, 0, sizeof(down));
    memcpy(down, keys, count);

    portENTER_CRITICAL(&lock);
    uint8_t held_down = repeating;
    portEXIT_CRITICAL(&lock);
    if (newest != 0) {
        repeat_from(repeats(newest, modifiers) ? newest : 0, modifiers);
    } else if (held_down != 0 && memchr(keys, held_down, count) == NULL) {
        repeat_from(0, 0);          /* let go of */
    } else if (held_down != 0 && !repeats(held_down, modifiers)) {
        repeat_from(0, 0);          /* Ctrl or the like went down with it */
    } else {
        portENTER_CRITICAL(&lock);
        repeat_modifiers = modifiers;   /* Shift, say, let go of or pressed */
        portEXIT_CRITICAL(&lock);
    }
}

/* --- Bluetooth's events ---------------------------------------------------------- */

static void hid_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    esp_hidh_event_data_t *param = data;
    switch ((esp_hidh_event_t)id) {
    case ESP_HIDH_OPEN_EVENT:
        if (param->open.status == ESP_OK) {
            memset(down, 0, sizeof(down));
            repeat_from(0, 0);
            opened_at = esp_timer_get_time();
            reported = false;
            xEventGroupSetBits(happened, OPENED);
        }
        break;
    case ESP_HIDH_INPUT_EVENT:
        if (param->input.usage == ESP_HID_USAGE_KEYBOARD) {
            if (!reported) {
                reported = true;
                ESP_LOGI(TAG, "the first report, %d ms after the services were read",
                         (int)((esp_timer_get_time() - opened_at) / 1000));
            }
            report(param->input.data, param->input.length);
        }
        break;
    case ESP_HIDH_CLOSE_EVENT:
        ESP_LOGI(TAG, "disconnected (reason %d)", param->close.reason);
        repeat_from(0, 0);
        xEventGroupSetBits(happened, CLOSED);
        break;
    default:
        break;
    }
}

/* Whether the pairing worked, which esp_hid's host does not say, and the
 * connection's interval once it is agreed, for the log: a listener hears
 * them besides the connection's own handler. */
static int gap_watch(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (event->type == BLE_GAP_EVENT_CONN_UPDATE && event->conn_update.status == 0) {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->conn_update.conn_handle, &desc) == 0) {
            ESP_LOGI(TAG, "connection interval %u ms, latency %u", desc.conn_itvl * 5 / 4,
                     desc.conn_latency);
        }
    }
    if (event->type == BLE_GAP_EVENT_ENC_CHANGE) {
        ESP_LOGI(TAG, "encryption: status %d", event->enc_change.status);
        if (event->enc_change.status == 0) {
            xEventGroupSetBits(happened, ENCRYPTED);
        }
    }
    return 0;
}

/* What a scan heard, by address. An advertisement and the answer to a scan
 * come apart, and either may have the name. */
static int scan_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) {
        xEventGroupSetBits(happened, SCANNED);
        return 0;
    }
    if (event->type != BLE_GAP_EVENT_DISC) {
        return 0;
    }
    const struct ble_gap_disc_desc *disc = &event->disc;
    struct ble_hs_adv_fields fields;
    if (ble_hs_adv_parse_fields(&fields, disc->data, disc->length_data) != 0) {
        return 0;
    }
    bool hid = false;
    for (int index = 0; index < fields.num_uuids16; index++) {
        hid |= ble_uuid_u16(&fields.uuids16[index].u) == UUID_HID;
    }
    bool keyboard = fields.appearance_is_present
                        ? fields.appearance == APPEARANCE_KEYBOARD
                              || (hid && fields.appearance == APPEARANCE_HID)
                        : hid;
    seen_t *one = NULL;
    for (uint8_t index = 0; index < heard_count; index++) {
        if (ble_addr_cmp(&heard[index].addr, &disc->addr) == 0) {
            one = &heard[index];
        }
    }
    if (one == NULL) {
        if (!keyboard || heard_count == NESP_KBD_FOUND_MAX) {
            return 0;
        }
        one = &heard[heard_count++];
        memset(one, 0, sizeof(*one));
        one->addr = disc->addr;
        ESP_LOGI(TAG, "heard a keyboard at %02x:%02x:%02x:%02x:%02x:%02x (type %u), advertising %s",
                 disc->addr.val[5], disc->addr.val[4], disc->addr.val[3], disc->addr.val[2],
                 disc->addr.val[1], disc->addr.val[0], disc->addr.type, ADVERTISING[disc->event_type & 7]);
    }
    one->shown.rssi = disc->rssi;
    if (fields.name != NULL) {
        uint8_t length = fields.name_len < NESP_KBD_NAME_MAX ? fields.name_len
                                                              : NESP_KBD_NAME_MAX;
        memcpy(one->shown.name, fields.name, length);
        one->shown.name_len = length;
    }
    return 0;
}

static void host(void *arg)
{
    (void)arg;
    nimble_port_run();              /* until nimble_port_stop */
    nimble_port_freertos_deinit();
}

/* --- the keyboard's task ------------------------------------------------------------ */

static void keep_name(const nesp_keyboard_t *keyboard)
{
    nvs_handle_t settings;
    if (nvs_open(SETTINGS, NVS_READWRITE, &settings) == ESP_OK) {
        nvs_set_blob(settings, SETTING_KEYBOARD, keyboard->name, keyboard->name_len);
        nvs_commit(settings);
        nvs_close(settings);
    }
}

static void kept_name(nesp_keyboard_t *keyboard)
{
    nvs_handle_t settings;
    memset(keyboard, 0, sizeof(*keyboard));
    if (nvs_open(SETTINGS, NVS_READONLY, &settings) == ESP_OK) {
        size_t length = sizeof(keyboard->name);
        if (nvs_get_blob(settings, SETTING_KEYBOARD, keyboard->name, &length) == ESP_OK) {
            keyboard->name_len = (uint8_t)length;
        }
        nvs_close(settings);
    }
}

/* The keyboard's layout, kept so that it is opened again with no reading of
 * its services (components/esp_hid), from the one open now. */
static void keep_layout(esp_hidh_dev_t *opened)
{
    uint8_t *layout = malloc(LAYOUT_MAX);
    size_t length = layout == NULL ? 0 : esp_ble_hidh_nesp_layout(opened, layout, LAYOUT_MAX);
    nvs_handle_t settings;
    if (length != 0 && nvs_open(SETTINGS, NVS_READWRITE, &settings) == ESP_OK) {
        if (nvs_set_blob(settings, SETTING_LAYOUT, layout, length) == ESP_OK
            && nvs_commit(settings) == ESP_OK) {
            esp_ble_hidh_nesp_use_layout(layout, length);
            have_layout = true;
            ESP_LOGI(TAG, "the keyboard's layout is kept: %u bytes", (unsigned)length);
        }
        nvs_close(settings);
    }
    free(layout);
}

/* The layout kept, for esp_hid's host to open the keyboard with. */
static void use_kept_layout(void)
{
    have_layout = false;
    esp_ble_hidh_nesp_use_layout(NULL, 0);
    uint8_t *layout = malloc(LAYOUT_MAX);
    nvs_handle_t settings;
    if (layout != NULL && nvs_open(SETTINGS, NVS_READONLY, &settings) == ESP_OK) {
        size_t length = LAYOUT_MAX;
        if (nvs_get_blob(settings, SETTING_LAYOUT, layout, &length) == ESP_OK) {
            esp_ble_hidh_nesp_use_layout(layout, length);
            have_layout = true;
        }
        nvs_close(settings);
    }
    free(layout);
}

static void forget_layout(void)
{
    nvs_handle_t settings;
    if (nvs_open(SETTINGS, NVS_READWRITE, &settings) == ESP_OK) {
        nvs_erase_key(settings, SETTING_LAYOUT);
        nvs_commit(settings);
        nvs_close(settings);
    }
    esp_ble_hidh_nesp_use_layout(NULL, 0);
    have_layout = false;
}

/* The nesp32's own Bluetooth address. A keyboard paired is paired from an
 * address of its own, a random one made for it, and connected to from that
 * one after: so that a keyboard that was paired with the nesp32 before,
 * and still keeps that bond when the nesp32 has forgotten it, is paired as
 * by a new host. Paired again from the same address, an MX Keys S took the
 * connection and was not heard of again, every other time (the keyboard
 * takes a new address of its own for each pairing). A keyboard paired
 * before this has none kept, and is connected to from the public address. */
static void use_kept_address(void)
{
    uint8_t address[6];
    size_t length = sizeof(address);
    nvs_handle_t settings;
    if (nvs_open(SETTINGS, NVS_READONLY, &settings) == ESP_OK) {
        if (nvs_get_blob(settings, SETTING_ADDRESS, address, &length) == ESP_OK
            && length == sizeof(address)) {
            ble_hs_id_set_rnd(address);
        }
        nvs_close(settings);
    }
}

static void new_address(void)
{
    ble_addr_t address;
    if (ble_hs_id_gen_rnd(0, &address) != 0 || ble_hs_id_set_rnd(address.val) != 0) {
        return;
    }
    nvs_handle_t settings;
    if (nvs_open(SETTINGS, NVS_READWRITE, &settings) == ESP_OK) {
        nvs_set_blob(settings, SETTING_ADDRESS, address.val, sizeof(address.val));
        nvs_commit(settings);
        nvs_close(settings);
    }
    ESP_LOGI(TAG, "a new address for pairing: %02x:%02x:%02x:%02x:%02x:%02x", address.val[5],
             address.val[4], address.val[3], address.val[2], address.val[1], address.val[0]);
}

/* The address scans are made from: the one connections are. */
static uint8_t own_type(void)
{
    return ble_hs_id_copy_addr(BLE_ADDR_RANDOM, NULL, NULL) == 0 ? BLE_OWN_ADDR_RANDOM
                                                                 : BLE_OWN_ADDR_PUBLIC;
}

/* The bond NimBLE keeps, if it has one. */
static bool bonded(ble_addr_t *addr)
{
    int count = 0;
    return ble_store_util_bonded_peers(addr, &count, 1) == 0 && count != 0;
}

static void set_doing(uint8_t now)
{
    portENTER_CRITICAL(&lock);
    doing = now;
    if (now == NESP_KEYBOARD_SCANNED) {
        scanned_at = esp_timer_get_time();
    }
    portEXIT_CRITICAL(&lock);
}

static void set_connected(bool now)
{
    portENTER_CRITICAL(&lock);
    connected = now;
    portEXIT_CRITICAL(&lock);
}

static bool start(void)
{
    if (nimble_port_init() != ESP_OK) {
        ESP_LOGE(TAG, "Bluetooth did not start");
        return false;
    }
    esp_hidh_config_t config = {
        .callback = hid_event,
        .event_stack_size = HID_STACK,
        .callback_arg = NULL,
    };
    if (esp_hidh_init(&config) != ESP_OK) {
        nimble_port_deinit();
        return false;
    }
    /* After esp_hidh_init, which sets a keyboard's way of pairing. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    /* Not the identity: the keyboard keeps the nesp32 by the address it is
     * paired from (use_kept_address), and an identity would be the public
     * one. */
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();
    nimble_port_freertos_init(host);
    for (int waited = 0; !ble_hs_synced() && waited < SYNC_MS; waited += 10) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    ble_gap_event_listener_register(&listener, gap_watch, NULL);
    ble_addr_t addr;
    bool have = bonded(&addr);
    use_kept_layout();
    use_kept_address();
    started_at = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    running = true;
    paired = have;
    held_count = 0;                 /* typed while nothing listened */
    doing = 0;
    portEXIT_CRITICAL(&lock);
    caps = false;
    ESP_LOGI(TAG, "Bluetooth on; %s", have ? "a keyboard is paired" : "no keyboard is paired");
    return true;
}

/* Let go of the keyboard connected, if one is. */
static void disconnect(void)
{
    if (device == NULL) {
        return;
    }
    if ((xEventGroupGetBits(happened) & CLOSED) == 0) {
        esp_hidh_dev_close(device);
        xEventGroupWaitBits(happened, CLOSED, pdFALSE, pdFALSE, pdMS_TO_TICKS(CLOSE_MS));
    }
    device = NULL;
    set_connected(false);
}

static void stop(void)
{
    disconnect();
    repeat_from(0, 0);
    ble_gap_event_listener_unregister(&listener);
    esp_hidh_deinit();
    nimble_port_stop();
    nimble_port_deinit();
    portENTER_CRITICAL(&lock);
    running = false;
    doing = 0;
    portEXIT_CRITICAL(&lock);
    ESP_LOGI(TAG, "Bluetooth off");
}

/* Connect to a keyboard and read its services. Waits for it, which
 * keyboard_poll may call off. */
static esp_hidh_dev_t *open(ble_addr_t addr)
{
    xEventGroupClearBits(happened, OPENED | CLOSED | ENCRYPTED);
    portENTER_CRITICAL(&lock);
    cancelled = false;
    opening = true;
    portEXIT_CRITICAL(&lock);
    esp_hidh_dev_t *opened = esp_hidh_dev_open(addr.val, ESP_HID_TRANSPORT_BLE, addr.type);
    portENTER_CRITICAL(&lock);
    opening = false;
    portEXIT_CRITICAL(&lock);
    return opened;
}

static void scan(void)
{
    uint8_t own;
    heard_count = 0;
    xEventGroupClearBits(happened, SCANNED);
    struct ble_gap_disc_params params = {.filter_duplicates = 1};   /* active: names too */
    own = own_type();
    if (ble_gap_disc(own, SCAN_MS, &params, scan_event, NULL) == 0) {
        xEventGroupWaitBits(happened, SCANNED, pdTRUE, pdFALSE, pdMS_TO_TICKS(SCAN_MS * 2));
    }
    /* Strongest first. */
    for (uint8_t at = 1; at < heard_count; at++) {
        for (uint8_t back = at; back > 0 && heard[back].shown.rssi > heard[back - 1].shown.rssi;
             back--) {
            seen_t swap = heard[back];
            heard[back] = heard[back - 1];
            heard[back - 1] = swap;
        }
    }
    portENTER_CRITICAL(&lock);
    memcpy(found, heard, sizeof(found));
    found_count = heard_count;
    portEXIT_CRITICAL(&lock);
    set_doing(NESP_KEYBOARD_SCANNED);
    ESP_LOGI(TAG, "a scan found %u keyboards", heard_count);
}

static void forget(void)
{
    disconnect();
    ble_store_clear();
    forget_layout();
    nesp_keyboard_t none;
    memset(&none, 0, sizeof(none));
    keep_name(&none);
    portENTER_CRITICAL(&lock);
    paired = false;
    paired_one = none;
    portEXIT_CRITICAL(&lock);
}

/* Whether a keyboard just paired keeps the connection it was paired on. A
 * TECKNET keyboard types nothing on it, though esp_hid's host turns the
 * reports on once the link is encrypted (components/esp_hid), and types
 * once let go of and connected to again. A Logitech one (an MX Keys S)
 * types on it at once, and let go of sleeps until a key is pressed: it is
 * kept. A Logitech keyboard says so by its vendor, or else its name. */
static bool kept_after_pairing(esp_hidh_dev_t *opened, const nesp_keyboard_t *shown)
{
    uint16_t vendor = esp_hidh_dev_vendor_id_get(opened);
    bool logitech = vendor == VENDOR_LOGITECH
                    || (shown->name_len >= 3 && strncasecmp(shown->name, "MX ", 3) == 0);
    ESP_LOGI(TAG, "vendor 0x%04x, product 0x%04x: %s", vendor,
             esp_hidh_dev_product_id_get(opened),
             logitech ? "kept" : "let go of, and connected to again");
    return logitech;
}

/* What a short scan hears of one keyboard, for the log: whether one whose
 * pairing failed still advertises, and how. */
static ble_addr_t listened;
static uint8_t listened_count;
static uint8_t listened_kinds;      /* a bit for each kind of advertising heard */
static int8_t listened_rssi;

/* And everything else it hears, for the log: the keyboard may be
 * advertising from another address (its last, to the host it was bonded
 * with), which says nothing of being a keyboard. */
#define OTHERS_MAX 12
typedef struct {
    ble_addr_t addr;
    uint8_t kinds;
    int8_t rssi;
    uint8_t direct_type;            /* to whom a directed advertisement was */
    uint8_t direct[6];
} other_t;
static other_t others[OTHERS_MAX];
static uint8_t others_count;

static int listen_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) {
        xEventGroupSetBits(happened, SCANNED);
        return 0;
    }
    if (event->type != BLE_GAP_EVENT_DISC) {
        return 0;
    }
    const struct ble_gap_disc_desc *disc = &event->disc;
    if (ble_addr_cmp(&disc->addr, &listened) == 0) {
        listened_count++;
        listened_kinds |= (uint8_t)(1u << (disc->event_type & 7));
        listened_rssi = disc->rssi;
        return 0;
    }
    other_t *one = NULL;
    for (uint8_t at = 0; at < others_count; at++) {
        if (ble_addr_cmp(&others[at].addr, &disc->addr) == 0) {
            one = &others[at];
        }
    }
    if (one == NULL && others_count < OTHERS_MAX) {
        one = &others[others_count++];
        memset(one, 0, sizeof(*one));
        one->addr = disc->addr;
    }
    if (one != NULL) {
        one->kinds |= (uint8_t)(1u << (disc->event_type & 7));
        one->rssi = disc->rssi;
        if (disc->event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND) {
            one->direct_type = disc->direct_addr.type;
            memcpy(one->direct, disc->direct_addr.val, 6);
        }
    }
    return 0;
}

/* NimBLE's own, not in its public headers: one HCI command, and its
 * answer. */
int ble_hs_hci_cmd_tx(uint16_t opcode, const void *cmd, uint8_t cmd_len, void *rsp,
                      uint8_t rsp_len);

/* A connection the controller made and NimBLE's host never heard of, let
 * go of. A pairing that fails leaves the keyboard silent until it is put in
 * pairing mode again, as if it were connected; NimBLE's host passes over a
 * connection's completing in some cases without a word. Each handle the
 * controller might have given one is asked to disconnect: one it knows is
 * let go of (and said in the log), and the rest are an error. */
static void let_go_unknown(void)
{
    for (uint16_t handle = 0; handle < 4; handle++) {
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(handle, &desc) == 0) {
            continue;               /* the host's own */
        }
        uint8_t cmd[3] = {(uint8_t)handle, (uint8_t)(handle >> 8), BLE_ERR_REM_USER_CONN_TERM};
        int rc = ble_hs_hci_cmd_tx(BLE_HCI_OP(BLE_HCI_OGF_LINK_CTRL, BLE_HCI_OCF_DISCONNECT_CMD),
                                   cmd, sizeof(cmd), NULL, 0);
        if (rc == 0) {
            ESP_LOGW(TAG, "a connection the host did not know of, handle %u, was let go of",
                     handle);
        } else {
            ESP_LOGD(TAG, "handle %u: %d", handle, rc);
        }
    }
}

static void kinds_said(uint8_t kinds, char *out, size_t size)
{
    out[0] = 0;
    for (int kind = 0; kind < 5; kind++) {
        if ((kinds & (1u << kind)) != 0) {
            strlcat(out, out[0] != 0 ? ", " : "", size);
            strlcat(out, ADVERTISING[kind], size);
        }
    }
}

static void listen_for(const ble_addr_t *addr)
{
    uint8_t own;
    listened = *addr;
    listened_count = 0;
    listened_kinds = 0;
    others_count = 0;
    xEventGroupClearBits(happened, SCANNED);
    struct ble_gap_disc_params params = {.filter_duplicates = 0, .passive = 1};
    own = own_type();
    if (ble_gap_disc(own, LISTEN_MS, &params, listen_event, NULL) != 0) {
        return;
    }
    xEventGroupWaitBits(happened, SCANNED, pdTRUE, pdFALSE, pdMS_TO_TICKS(LISTEN_MS * 2));
    char kinds[80];
    if (listened_count == 0) {
        ESP_LOGW(TAG, "in %d ms the keyboard was not heard", LISTEN_MS);
    } else {
        kinds_said(listened_kinds, kinds, sizeof(kinds));
        ESP_LOGI(TAG, "in %d ms the keyboard was heard %u times (rssi %d), advertising %s",
                 LISTEN_MS, listened_count, listened_rssi, kinds);
    }
    for (uint8_t at = 0; at < others_count; at++) {
        const other_t *one = &others[at];
        kinds_said(one->kinds, kinds, sizeof(kinds));
        ESP_LOGI(TAG, "  also heard %02x:%02x:%02x:%02x:%02x:%02x (type %u, rssi %d): %s",
                 one->addr.val[5], one->addr.val[4], one->addr.val[3], one->addr.val[2],
                 one->addr.val[1], one->addr.val[0], one->addr.type, one->rssi, kinds);
        if ((one->kinds & (1u << BLE_HCI_ADV_RPT_EVTYPE_DIR_IND)) != 0) {
            ESP_LOGI(TAG, "    directed to %02x:%02x:%02x:%02x:%02x:%02x (type %u)",
                     one->direct[5], one->direct[4], one->direct[3], one->direct[2],
                     one->direct[1], one->direct[0], one->direct_type);
        }
    }
}

static void pair(int index)
{
    seen_t one;
    portENTER_CRITICAL(&lock);
    bool there = index < found_count;
    if (there) {
        one = found[index];
    }
    portEXIT_CRITICAL(&lock);
    if (!there) {
        set_doing(NESP_KEYBOARD_FAILED);
        return;
    }
    forget();
    new_address();
    esp_hidh_dev_t *opened = NULL;
    for (int tries = 1; tries <= PAIR_TRIES; tries++) {
        /* A keyboard in pairing mode sometimes takes the connection and
         * drops it at once, and the nesp32 hears no more of it: tried again,
         * it most often pairs (the same keyboard, still in pairing mode). */
        ESP_LOGI(TAG, "pairing with %.*s, try %d", one.shown.name_len, one.shown.name, tries);
        opened = open(one.addr);
        if (opened != NULL && (xEventGroupGetBits(happened) & ENCRYPTED) != 0) {
            break;
        }
        ESP_LOGW(TAG, "try %d at pairing failed", tries);
        device = opened;
        disconnect();
        ble_store_clear();
        opened = NULL;
        let_go_unknown();
        if (tries < PAIR_TRIES) {
            listen_for(&one.addr);
        }
    }
    if (opened == NULL) {
        ESP_LOGW(TAG, "the pairing failed");
        set_doing(NESP_KEYBOARD_FAILED);
        return;
    }
    device = opened;
    keep_layout(opened);
    bool kept = kept_after_pairing(opened, &one.shown);
    if (!kept) {
        disconnect();               /* run() connects to it as the keyboard paired */
    }
    one.shown.rssi = 0;
    keep_name(&one.shown);
    portENTER_CRITICAL(&lock);
    paired = true;
    paired_one = one.shown;
    connected = kept;
    doing = 0;
    portEXIT_CRITICAL(&lock);
    ESP_LOGI(TAG, "%s", kept ? "paired, and connected" : "paired; connecting to it again");
}

/* True while Bluetooth is to stay on: a ROM has KBD in use, or let go of
 * it less than OFF_MS ago, and a keyboard is paired or being looked for.
 * Under the lock. */
static bool wanted(int64_t now)
{
    return (want_on || now - let_go_at < (int64_t)OFF_MS * 1000) && (paired || looking);
}

static void run(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(WAKE_MS));
        int64_t now = esp_timer_get_time();
        portENTER_CRITICAL(&lock);
        bool on = wanted(now);
        bool scanning = scan_asked;
        int pairing = pair_asked;
        bool forgetting = forget_asked;
        scan_asked = false;
        pair_asked = -1;
        forget_asked = false;
        if (doing == NESP_KEYBOARD_SCANNED && now - scanned_at > (int64_t)SCANNED_MS * 1000) {
            doing = 0;
        }
        uint8_t now_doing = doing;
        bool was_running = running;
        portEXIT_CRITICAL(&lock);

        if (!was_running) {
            if (on && !start()) {
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
            continue;
        }
        if (forgetting) {
            forget();               /* first: with none paired, Bluetooth may now go */
        }
        if (!on) {
            stop();
            continue;
        }
        if (device != NULL && (xEventGroupGetBits(happened) & CLOSED) != 0) {
            device = NULL;          /* it went: esp_hid's host has let go of it */
            set_connected(false);
        }
        if (scanning) {
            scan();
            continue;
        }
        if (pairing >= 0) {
            radio_pause_wifi(true);
            pair(pairing);
            radio_pause_wifi(false);
            continue;
        }
        ble_addr_t addr;
        if (device == NULL && now_doing != NESP_KEYBOARD_FAILED && !forgetting && bonded(&addr)) {
            /* Until a key wakes it, or keyboard_poll calls the wait off. */
            int64_t left_ms = EAGER_MS - (now - started_at) / 1000;
            if (left_ms > 1000) {
                esp_ble_hidh_nesp_looking(EAGER_EVERY_MS, EAGER_WINDOW_MS, (int32_t)left_ms);
            } else {
                esp_ble_hidh_nesp_looking(LOOK_EVERY_MS, LOOK_WINDOW_MS, LOOK_MS);
            }
            esp_hidh_dev_t *opened = open(addr);
            if (opened != NULL) {
                device = opened;
                if (!have_layout) {
                    keep_layout(opened);    /* one paired before layouts were kept */
                }
                set_connected(true);
                ESP_LOGI(TAG, "the paired keyboard is connected");
            }
        }
    }
}

/* --- what the rest of the firmware calls ------------------------------------------- */

void keyboard_start(void)
{
    happened = xEventGroupCreate();
    esp_timer_create_args_t repeat_timer = {.callback = repeat, .name = "key repeat"};
    ESP_ERROR_CHECK(esp_timer_create(&repeat_timer, &repeater));
    nesp_keyboard_t kept;
    kept_name(&kept);
    portENTER_CRITICAL(&lock);
    paired_one = kept;
    paired = kept.name_len != 0;
    portEXIT_CRITICAL(&lock);
    xTaskCreate(run, "keyboard", TASK_STACK, NULL, TASK_PRIORITY, &task);
}

void keyboard_poll(void)
{
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    bool asked = !wanted(now) || scan_asked || pair_asked >= 0 || forget_asked;
    bool call_off = opening && asked && doing != NESP_KEYBOARD_PAIRING && !cancelled;
    if (call_off) {
        cancelled = true;
    }
    portEXIT_CRITICAL(&lock);
    if (call_off) {
        ble_gap_conn_cancel();      /* esp_hid's host then gives up on it */
    }
}

bool keyboard_built(void)
{
    return true;
}

static void wake(void)
{
    if (task != NULL) {
        xTaskNotifyGive(task);
    }
}

void keyboard_enable(void *ctx, bool on)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    want_on = on;
    if (!on) {
        let_go_at = esp_timer_get_time();
        looking = false;            /* the ROM that looked has gone, or said hello again */
    }
    portEXIT_CRITICAL(&lock);
    wake();
}

uint8_t keyboard_state(void *ctx, nesp_keyboard_t *out, uint8_t *count)
{
    (void)ctx;
    uint8_t state;
    portENTER_CRITICAL(&lock);
    if (paired) {
        *out = paired_one;
    } else {
        memset(out, 0, sizeof(*out));
    }
    *count = doing == NESP_KEYBOARD_SCANNED ? found_count : 0;
    if (!running) {
        state = paired ? NESP_KEYBOARD_OFF : NESP_KEYBOARD_UNPAIRED;
    } else if (doing != 0) {
        state = doing;
    } else if (connected) {
        state = NESP_KEYBOARD_CONNECTED;
    } else if (paired) {
        state = NESP_KEYBOARD_WAITING;
    } else {
        state = NESP_KEYBOARD_UNPAIRED;
    }
    portEXIT_CRITICAL(&lock);
    return state;
}

bool keyboard_scan(void *ctx)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    looking = true;                 /* with Bluetooth off, it is turned on for this */
    bool can = running && doing != NESP_KEYBOARD_PAIRING;
    if (can && doing != NESP_KEYBOARD_SCANNING) {
        scan_asked = true;
        doing = NESP_KEYBOARD_SCANNING;
    }
    portEXIT_CRITICAL(&lock);
    wake();
    return can;
}

bool keyboard_found(void *ctx, uint8_t index, nesp_keyboard_t *out)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    bool there = doing == NESP_KEYBOARD_SCANNED && index < found_count;
    if (there) {
        *out = found[index].shown;
    }
    portEXIT_CRITICAL(&lock);
    return there;
}

bool keyboard_pair(void *ctx, uint8_t index)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    bool there = running && doing == NESP_KEYBOARD_SCANNED && index < found_count;
    if (there) {
        pair_asked = index;
        doing = NESP_KEYBOARD_PAIRING;
    }
    portEXIT_CRITICAL(&lock);
    wake();
    return there;
}

void keyboard_forget(void *ctx)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    if (running) {
        forget_asked = true;
        paired = false;             /* as STATE says it from now on */
        if (doing == NESP_KEYBOARD_FAILED || doing == NESP_KEYBOARD_SCANNED) {
            doing = 0;
        }
    }
    portEXIT_CRITICAL(&lock);
    wake();
}

size_t keyboard_read(void *ctx, uint8_t *out, size_t max)
{
    (void)ctx;
    size_t count = 0;
    portENTER_CRITICAL(&lock);
    while (count < max && held_count != 0) {
        out[count++] = held[held_first];
        held_first = (uint8_t)((held_first + 1) % HELD);
        held_count--;
    }
    portEXIT_CRITICAL(&lock);
    return count;
}

const char *keyboard_said(void)
{
    static const char *const SAID[] = {"none", "off", "unpaired", "waiting", "connected",
                                       "scanning", "scanned", "pairing", "failed"};
    nesp_keyboard_t ignored;
    uint8_t count;
    uint8_t state = keyboard_state(NULL, &ignored, &count);
    return state < sizeof(SAID) / sizeof(SAID[0]) ? SAID[state] : "?";
}

#else

void keyboard_start(void)
{
}

void keyboard_poll(void)
{
}

bool keyboard_built(void)
{
    return false;
}

void keyboard_enable(void *ctx, bool on)
{
    (void)ctx;
    (void)on;
}

uint8_t keyboard_state(void *ctx, nesp_keyboard_t *paired, uint8_t *found)
{
    (void)ctx;
    memset(paired, 0, sizeof(*paired));
    *found = 0;
    return NESP_KEYBOARD_NONE;
}

bool keyboard_scan(void *ctx)
{
    (void)ctx;
    return false;
}

bool keyboard_found(void *ctx, uint8_t index, nesp_keyboard_t *out)
{
    (void)ctx;
    (void)index;
    (void)out;
    return false;
}

bool keyboard_pair(void *ctx, uint8_t index)
{
    (void)ctx;
    (void)index;
    return false;
}

void keyboard_forget(void *ctx)
{
    (void)ctx;
}

size_t keyboard_read(void *ctx, uint8_t *out, size_t max)
{
    (void)ctx;
    (void)out;
    (void)max;
    return 0;
}

const char *keyboard_said(void)
{
    return "none";
}

#endif
