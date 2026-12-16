"""nesp32's limit on a keyboard's connection update takes effect in the NimBLE the firmware is built with (#92).

firmware/components/esp_hid/src/nimble_hidh.c answers the GAP event
BLE_GAP_EVENT_L2CAP_UPDATE_REQ, a keyboard's request (by L2CAP) for other
connection parameters, by raising its interval to at least NimBLE's initial
30 to 50 ms and its supervision timeout to what its latency needs: a
keyboard's own 7.5 to 15 ms is airtime that Wi-Fi does without on the same
radio. The handler changes the parameters, and NimBLE then applies "the
parameters", but which ones that is differs by release:

- ESP-IDF 5.5.5 (ble_gap.c, ble_gap_rx_l2cap_update_req): the event has
  only peer_params, which is NimBLE's own copy of the request, and
  self_params is NULL. NimBLE applies what peer_params then holds.
- ESP-IDF 6.0.3 and 6.1.1: the event has both. self_params is a copy of the
  request that NimBLE applies afterwards (`*params = self_params`), and
  what the handler writes to peer_params (which the header documents as
  const) is lost.

Both are modelled here, the real handler between them: its case and the
function it calls are cut from nimble_hidh.c and compiled on the host with
a model of how NimBLE calls it and what it then applies. Neither ESP-IDF
nor a device is needed, and the test is skipped where there is no C
compiler. A mutant that changes the handler back to writing only to
peer_params has to fail it.

What this cannot show is that a keyboard's request reaches the handler
this way on a device, or that NimBLE in 6.x acts on the parameters it is
given: for that see ble_gap.c and ble_l2cap_sig.c of each release, which
the model follows (quoted in the comments below).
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
# NimBLE's (host/ble_gap.h); the constants are BLE_GAP_CONN_ITVL_MS(30)
# and (50), at 1.25 ms to a unit, and BLE_GAP_INITIAL_SUPERVISION_TIMEOUT.
PRELUDE = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>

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
#define BLE_GAP_EVENT_L2CAP_UPDATE_REQ 38
#define BLE_GAP_EVENT_MTU 27
#define BLE_GAP_INITIAL_CONN_ITVL_MIN (30 * 1000 / 1250)
#define BLE_GAP_INITIAL_CONN_ITVL_MAX (50 * 1000 / 1250)
#define BLE_GAP_INITIAL_SUPERVISION_TIMEOUT 0x0100
#define ESP_LOGI(tag, ...) ((void)0)
static const char *TAG = "t";
static bool s_settling;
static uint16_t s_asked_latency;
"""

# How NimBLE calls the handler for an L2CAP request, and what it applies:
# the argument is the request, in and out. 5.5.5 (ble_gap.c:3663): only
# peer_params is set, and what it holds is applied (ble_l2cap_sig.c:496).
# 6.0.3 (ble_gap.c:4293) and 6.1.1 (ble_gap.c:4447): self_params is a copy
# that is set too, and `*params = self_params` follows the callback.
MODEL = r"""
static int nesp32_handler(struct ble_gap_event *event)
{
    switch (event->type) {
%(case)s
    default:
        return 0;
    }
}

static int rx_l2cap_update_req_555(struct ble_gap_upd_params *params)
{
    struct ble_gap_event event = {0};
    event.type = BLE_GAP_EVENT_L2CAP_UPDATE_REQ;
    event.conn_update_req.peer_params = params;
    return nesp32_handler(&event);
}

static int rx_l2cap_update_req_6x(struct ble_gap_upd_params *params)
{
    struct ble_gap_event event = {0};
    struct ble_gap_upd_params self_params;
    event.type = BLE_GAP_EVENT_L2CAP_UPDATE_REQ;
    event.conn_update_req.peer_params = params;
    self_params = *params;
    event.conn_update_req.self_params = &self_params;
    int rc = nesp32_handler(&event);
    *params = self_params;
    return rc;
}

int main(int argc, char **argv)
{
    /* argv: release, itvl_min, itvl_max, latency, timeout, settling */
    struct ble_gap_upd_params p = {0};
    p.itvl_min = atoi(argv[2]);
    p.itvl_max = atoi(argv[3]);
    p.latency = atoi(argv[4]);
    p.supervision_timeout = atoi(argv[5]);
    s_settling = atoi(argv[6]);
    int rc = argv[1][0] == '5' ? rx_l2cap_update_req_555(&p) : rx_l2cap_update_req_6x(&p);
    printf("%%d %%u %%u %%u %%u %%u\n", rc, p.itvl_min, p.itvl_max, p.latency,
           p.supervision_timeout, s_asked_latency);
    return 0;
}
"""


def compiler():
    # The one in $CC where that is set (release CI runs `make test CC=clang`,
    # which puts it in the environment), else the first that is here.
    names = ["cc", "gcc", "clang"]
    given = shlex.split(os.environ.get("CC", ""))
    if given:
        names.insert(0, given[0])
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    return None


def cut(text, start, end):
    """The text from the line that has `start` to the line before the one that has `end`."""
    a = text.index(start)
    a = text.rindex("\n", 0, a) + 1
    b = text.index(end, a)
    b = text.rindex("\n", 0, b) + 1
    return text[a:b]


def extract(text):
    """The handler's case and supervision_for, as nesp32 wrote them in nimble_hidh.c."""
    supervision = cut(text, "static uint16_t supervision_for(", "/* variables used for attribute discovery */")
    # The comment above supervision_for has nothing the compiler needs.
    case = cut(text, "case BLE_GAP_EVENT_L2CAP_UPDATE_REQ:", "case BLE_GAP_EVENT_MTU:")
    return supervision, case


def build(tmp_path, source_text, name="model"):
    cc = compiler()
    if cc is None:
        pytest.skip("no C compiler (cc, gcc or clang) here")
    supervision, case = extract(source_text)
    code = PRELUDE + supervision + MODEL % {"case": case}
    c = tmp_path / (name + ".c")
    c.write_text(code)
    exe = tmp_path / name
    done = subprocess.run([cc, "-O1", "-Wall", "-o", str(exe), str(c)],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    return str(exe)


def applied(exe, release, itvl_min, itvl_max, latency, timeout, settling=0):
    """What NimBLE of the release applies after the handler: rc, interval, latency, timeout, asked latency."""
    done = subprocess.run([exe, release, str(itvl_min), str(itvl_max), str(latency),
                           str(timeout), str(settling)], capture_output=True, text=True)
    assert done.returncode == 0, "the model failed (%s): %s" % (done.returncode, done.stderr)
    rc, lo, hi, latency, timeout, asked = (int(x) for x in done.stdout.split())
    return rc, lo, hi, latency, timeout, asked


def ms(t):
    return int(t * 1000 / 1250)


def expected_timeout(latency, itvl_max, timeout):
    """supervision_for's rule, worked out again here: twice (1 + latency) intervals, in 10 ms units."""
    least = (1 + latency) * itvl_max * 125 * 2 // 1000 + 1
    return max(timeout, min(3200, max(least, 0x0100)))


RELEASES = ["5.5.5", "6.0.3", "6.1.1"]


@pytest.fixture(scope="module")
def exe(tmp_path_factory):
    with open(SOURCE) as f:
        return build(tmp_path_factory.mktemp("l2cap"), f.read())


@pytest.mark.parametrize("release", RELEASES)
def test_a_short_interval_is_raised_to_what_nimble_initially_uses(exe, release):
    # A keyboard's ask: 7.5 to 15 ms, latency 20, timeout 2 s.
    rc, lo, hi, latency, timeout, _ = applied(exe, release, ms(7.5), ms(15), 20, 200)
    assert rc == 0
    assert (lo, hi) == (ms(30), ms(50))
    assert latency == 20
    assert timeout == expected_timeout(20, ms(50), 200) == 0x0100


@pytest.mark.parametrize("release", RELEASES)
def test_a_long_latency_gets_the_timeout_it_needs(exe, release):
    rc, lo, hi, latency, timeout, _ = applied(exe, release, ms(30), ms(50), 100, 300)
    assert rc == 0
    assert (lo, hi, latency) == (ms(30), ms(50), 100)
    assert timeout == expected_timeout(100, ms(50), 300) > 300


@pytest.mark.parametrize("release", RELEASES)
def test_a_raised_interval_gives_the_timeout_it_needs_not_the_asked_ones(exe, release):
    # 7.5 to 15 ms, latency 100, timeout 4 s is valid as asked: NimBLE's
    # ble_gap_validate_conn_params wants timeout * 4 > (1 + latency) * itvl_max
    # (10 ms and 1.25 ms units), and 400 * 4 > 101 * 12. Raised to 30 to 50 ms
    # (24 to 40) it needs 4 * timeout > 101 * 40 = 4040, so 1011 at least: a
    # timeout from the ask's interval (400) or from before the interval was
    # raised would be refused, and the keyboard sent a reject.
    assert applied(exe, release, ms(7.5), ms(15), 100, 400) == (0, ms(30), ms(50), 100, 1011, 0)
    assert expected_timeout(100, ms(50), 400) == 1011 and 4 * 1011 > 101 * ms(50) >= 4 * 1010


@pytest.mark.parametrize("release", RELEASES)
def test_a_slow_ask_is_left_as_it_is(exe, release):
    assert applied(exe, release, ms(60), ms(80), 4, 500) == (0, ms(60), ms(80), 4, 500, 0)


@pytest.mark.parametrize("release", RELEASES)
def test_while_setting_up_the_ask_is_accepted_and_its_latency_kept(exe, release):
    assert applied(exe, release, ms(7.5), ms(15), 20, 200, settling=1) == \
        (0, ms(7.5), ms(15), 20, 200, 20)


RAISE = (
    "        if (params->itvl_min < BLE_GAP_INITIAL_CONN_ITVL_MIN) {\n"
    "            params->itvl_min = BLE_GAP_INITIAL_CONN_ITVL_MIN;\n"
    "        }\n"
    "        if (params->itvl_max < BLE_GAP_INITIAL_CONN_ITVL_MAX) {\n"
    "            params->itvl_max = BLE_GAP_INITIAL_CONN_ITVL_MAX;\n"
    "        }\n")

# Changes to the handler that must be caught. Each gives the text it is in
# and what to put there.
MUTANTS = {
    # What nesp32 did on 5.5.5, and had until this was fixed: write to
    # peer_params whether or not NimBLE applies it.
    "peer_params only": (
        "event->conn_update_req.self_params != NULL\n"
        "            ? event->conn_update_req.self_params\n"
        "            : (struct ble_gap_upd_params *)event->conn_update_req.peer_params",
        "(struct ble_gap_upd_params *)event->conn_update_req.peer_params",
    ),
    # self_params only: NULL on 5.5.5.
    "self_params only": (
        "event->conn_update_req.self_params != NULL\n"
        "            ? event->conn_update_req.self_params\n"
        "            : (struct ble_gap_upd_params *)event->conn_update_req.peer_params",
        "event->conn_update_req.self_params",
    ),
    "interval not raised": (
        "params->itvl_max = BLE_GAP_INITIAL_CONN_ITVL_MAX;", "(void)0;"),
    "timeout not raised": (
        "params->supervision_timeout = least;", "(void)0;"),
    # The timeout worked out from the ask (peer_params, a copy on 6.x that
    # NimBLE does not apply) while the change is made to self_params: right
    # on 5.5, where they are one.
    "peerread": (
        "supervision_for(params->latency, params->itvl_max)",
        "supervision_for(event->conn_update_req.peer_params->latency,\n"
        "                                          event->conn_update_req.peer_params->itvl_max)"),
    # The timeout worked out before the interval is raised.
    "order2": (
        RAISE + "        uint16_t least = supervision_for(params->latency, params->itvl_max);\n",
        "        uint16_t least = supervision_for(params->latency, params->itvl_max);\n" + RAISE),
}


def test_the_handler_is_the_one_the_mutants_change():
    with open(SOURCE) as f:
        _, case = extract(f.read())
    for name, (old, _) in sorted(MUTANTS.items()):
        assert old in case, "the handler has no %r any more: update the mutant %s" % (old, name)


@pytest.mark.parametrize("mutant", sorted(MUTANTS))
def test_a_change_to_the_handler_is_caught(tmp_path, mutant):
    old, new = MUTANTS[mutant]
    with open(SOURCE) as f:
        text = f.read()
    a = text.index("case BLE_GAP_EVENT_L2CAP_UPDATE_REQ:")
    b = text.index("case BLE_GAP_EVENT_MTU:")
    mutated = text[:a] + text[a:b].replace(old, new) + text[b:]
    assert mutated != text, "mutant %s changed nothing" % mutant
    exe = build(tmp_path, mutated, "mutant")
    failures = 0
    for release in RELEASES:
        # (latency, timeout asked, what is applied: rc, interval, timeout)
        for latency, asked, want in ((20, 200, (0, ms(30), ms(50), 0x0100)),
                                     (100, 400, (0, ms(30), ms(50), 1011))):
            try:
                rc, lo, hi, _, timeout, _ = applied(exe, release, ms(7.5), ms(15), latency, asked)
            except AssertionError:  # it crashed (a NULL self_params)
                failures += 1
                continue
            if (rc, lo, hi, timeout) != want:
                failures += 1
    assert failures, "%s was not caught" % mutant
