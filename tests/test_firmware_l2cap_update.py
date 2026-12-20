"""nesp32's limit on a keyboard's connection update takes effect in the NimBLE the firmware is built with.

firmware/components/esp_hid/src/nimble_hidh.c answers the GAP events
BLE_GAP_EVENT_L2CAP_UPDATE_REQ and BLE_GAP_EVENT_CONN_UPDATE_REQ, a
keyboard's request for other connection parameters (by L2CAP, or by the
Link-Layer procedure, which a peripheral uses when both sides have it), by
raising its interval to at least NimBLE's initial 30 to 50 ms and its
supervision timeout to what its latency needs: a keyboard's own 7.5 to 15 ms
is airtime that Wi-Fi does without on the same radio. A latency that needs
more than the 32 s that a timeout can be is lowered to what 32 s allows. The
handler changes the parameters, and NimBLE then applies "the parameters", but
which ones that is differs by release:

- ESP-IDF 5.5.5 (ble_gap.c): an L2CAP request (ble_gap_rx_l2cap_update_req)
  has only peer_params, which is NimBLE's own copy of the request, and
  self_params is NULL. NimBLE applies what peer_params then holds. A
  Link-Layer request (ble_gap_rx_param_req) has both, copies of the
  request, and NimBLE sends self_params in its reply.
- ESP-IDF 6.0.3 and 6.1.1: an L2CAP request has both. self_params is a copy
  that NimBLE applies afterwards (`*params = self_params`), and what the
  handler writes to peer_params (which the header documents as const) is
  lost. A Link-Layer request is as in 5.5.5.

The releases read are ESP-IDF 5.5.5, 6.0.3 and 6.1.1 (their NimBLE sources),
and a release not read may differ. NimBLE also checks an L2CAP request
before it asks the application (ble_l2cap_sig_check_conn_params), and
refuses one that fails without calling the handler; 6.0.3 and 6.1.1 check one
thing more than 5.5.5 (below). The Link-Layer request has no such check in the
host: the controller, which is not open, is what would refuse one.

All three are modelled here, the real handler between them: its cases and
the functions they call are cut from nimble_hidh.c and compiled on the host
with a model of how NimBLE calls it and what it then applies, and whether it
then accepts that. Neither ESP-IDF nor a device is needed, and the test is
skipped where there is no C compiler. Mutants of the handler have to fail it.

What this cannot show is that a keyboard's request reaches the handler this
way on a device, or that NimBLE in 6.x acts on the parameters it is given:
for that see ble_gap.c, ble_l2cap_sig.c and ble_hs_hci_evt.c of each
release, which the model follows (quoted in the comments below). The
Link-Layer procedure is not run on a keyboard, and what the S3's controller
does with such a request, or with a reply that differs from it, is not known.
"""

import os
import re
import shlex
import shutil
import subprocess

import pytest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SOURCE = os.path.join(ROOT, "firmware", "components", "esp_hid", "src", "nimble_hidh.c")

# The host stand-ins for what the cut-out code uses. The structures are
# NimBLE's (host/ble_gap.h), and so are the event numbers; the constants are
# BLE_GAP_CONN_ITVL_MS(30) and (50), at 1.25 ms to a unit, and
# BLE_GAP_INITIAL_SUPERVISION_TIMEOUT.
PRELUDE = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

struct ble_gap_upd_params {
    uint16_t itvl_min, itvl_max, latency, supervision_timeout, min_ce_len, max_ce_len;
};
struct ble_gap_conn_update_req {
    uint16_t conn_handle;
    struct ble_gap_upd_params *self_params;
    const struct ble_gap_upd_params *peer_params;
};
struct ble_gap_event {
    uint8_t type;
    union { struct ble_gap_conn_update_req conn_update_req; };
};
#define BLE_GAP_EVENT_CONN_UPDATE_REQ 4
#define BLE_GAP_EVENT_L2CAP_UPDATE_REQ 5
#define BLE_GAP_EVENT_MTU 15
#define BLE_GAP_INITIAL_CONN_ITVL_MIN (30 * 1000 / 1250)
#define BLE_GAP_INITIAL_CONN_ITVL_MAX (50 * 1000 / 1250)
#define BLE_GAP_INITIAL_SUPERVISION_TIMEOUT 0x0100
#define ESP_LOGI(tag, ...) ((void)(tag))
#define ESP_LOGW(tag, ...) ((void)(tag))
static const char *TAG = "t";
static bool s_settling;
static uint16_t s_asked_latency;
/* How many times the model's NimBLE called the handler. */
static int s_called;
"""

# How NimBLE calls the handler, and what it applies and accepts. The
# argument is the request, in and out.
#
# validate() is ble_gap_validate_conn_params: 5.5.5 ble_gap.c:8971, 6.0.3
# :10074, 6.1.1 :10345. Its interval floor is BLE_HOST_CONN_PARAM_ITVL_MIN
# (:8979, :10082, :10353), which is 1 in the firmware as built
# (CONFIG_BT_BLE_HOST_ALLOW_SUB_SPEC_MIN_CONN_INT=y in the sdkconfig; hci_common.h
# defines it as 0x0001 then, else as BLE_HCI_CONN_ITVL_MIN, 6). A timeout that is
# `<= (1 + latency) * itvl_max / 4` (C integer division, in 10 ms and
# 1.25 ms units) is refused; the timeout must be 10 to 3200, the latency at
# most 499. 6.0.3 and 6.1.1 also refuse min_ce_len > max_ce_len (`ce` below);
# 5.5.5 does not.
#
# L2CAP, in ble_l2cap_sig_update_req_rx, before anything else: the request
# goes through ble_l2cap_sig_check_conn_params (5.5.5 ble_l2cap_sig.c:410,
# called at :489; 6.0.3 and 6.1.1 :410, called at :495), and one that fails is
# answered with a reject and never reaches the handler (`goto result`). It
# is not the same check in each release:
#   5.5.5: interval min and max each from BLE_HCI_CONN_ITVL_MIN (6, not the
#     host's floor) to 3200, max >= min; latency <= 499; timeout 10 to
#     3200; min_ce_len <= max_ce_len (:413-438).
#   6.0.3, 6.1.1: the same with the host's floor, and one more, between the
#     timeout's range and the ce check:
#     `timeout * 4 <= (1 + latency) * itvl_max` is a reject (:436-439 of
#     each). So an ask whose timeout is too short for its latency is
#     rejected there before the handler can give it the timeout it needs;
#     in 5.5.5 it reaches the handler.
# NimBLE sets the ce lengths of an L2CAP ask to BLE_GAP_INITIAL_CONN_MIN/MAX_CE_LEN,
# both 0 (ble_gap.h:123-124).
# What passes goes on: 5.5.5 ble_gap_rx_l2cap_update_req (ble_gap.c:3663) sets
# only peer_params, and ble_l2cap_sig_update_req_rx goes on, when the
# callback returns 0, to ble_gap_update_params(&params) (:496-499), which
# validates (ble_gap.c:9021) and refuses what fails. 6.0.3 (ble_gap.c:4293)
# and 6.1.1 (:4447) set self_params, a copy, too, and `*params = self_params`
# follows the callback; ble_l2cap_sig.c:502-505 goes on the same way.
#
# Link Layer: ble_hs_hci_evt_le_conn_parm_req (ble_hs_hci_evt.c:2072 in 6.1.1,
# the same text in all three) hands the HCI event to ble_gap_rx_param_req and
# checks nothing before: its only checks are BLE_HS_DBG_ASSERTs on the
# fields, which are not compiled in a normal build. ble_gap_rx_param_req,
# 5.5.5 ble_gap.c:8907, 6.0.3 :9966, 6.1.1 :10227, sets peer_params and
# self_params, both with the keyboard's values (ce lengths 0), and when the
# callback returns 0 sends self_params in the positive reply
# (ble_gap_tx_param_pos_reply, :8874/:9933/:10194), whatever it holds; the
# host does not validate it there, the controller should (the model's
# validate() stands for the controller). A non-zero return is a negative
# reply. 6.0.3 and 6.1.1 (BLE_DEFER_CONN_EVENTS) defer a Link-Layer ask while
# the connection event is not yet delivered, and reject an L2CAP ask then
# (BLE_HS_EREJECT, so the handler is not called; ble_gap.c:4454-4466 of 6.1.1,
# CONFIG_BT_NIMBLE_DEFER_CONN_EVENTS_UNTIL_CONNECT=y in the build); that is
# not modelled, as the set-up (s_settling) is when it happens and the
# handler then changes nothing.
# Whether an invalid Link-Layer request reaches the host at all is not
# known (the controller may refuse it first); the model lets it through.
#
# Outcomes: 0 accepted and applied; REJECTED 101, before the callback (the
# L2CAP check); REFUSED 100, after it (NimBLE's ble_gap_update_params on
# L2CAP, the controller on the Link Layer).
MODEL = r"""
#define REFUSED 100
#define REJECTED 101
#define HCI_ITVL_MIN 6
#define HOST_ITVL_MIN 1   /* as built: ALLOW_SUB_SPEC_MIN_CONN_INT=y */

/* ble_gap_validate_conn_params; `ce` where it checks the ce lengths (6.x). */
static bool validate(const struct ble_gap_upd_params *p, bool ce)
{
    if (p->itvl_min > p->itvl_max) return false;
    if (p->itvl_min < HOST_ITVL_MIN || p->itvl_max > 0x0c80) return false;
    if (p->latency > 0x01F3) return false;
    if (p->supervision_timeout <= (((1 + p->latency) * p->itvl_max) / 4)) return false;
    if (p->supervision_timeout < 0x000A || p->supervision_timeout > 0xC80) return false;
    if (ce && p->min_ce_len > p->max_ce_len) return false;
    return true;
}

/* ble_l2cap_sig_check_conn_params; `six` for 6.0.3 and 6.1.1. */
static bool l2cap_sig_check(bool six, const struct ble_gap_upd_params *p)
{
    unsigned floor_ = six ? HOST_ITVL_MIN : HCI_ITVL_MIN;
    if (p->itvl_min < floor_ || p->itvl_min > 0x0c80) return false;
    if (p->itvl_max < floor_ || p->itvl_max > 0x0c80 || p->itvl_max < p->itvl_min) return false;
    if (p->latency > 0x01F3) return false;
    if (p->supervision_timeout < 0x000A || p->supervision_timeout > 0x0C80) return false;
    if (six && (uint32_t)p->supervision_timeout * 4 <= (uint32_t)(1 + p->latency) * p->itvl_max) return false;
    if (p->min_ce_len > p->max_ce_len) return false;
    return true;
}

static int nesp32_handler(struct ble_gap_event *event)
{
    s_called++;
    switch (event->type) {
%(case)s
    default:
        return 0;
    }
}

static int rx_l2cap_update_req_555(struct ble_gap_upd_params *params)
{
    struct ble_gap_event event = {0};
    if (!l2cap_sig_check(false, params)) return REJECTED;
    event.type = BLE_GAP_EVENT_L2CAP_UPDATE_REQ;
    event.conn_update_req.peer_params = params;
    return nesp32_handler(&event);
}

static int rx_l2cap_update_req_6x(struct ble_gap_upd_params *params)
{
    struct ble_gap_event event = {0};
    struct ble_gap_upd_params self_params;
    if (!l2cap_sig_check(true, params)) return REJECTED;
    event.type = BLE_GAP_EVENT_L2CAP_UPDATE_REQ;
    event.conn_update_req.peer_params = params;
    self_params = *params;
    event.conn_update_req.self_params = &self_params;
    int rc = nesp32_handler(&event);
    *params = self_params;
    return rc;
}

/* The same in all three releases, with no check before the handler; what is
 * sent is what is left in *params. */
static int rx_param_req(struct ble_gap_upd_params *params)
{
    struct ble_gap_event event = {0};
    struct ble_gap_upd_params peer_params = *params;
    struct ble_gap_upd_params self_params = *params;
    event.type = BLE_GAP_EVENT_CONN_UPDATE_REQ;
    event.conn_update_req.self_params = &self_params;
    event.conn_update_req.peer_params = &peer_params;
    int rc = nesp32_handler(&event);
    *params = self_params;
    return rc;
}

int main(void)
{
    /* stdin, a line a request: release, procedure (l2cap or ll), itvl_min,
     * itvl_max, latency, timeout, settling. stdout, a line each: the
     * outcome (0 accepted, REFUSED, REJECTED), then what is applied
     * (interval min and max, latency, timeout), the latency kept, whether
     * the request was valid as it was asked, and how many times the handler
     * was called. */
    char rel[16], proc[16];
    unsigned lo, hi, lat, to, settling;
    while (scanf("%%15s %%15s %%u %%u %%u %%u %%u", rel, proc, &lo, &hi, &lat, &to, &settling) == 7) {
        struct ble_gap_upd_params p = {0};
        bool six = rel[0] == '6';
        bool ll = strcmp(proc, "ll") == 0;
        p.itvl_min = lo; p.itvl_max = hi; p.latency = lat; p.supervision_timeout = to;
        /* NimBLE gives an L2CAP ask BLE_GAP_INITIAL_CONN_MIN/MAX_CE_LEN, 0 and 0, and so does the HCI event. */
        s_settling = settling;
        s_asked_latency = 0;
        s_called = 0;
        bool asked_valid = validate(&p, six);
        int out = 0;
        if (ll) {
            out = rx_param_req(&p);
            if (out == 0 && !validate(&p, six)) out = REFUSED;   /* the controller */
        } else {
            int rc = six ? rx_l2cap_update_req_6x(&p) : rx_l2cap_update_req_555(&p);
            out = rc;
            if (rc == 0 && !validate(&p, six)) out = REFUSED;    /* ble_gap_update_params */
        }
        printf("%%d %%u %%u %%u %%u %%u %%d %%d\n", out, p.itvl_min, p.itvl_max, p.latency,
               p.supervision_timeout, s_asked_latency, asked_valid, s_called);
    }
    return 0;
}
"""

def compiler():
    """The C compiler's command, as a list (or None).

    The one in $CC where that is set (release CI runs `make test CC=clang`,
    which puts it in the environment), with the words after the first
    (CC="ccache gcc"), else the first that is here.
    """
    given = shlex.split(os.environ.get("CC", ""))
    if given and shutil.which(given[0]):
        return [shutil.which(given[0])] + given[1:]
    for name in ("cc", "gcc", "clang"):
        path = shutil.which(name)
        if path:
            return [path]
    return None


def cut(text, start, end):
    """The text from the line that has `start` to the line before the one that has `end`."""
    a = text.index(start)
    a = text.rindex("\n", 0, a) + 1
    b = text.index(end, a)
    b = text.rindex("\n", 0, b) + 1
    return text[a:b]


CASE_START = "case BLE_GAP_EVENT_L2CAP_UPDATE_REQ"
CASE_END = "case BLE_GAP_EVENT_MTU:"


def extract(text):
    """The handler's cases and the functions they call, as nesp32 wrote them in nimble_hidh.c.

    cut() raises (the test fails, it is not skipped) where a marker is gone.
    """
    # supervision_for and what goes with it: everything up to the next
    # section. The comments above have nothing the compiler needs.
    helpers = cut(text, "static uint16_t supervision_for(", "/* variables used for attribute discovery */")
    case = cut(text, CASE_START, CASE_END)
    return helpers, case


SLOW_START = "/* nesp32: set up, so back to the interval Wi-Fi can live with. */"
SLOW_END = "if (rc != 0) {\n        ESP_LOGW(TAG, \"nesp32: the longer interval"


def extract_slow(text):
    """The end of esp_ble_hidh_dev_open: s_settling cleared, then the update to 30 to 50 ms (`slow`)."""
    return cut(text, SLOW_START, SLOW_END)


SLOW_MODEL = r"""
struct hidh_dev { struct { int conn_id; } ble; };
static struct ble_gap_upd_params s_sent;
static int s_sent_n;
static int s_settling_when_sent;
static int ble_gap_update_params(uint16_t conn_handle, const struct ble_gap_upd_params *params)
{
    (void)conn_handle;
    s_sent = *params;
    s_sent_n++;
    s_settling_when_sent = s_settling;
    return 0;
}

/* The tail of esp_ble_hidh_dev_open, as nesp32 wrote it. */
static void set_up_done(struct hidh_dev *dev)
{
%(slow)s
    (void)rc;
    (void)TAG;
    (void)s_called;
}

int main(void)
{
    unsigned asked;
    while (scanf("%%u", &asked) == 1) {
        struct hidh_dev dev = {{7}};
        s_settling = true;
        s_asked_latency = asked;
        s_sent_n = 0;
        set_up_done(&dev);
        printf("%%d %%d %%d %%u %%u %%u %%u\n", s_sent_n, s_settling, s_settling_when_sent,
               s_sent.itvl_min, s_sent.itvl_max, s_sent.latency, s_sent.supervision_timeout);
    }
    return 0;
}
"""


def build_slow(tmp_path, source_text, name="slow", strict=True):
    cc = compiler()
    if cc is None:
        pytest.skip("no C compiler (cc, gcc or clang) here")
    helpers, _ = extract(source_text)
    code = PRELUDE + helpers + SLOW_MODEL % {"slow": extract_slow(source_text)}
    c = tmp_path / (name + ".c")
    c.write_text(code)
    exe = tmp_path / name
    flags = ["-Wall", "-Werror"] if strict else ["-w"]
    done = subprocess.run(cc + ["-O1"] + flags + ["-o", str(exe), str(c)],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    return str(exe)


def run_slow(exe, latencies):
    """Per latency asked while setting up: (updates sent, s_settling after, s_settling when sent, the update)."""
    done = subprocess.run([exe], input="".join("%d\n" % n for n in latencies),
                          capture_output=True, text=True)
    assert done.returncode == 0, "the model failed (%s): %s" % (done.returncode, done.stderr)
    lines = [tuple(int(x) for x in line.split()) for line in done.stdout.splitlines()]
    assert len(lines) == len(latencies)
    return lines


SLOW_LATENCIES = [0, 1, 20, 100, 317, 318, 319, 400, 499]


def check_slow(exe):
    """What the update after the set-up has to be: returns the first thing wrong, or None."""
    for latency, (sent, settling, settling_when_sent, lo, hi, lat, to) in zip(
            SLOW_LATENCIES, run_slow(exe, SLOW_LATENCIES)):
        if sent != 1:
            return "%d updates sent for latency %d" % (sent, latency)
        if settling or settling_when_sent:
            return "s_settling still set (after %d, when sent %d)" % (settling, settling_when_sent)
        if (lo, hi) != (ms(30), ms(50)):
            return "interval %d to %d for latency %d" % (lo, hi, latency)
        # The latency asked, or the most 32 s allows at 50 ms; the timeout
        # the shortest that NimBLE accepts for it (found by trying), and no
        # shorter than NimBLE's initial 0x0100.
        want_lat = max(n for n in range(0, latency + 1) if valid(lo, hi, n, 0x0C80))
        want_to = max(0x0100, next(t for t in range(10, 0x0C81) if valid(lo, hi, want_lat, t)))
        if want_lat < latency:
            want_to = 0x0C80   # lowered: the timeout is the 32 s that was the reason
        if (lat, to) != (want_lat, want_to):
            return "latency %d, timeout %d for latency %d (wanted %d, %d)" % (lat, to, latency, want_lat, want_to)
        assert valid(lo, hi, lat, to)
    return None


def build(tmp_path, source_text, name="model", strict=True):
    cc = compiler()
    if cc is None:
        pytest.skip("no C compiler (cc, gcc or clang) here")
    helpers, case = extract(source_text)
    code = PRELUDE + helpers + MODEL % {"case": case}
    c = tmp_path / (name + ".c")
    c.write_text(code)
    exe = tmp_path / name
    # The code itself compiles clean with -Wall -Werror; a mutant may leave a
    # function unused, which is a warning and not the point.
    flags = ["-Wall", "-Werror"] if strict else ["-w"]
    done = subprocess.run(cc + ["-O1"] + flags + ["-o", str(exe), str(c)],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    return str(exe)


RELEASES = ["5.5.5", "6.0.3", "6.1.1"]
PROCEDURES = ["l2cap", "ll"]
ACCEPTED = 0
REFUSED = 100     # after the callback: ble_gap_update_params, or the controller
REJECTED = 101    # before the callback: ble_l2cap_sig_check_conn_params


def run(exe, cases):
    """What the model applies for each (release, procedure, itvl_min, itvl_max, latency, timeout, settling).

    Each answer is (outcome, itvl_min, itvl_max, latency, timeout, asked latency kept,
    valid as asked, times the handler was called); outcome 0 is an update that
    is accepted and applied.
    """
    text = "".join("%s %s %d %d %d %d %d\n" % c for c in cases)
    done = subprocess.run([exe], input=text, capture_output=True, text=True)
    assert done.returncode == 0, "the model failed (%s): %s" % (done.returncode, done.stderr)
    lines = [tuple(int(x) for x in line.split()) for line in done.stdout.splitlines()]
    assert len(lines) == len(cases)
    return lines


def applied(exe, release, procedure, itvl_min, itvl_max, latency, timeout, settling=0):
    return run(exe, [(release, procedure, itvl_min, itvl_max, latency, timeout, settling)])[0]


def ms(t):
    return int(t * 1000 / 1250)


def valid(lo, hi, latency, timeout):
    """NimBLE's ble_gap_validate_conn_params, written again here (the same in 5.5.5, 6.0.3 and 6.1.1).

    Its interval floor is 1 in the firmware as built (the host's
    BLE_HOST_CONN_PARAM_ITVL_MIN with CONFIG_BT_BLE_HOST_ALLOW_SUB_SPEC_MIN_CONN_INT=y),
    not the spec's 6.
    """
    return (1 <= lo <= hi <= 0x0C80 and latency <= 0x01F3
            and timeout > (1 + latency) * hi // 4 and 10 <= timeout <= 0x0C80)


def l2cap_checked(release, lo, hi, latency, timeout):
    """Whether NimBLE's ble_l2cap_sig_check_conn_params lets an L2CAP ask on to the handler.

    Written again from the sources: ranges in all three (the interval from 6
    in 5.5.5, from the host's floor 1 in 6.x), and in 6.0.3 and 6.1.1 also
    `timeout * 4 > (1 + latency) * itvl_max`. A failure is a reject, and the
    handler is not called.
    """
    floor = 1 if release.startswith("6") else 6
    if not (floor <= lo <= 0x0C80 and floor <= hi <= 0x0C80 and lo <= hi):
        return False
    if latency > 0x01F3 or not 10 <= timeout <= 0x0C80:
        return False
    if release.startswith("6") and timeout * 4 <= (1 + latency) * hi:
        return False
    return True


def expected(lo, hi, latency, timeout):
    """What the limit should grant for a request that is valid as asked, worked out from `valid` alone.

    The interval is at least 30 to 50 ms. The timeout is the shortest that
    `valid` accepts for the latency asked, no shorter than 0x0100 and no
    shorter than asked. Where that is above 3200 (32 s, the longest a timeout
    can be) the latency is the largest `valid` accepts with 3200, and the
    timeout is 3200.
    """
    lo = max(lo, ms(30))
    hi = max(hi, ms(50))
    shortest = next((t for t in range(10, 0x0C81) if valid(lo, hi, latency, t)), None)
    if shortest is not None:
        return lo, hi, latency, max(timeout, shortest, 0x0100)
    kept = max(n for n in range(0, latency + 1) if valid(lo, hi, n, 0x0C80))
    return lo, hi, kept, 0x0C80


@pytest.fixture(scope="module")
def exe(tmp_path_factory):
    with open(SOURCE) as f:
        return build(tmp_path_factory.mktemp("update"), f.read())


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_a_short_interval_is_raised_to_what_nimble_initially_uses(exe, release, procedure):
    # A keyboard's ask: 7.5 to 15 ms, latency 20, timeout 2 s.
    out = applied(exe, release, procedure, ms(7.5), ms(15), 20, 200)
    assert out[:5] == (ACCEPTED, ms(30), ms(50), 20, 0x0100)


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_a_long_latency_gets_the_timeout_it_needs(exe, release, procedure):
    # 30 to 50 ms, latency 100, timeout 3 s is not valid as asked: 4 * timeout
    # must be above 101 * 40, so 1011 at least. 5.5.5's L2CAP check has no
    # such relation, so the handler gets it and gives the timeout it needs;
    # 6.0.3 and 6.1.1 reject it before the handler (see the test below). On
    # the Link Layer it reaches the handler in the model (not known on the
    # S3's controller).
    out = applied(exe, release, procedure, ms(30), ms(50), 100, 300)
    if procedure == "l2cap" and release != "5.5.5":
        assert out[0] == REJECTED and out[7] == 0
    else:
        assert out[:5] == (ACCEPTED, ms(30), ms(50), 100, 1011)
        assert out[7] == 1


# Asks that are valid in their ranges but whose timeout is too short for the
# latency (the relation 6.0.3 and 6.1.1 check before the handler), and asks
# that are out of range in a way both checks refuse.
RELATION_ASKS = [(ms(30), ms(50), 100, 300), (ms(7.5), ms(15), 20, 20), (ms(100), ms(100), 159, 3200),
                 (ms(30), ms(50), 319, 3200)]
RANGE_ASKS = [(ms(7.5), ms(15), 500, 3200), (ms(7.5), ms(15), 20, 9), (ms(7.5), ms(15), 20, 3201),
              (ms(15), ms(7.5), 20, 200), (ms(7.5), 3201, 0, 3200), (5, 12, 0, 200)]


def test_6_x_rejects_before_the_handler_an_ask_whose_timeout_is_short_for_its_latency(exe):
    for lo, hi, lat, to in RELATION_ASKS:
        assert not valid(lo, hi, lat, to) and 6 <= lo <= hi
        for release in RELEASES:
            out = applied(exe, release, "l2cap", lo, hi, lat, to)
            if release == "5.5.5":
                # the handler is called, and gives the ask what it needs
                assert out[7] == 1 and out[0] == ACCEPTED, (release, out)
                assert valid(*out[1:5]), (release, out)
            else:
                assert out == (REJECTED, lo, hi, lat, to, 0, 0, 0), (release, out)
            # Link Layer: nothing is checked before the handler.
            out = applied(exe, release, "ll", lo, hi, lat, to)
            assert out[7] == 1 and out[0] == ACCEPTED and valid(*out[1:5]), (release, out)


def test_an_ask_out_of_range_is_rejected_before_the_handler_by_l2cap(exe):
    for lo, hi, lat, to in RANGE_ASKS:
        for release in RELEASES:
            out = applied(exe, release, "l2cap", lo, hi, lat, to)
            if l2cap_checked(release, lo, hi, lat, to):
                assert out[7] == 1, (release, lo, hi, lat, to, out)
            else:
                assert (out[0], out[7]) == (REJECTED, 0), (release, lo, hi, lat, to, out)
    # An interval of 5 (0.6 ms) is below the spec's 6, which 5.5.5 checks,
    # and above the host's floor of 1 (as built), which 6.x checks.
    assert applied(exe, "5.5.5", "l2cap", 5, 12, 0, 200)[:1] == (REJECTED,)
    for release in ("6.0.3", "6.1.1"):
        assert applied(exe, release, "l2cap", 5, 12, 0, 200)[7] == 1


def test_the_model_of_the_check_before_the_handler_is_the_one_written_again_in_python(exe):
    # The C model and l2cap_checked() are two writings of NimBLE's
    # ble_l2cap_sig_check_conn_params, and agree on a spread of asks.
    cases = [(rel, "l2cap", lo, hi, lat, to, 0)
             for rel in RELEASES
             for lo, hi in ((1, 1), (5, 12), (6, 6), (6, 12), (24, 40), (80, 80), (3200, 3200), (12, 6), (6, 3201))
             for lat in (0, 20, 100, 159, 318, 319, 499, 500)
             for to in (9, 10, 200, 300, 1011, 3200, 3201)]
    for case, out in zip(cases, run(exe, cases)):
        rel, _, lo, hi, lat, to, _ = case
        assert (out[7] == 0) == (out[0] == REJECTED), case
        if out[0] == REJECTED:
            assert not l2cap_checked(rel, lo, hi, lat, to), case
        else:
            assert l2cap_checked(rel, lo, hi, lat, to), case


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_a_raised_interval_gives_the_timeout_it_needs_not_the_asked_ones(exe, release, procedure):
    # 7.5 to 15 ms, latency 100, timeout 4 s is valid as asked: NimBLE's
    # ble_gap_validate_conn_params wants timeout * 4 > (1 + latency) * itvl_max
    # (10 ms and 1.25 ms units), and 400 * 4 > 101 * 12. Raised to 30 to 50 ms
    # (24 to 40) it needs 4 * timeout > 101 * 40 = 4040, so 1011 at least: a
    # timeout from the ask's interval (400) or from before the interval was
    # raised would be refused, and the keyboard sent a reject.
    assert valid(ms(7.5), ms(15), 100, 400)
    assert applied(exe, release, procedure, ms(7.5), ms(15), 100, 400)[:5] == \
        (ACCEPTED, ms(30), ms(50), 100, 1011)


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_a_slow_ask_is_left_as_it_is(exe, release, procedure):
    assert applied(exe, release, procedure, ms(60), ms(80), 4, 500)[:6] == \
        (ACCEPTED, ms(60), ms(80), 4, 500, 0)


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_while_setting_up_the_ask_is_accepted_and_its_latency_kept(exe, release, procedure):
    assert applied(exe, release, procedure, ms(7.5), ms(15), 20, 200, settling=1)[:6] == \
        (ACCEPTED, ms(7.5), ms(15), 20, 200, 20)


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_while_setting_up_even_a_long_latency_is_kept_as_asked(exe, release, procedure):
    assert applied(exe, release, procedure, ms(7.5), ms(15), 400, 3200, settling=1)[:6] == \
        (ACCEPTED, ms(7.5), ms(15), 400, 3200, 400)


# 7.5 to 15 ms (6 to 12 units) is 12 units at most; raised to 50 ms (40) a
# latency of 318 is the most that a timeout of 3200 allows, as 4 * 3200 >
# 319 * 40 = 12760 and not > 320 * 40 = 12800.
@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_latency_318_is_granted_as_asked_and_319_is_lowered_to_it(exe, release, procedure):
    assert valid(ms(7.5), ms(15), 319, 3200) and valid(ms(30), ms(50), 318, 3200)
    assert not valid(ms(30), ms(50), 319, 3200)
    # 318, asked with a timeout of 3 s: raised to what 318 needs, 3191.
    assert applied(exe, release, procedure, ms(7.5), ms(15), 318, 3000)[:5] == \
        (ACCEPTED, ms(30), ms(50), 318, 3191)
    # 319 would need 3201: lowered to 318, with the 3200 that is the most.
    assert applied(exe, release, procedure, ms(7.5), ms(15), 319, 3000)[:5] == \
        (ACCEPTED, ms(30), ms(50), 318, 3200)


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_the_longest_latency_the_spec_allows_is_lowered_to_what_32_s_allows(exe, release, procedure):
    assert valid(ms(7.5), ms(15), 499, 3200)
    assert applied(exe, release, procedure, ms(7.5), ms(15), 499, 3200)[:5] == \
        (ACCEPTED, ms(30), ms(50), 318, 3200)


@pytest.mark.parametrize("procedure", PROCEDURES)
@pytest.mark.parametrize("release", RELEASES)
def test_an_interval_above_50_ms_is_kept_with_the_latency_it_allows(exe, release, procedure):
    # 100 ms is 80 units, and 3200 allows a latency of 12799 // 80 - 1 = 158
    # there (159 * 80 = 12720 < 12800), whatever the limit does to the
    # interval's lower end: 7.5 ms is raised to 30 ms, 100 ms is not lowered.
    assert valid(ms(7.5), ms(100), 158, 3200) and not valid(ms(7.5), ms(100), 159, 3200)
    assert applied(exe, release, procedure, ms(7.5), ms(100), 158, 3200)[:5] == \
        (ACCEPTED, ms(30), ms(100), 158, 3200)
    # Valid as asked at 41 units (51.25 ms) with the longest latency that allows.
    assert valid(6, 41, 311, 3200) and not valid(6, 41, 312, 3200)
    assert applied(exe, release, procedure, 6, 41, 311, 3200)[:5] == (ACCEPTED, ms(30), 41, 311, 3200)


def asks():
    """Asks, valid as asked, over intervals, latencies and timeouts, including the edges of each."""
    out = []
    for lo, hi in ((6, 6), (6, 12), (6, 24), (12, 24), (20, 39), (24, 40), (24, 80), (32, 40),
                   (40, 40), (60, 100), (80, 80), (400, 800), (3200, 3200), (6, 3200)):
        limit = 12799 // hi - 1
        for latency in sorted({0, 1, 4, 20, 100, 317, 318, 319, 320, 499, limit - 1, limit, limit + 1}):
            if not 0 <= latency <= 499:
                continue
            for timeout in (10, 200, 256, 400, 1011, 3000, 3191, 3200):
                if valid(lo, hi, latency, timeout):
                    out.append((lo, hi, latency, timeout))
    return out


def test_the_asks_of_the_sweep_include_the_long_latencies_the_limit_has_to_lower():
    # Not an empty sweep: asks that need the cap at 50 ms (latency 319 and
    # more, from an interval below 50 ms) are there, and ones that do not.
    a = asks()
    assert len(a) > 300
    assert any(lat >= 319 and hi <= 12 for lo, hi, lat, to in a)
    assert any(lat == 318 for lo, hi, lat, to in a)
    assert any(hi > ms(50) and lat > 12799 // hi - 1 - 1 for lo, hi, lat, to in a)


def test_a_sweep_of_valid_asks_is_granted_valid_whatever_the_release_and_the_procedure(exe):
    cases = [(rel, proc, lo, hi, lat, to, 0)
             for rel in RELEASES for proc in PROCEDURES for lo, hi, lat, to in asks()]
    bad = []
    for case, out in zip(cases, run(exe, cases)):
        rel, proc, lo, hi, lat, to, _ = case
        outcome, glo, ghi, glat, gto, _, was_valid, called = out
        assert was_valid == 1
        want = expected(lo, hi, lat, to)
        if (outcome, (glo, ghi, glat, gto)) != (ACCEPTED, want):
            bad.append((case, out, want))
            continue
        # What the model's NimBLE accepts, said again from here, and the limit.
        assert valid(glo, ghi, glat, gto)
        assert glo >= ms(30) and ghi >= ms(50) and glo <= ghi
        assert glat <= lat and gto >= to and gto <= 3200
        assert (glo, ghi) == (max(lo, ms(30)), max(hi, ms(50)))
    assert not bad, "%d of %d asks not granted as wanted, the first: %r" % (len(bad), len(cases), bad[:3])


def test_an_ask_that_is_already_slow_enough_has_its_interval_left_alone(exe):
    cases = [(rel, proc, lo, hi, lat, to, 0)
             for rel in RELEASES for proc in PROCEDURES
             for lo, hi, lat, to in asks() if lo >= ms(30) and hi >= ms(50)]
    assert cases
    for case, out in zip(cases, run(exe, cases)):
        assert out[:3] == (ACCEPTED, case[2], case[3]), case


def test_while_setting_up_every_ask_in_the_sweep_is_left_as_asked(exe):
    cases = [(rel, proc, lo, hi, lat, to, 1)
             for rel in RELEASES for proc in PROCEDURES for lo, hi, lat, to in asks()]
    for case, out in zip(cases, run(exe, cases)):
        assert out == (ACCEPTED, case[2], case[3], case[4], case[5], case[4], 1, 1), case


def test_the_update_after_the_set_up_is_30_to_50_ms_with_the_latency_asked_as_far_as_32_s_allows(tmp_path):
    # The tail of esp_ble_hidh_dev_open is cut out and run: s_settling is
    # cleared before the update is sent (not still set, which would leave
    # every later ask taken as it is), and the update is valid for NimBLE.
    with open(SOURCE) as f:
        exe = build_slow(tmp_path, f.read())
    assert check_slow(exe) is None


def test_the_latency_the_set_up_asks_for_is_lowered_as_the_limit_does():
    # The update that follows the set-up asks 30 to 50 ms with the latency
    # the keyboard asked for while it was being set up (s_asked_latency);
    # that is the same limit, or it would be refused for a latency of 319.
    with open(SOURCE) as f:
        text = f.read()
    a = text.index("struct ble_gap_upd_params slow = {")
    b = text.index("};", a)
    slow = text[a:b]
    assert "latency_within(s_asked_latency, BLE_GAP_INITIAL_CONN_ITVL_MAX)" in slow
    assert "supervision_for(s_asked_latency, BLE_GAP_INITIAL_CONN_ITVL_MAX)" in slow


def test_latency_within_is_the_largest_latency_that_32_s_allows_at_any_interval(tmp_path):
    cc = compiler()
    if cc is None:
        pytest.skip("no C compiler (cc, gcc or clang) here")
    with open(SOURCE) as f:
        helpers, _ = extract(f.read())
    c = tmp_path / "within.c"
    c.write_text(PRELUDE + helpers + r"""
int main(void) {
    unsigned latency, itvl_max;
    while (scanf("%u %u", &itvl_max, &latency) == 2) {
        printf("%u %u\n", latency_within(latency, itvl_max), supervision_for(latency, itvl_max));
    }
    return 0;
}
""")
    exe = str(tmp_path / "within")
    done = subprocess.run(cc + ["-O1", "-w", "-o", exe, str(c)],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    cases = [(itvl, latency) for itvl in (0, 6, 12, 24, 39, 40, 41, 64, 80, 127, 128, 1000, 3199, 3200)
             for latency in range(0, 500)]
    done = subprocess.run([exe], input="".join("%d %d\n" % c for c in cases),
                          capture_output=True, text=True)
    outs = done.stdout.splitlines()
    assert len(outs) == len(cases)
    for (itvl, latency), line in zip(cases, outs):
        kept, timeout = (int(x) for x in line.split())
        # The largest latency, up to the one asked, that a timeout of 3200
        # makes valid: found by trying, not by the formula.
        want = max((n for n in range(0, latency + 1) if valid(6, itvl, n, 3200)), default=None)
        if itvl == 0:
            assert kept == latency  # not a valid interval: left as it is, no division
            continue
        if want is None:
            continue  # nothing is valid at this interval: the ask was not
        assert kept == want, (itvl, latency, kept, want)
        assert timeout <= 3200


RAISE = (
    "        if (params->itvl_min < BLE_GAP_INITIAL_CONN_ITVL_MIN) {\n"
    "            params->itvl_min = BLE_GAP_INITIAL_CONN_ITVL_MIN;\n"
    "        }\n"
    "        if (params->itvl_max < BLE_GAP_INITIAL_CONN_ITVL_MAX) {\n"
    "            params->itvl_max = BLE_GAP_INITIAL_CONN_ITVL_MAX;\n"
    "        }\n")
LOWER = "        params->latency = latency_within(params->latency, params->itvl_max);\n"
STRUCT = ("event->conn_update_req.self_params != NULL\n"
          "            ? event->conn_update_req.self_params\n"
          "            : (struct ble_gap_upd_params *)event->conn_update_req.peer_params")

# Changes to the handler (and the functions it calls) that must be caught.
# Each gives the text it is in, and what to put there. "where" is "case" for
# the handler's cases and "helpers" for supervision_for and latency_within.
MUTANTS = {
    # What nesp32 did on 5.5.5, and had until this was fixed: write to
    # peer_params whether or not NimBLE applies it.
    "peer_params only": ("case", STRUCT, "(struct ble_gap_upd_params *)event->conn_update_req.peer_params"),
    # self_params only: NULL for an L2CAP ask on 5.5.5.
    "self_params only": ("case", STRUCT, "event->conn_update_req.self_params"),
    # Only the L2CAP event is limited: a keyboard's Link-Layer ask goes by.
    "no Link-Layer case": ("case", "case BLE_GAP_EVENT_CONN_UPDATE_REQ:", ""),
    "no L2CAP case": ("case", "case BLE_GAP_EVENT_L2CAP_UPDATE_REQ:", "case BLE_GAP_EVENT_L2CAP_UPDATE_REQ + 100:"),
    "interval not raised": ("case", "params->itvl_max = BLE_GAP_INITIAL_CONN_ITVL_MAX;", "(void)0;"),
    "timeout not raised": ("case", "params->supervision_timeout = least;", "(void)0;"),
    # The ce lengths left the wrong way round: 6.0.3 and 6.1.1 refuse that
    # (ble_gap_validate_conn_params), the controller stand-in included.
    "ce lengths inverted": ("case", "params->supervision_timeout = least;",
                            "params->supervision_timeout = least;\n"
                            "            params->min_ce_len = 9;\n            params->max_ce_len = 1;"),
    # The latency kept whatever it needs.
    "latency not lowered": ("case", LOWER, ""),
    # One too many and one too few: 12799 / itvl_max is the number of
    # intervals (1 + latency) that 3200 allows; 12800 / itvl_max allows one
    # too many where itvl_max divides 12800 (40 does); a latency one lower
    # than that leaves 318 at 319.
    "latency one too high": ("helpers", "12799 /", "12800 /"),
    "latency one too low": ("helpers", "12799 / itvl_max - 1", "12799 / itvl_max - 2"),
    "latency lowered to 0": ("helpers", "return latency > most ? most : latency;", "return latency > most ? 0 : latency;"),
    # The limit applied to the interval the ask had, not the one granted.
    "latency lowered before the interval is raised": (
        "case",
        RAISE + "        uint16_t least = supervision_for(params->latency, params->itvl_max);\n" + LOWER,
        LOWER + RAISE + "        uint16_t least = supervision_for(params->latency, params->itvl_max);\n"),
    # The cap removed from the timeout: 3201 and more are refused.
    "timeout cap removed": ("helpers", "return least > 3200 ? 3200 : (uint16_t)least;", "return (uint16_t)least;"),
    # The timeout worked out from the ask (peer_params, a copy on 6.x that
    # NimBLE does not apply) while the change is made to self_params: right
    # on 5.5, where they are one.
    "peerread": ("case",
                 "supervision_for(params->latency, params->itvl_max)",
                 "supervision_for(event->conn_update_req.peer_params->latency,\n"
                 "                                          event->conn_update_req.peer_params->itvl_max)"),
    # The timeout worked out before the interval is raised.
    "order2": ("case",
               RAISE + "        uint16_t least = supervision_for(params->latency, params->itvl_max);\n",
               "        uint16_t least = supervision_for(params->latency, params->itvl_max);\n" + RAISE),
}


def test_the_handler_is_the_one_the_mutants_change():
    with open(SOURCE) as f:
        helpers, case = extract(f.read())
    for name, (where, old, _) in sorted(MUTANTS.items()):
        assert old in (case if where == "case" else helpers), \
            "the code has no %r any more: update the mutant %s" % (old, name)


SLOW_MUTANTS = {
    # The interval one step too slow, with the latency still held at 40.
    "slow at twice the interval": ("BLE_GAP_INITIAL_CONN_ITVL_MAX,\n        .latency",
                                   "2 * BLE_GAP_INITIAL_CONN_ITVL_MAX,\n        .latency"),
    "s_settling not cleared": ("    s_settling = false;\n    struct ble_gap_upd_params slow",
                               "    struct ble_gap_upd_params slow"),
    "s_settling cleared after the update": (
        "    s_settling = false;\n    struct ble_gap_upd_params slow", "    struct ble_gap_upd_params slow"),
    "latency not lowered": ("latency_within(s_asked_latency, BLE_GAP_INITIAL_CONN_ITVL_MAX)", "s_asked_latency"),
    "timeout from the lowered latency": (
        "supervision_for(s_asked_latency, BLE_GAP_INITIAL_CONN_ITVL_MAX)",
        "supervision_for(latency_within(s_asked_latency, BLE_GAP_INITIAL_CONN_ITVL_MAX), BLE_GAP_INITIAL_CONN_ITVL_MAX)"),
    "the kept latency forgotten": ("s_asked_latency, BLE_GAP_INITIAL_CONN_ITVL_MAX),\n        .supervision",
                                   "0, BLE_GAP_INITIAL_CONN_ITVL_MAX),\n        .supervision"),
}


@pytest.mark.parametrize("mutant", sorted(SLOW_MUTANTS))
def test_a_change_to_the_update_after_the_set_up_is_caught(tmp_path, mutant):
    old, new = SLOW_MUTANTS[mutant]
    with open(SOURCE) as f:
        text = f.read()
    mutated = text.replace(old, new)
    assert mutated != text, "mutant %s changed nothing" % mutant
    if mutant == "s_settling cleared after the update":
        # s_settling = false moved to after the update call
        mutated = mutated.replace("    int rc = ble_gap_update_params(dev->ble.conn_id, &slow);\n",
                                  "    int rc = ble_gap_update_params(dev->ble.conn_id, &slow);\n    s_settling = false;\n")
    exe = build_slow(tmp_path, mutated, "slow_mutant", strict=False)
    assert check_slow(exe) is not None, "%s was not caught" % mutant


def test_the_cut_out_code_is_found_by_its_markers():
    # A marker that has gone from nimble_hidh.c fails the test, as it is
    # not skipped.
    with open(SOURCE) as f:
        text = f.read()
    helpers, case = extract(text)
    assert "supervision_for(" in helpers and "latency_within(" in helpers
    assert "BLE_GAP_EVENT_L2CAP_UPDATE_REQ" in case and "BLE_GAP_EVENT_CONN_UPDATE_REQ" in case
    with pytest.raises(ValueError):
        extract(text.replace(CASE_START, "case BLE_GAP_EVENT_GONE:"))
    slow = extract_slow(text)
    assert "s_settling = false;" in slow and "ble_gap_update_params(" in slow
    with pytest.raises(ValueError):
        extract_slow(text.replace(SLOW_START, "/* gone */"))


# A handful of asks that the limit has to get right between them: each
# mutant is wrong on at least one, on at least one release and procedure.
def battery():
    return [(rel, proc, lo, hi, lat, to, settling)
            for rel in RELEASES for proc in PROCEDURES for settling in (0, 1)
            for lo, hi, lat, to in ((ms(7.5), ms(15), 20, 200), (ms(7.5), ms(15), 100, 400),
                                    (ms(7.5), ms(15), 318, 3000), (ms(7.5), ms(15), 319, 3000),
                                    (ms(7.5), ms(15), 499, 3200), (ms(30), ms(50), 100, 300),
                                    (ms(60), ms(80), 4, 500), (ms(7.5), ms(100), 158, 3200),
                                    (ms(100), ms(100), 159, 3200))
            # (while setting up the ask is taken as it is: NimBLE then
            # refuses one that was not valid, so only valid ones are asked)
            if not settling or valid(lo, hi, lat, to)]


def wanted(case):
    """(outcome, itvl_min, itvl_max, latency, timeout) that the battery's ask is to get.

    An L2CAP ask that NimBLE's own check fails is rejected, and untouched,
    before the handler is called (6.0.3 and 6.1.1 check more than 5.5.5).
    """
    rel, proc, lo, hi, lat, to, settling = case
    if proc == "l2cap" and not l2cap_checked(rel, lo, hi, lat, to):
        return (REJECTED, lo, hi, lat, to)
    if settling:
        return (ACCEPTED, lo, hi, lat, to)
    return (ACCEPTED,) + expected(lo, hi, lat, to)


def test_the_battery_is_right_for_the_handler_as_it_is(exe):
    cases = battery()
    for case, out in zip(cases, run(exe, cases)):
        assert out[:5] == wanted(case), case


@pytest.mark.parametrize("mutant", sorted(MUTANTS))
def test_a_change_to_the_handler_is_caught(tmp_path, mutant):
    where, old, new = MUTANTS[mutant]
    with open(SOURCE) as f:
        text = f.read()
    mutated = text.replace(old, new)
    assert mutated != text, "mutant %s changed nothing" % mutant
    exe = build(tmp_path, mutated, "mutant", strict=False)
    cases = battery()
    try:
        outs = run(exe, cases)
    except AssertionError:  # it crashed (a NULL self_params)
        return
    caught = False
    for case, out in zip(cases, outs):
        if out[:5] != wanted(case):
            caught = True
    assert caught, "%s was not caught" % mutant
