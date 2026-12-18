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

All three are modelled here, the real handler between them: its cases and
the functions they call are cut from nimble_hidh.c and compiled on the host
with a model of how NimBLE calls it and what it then applies, and whether it
then accepts that. Neither ESP-IDF nor a device is needed, and the test is
skipped where there is no C compiler. Mutants of the handler have to fail it.

What this cannot show is that a keyboard's request reaches the handler this
way on a device, or that NimBLE in 6.x acts on the parameters it is given:
for that see ble_gap.c and ble_l2cap_sig.c of each release, which the model
follows (quoted in the comments below).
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
static const char *TAG = "t";
static bool s_settling;
static uint16_t s_asked_latency;
"""

# How NimBLE calls the handler, and what it applies and accepts. The
# argument is the request, in and out.
#
# validate() is ble_gap_validate_conn_params, the same in all three: 5.5.5
# ble_gap.c:8971, 6.0.3 :10074 (adds min_ce_len <= max_ce_len, 0 in both
# here), 6.1.1 :10345. A timeout that is `<= (1 + latency) * itvl_max
# / 4` (C integer division, in 10 ms and 1.25 ms units) is refused; the timeout must be 10 to 3200, the latency at most 499.
#
# L2CAP: 5.5.5 ble_gap_rx_l2cap_update_req (ble_gap.c:3663) sets only
# peer_params, and ble_l2cap_sig_update_req_rx (ble_l2cap_sig.c:496) goes on,
# when the callback returns 0, to ble_gap_update_params(&params), which
# validates (ble_gap.c:9021) and refuses what fails. 6.0.3 (ble_gap.c:4293)
# and 6.1.1 (:4447) set self_params, a copy, too, and `*params = self_params`
# follows the callback; ble_l2cap_sig.c:502 goes on the same way.
#
# Link Layer: ble_gap_rx_param_req, 5.5.5 ble_gap.c:8907, 6.0.3 :9966, 6.1.1
# :10227, sets peer_params and self_params, both with the keyboard's values,
# and when the callback returns 0 sends self_params in the positive reply
# (ble_gap_tx_param_pos_reply, :8874/:9933/:10194), whatever it holds; the
# host does not validate it there, the controller does (the model's
# validate() stands for the controller). A non-zero return is a negative
# reply. 6.0.3 and 6.1.1 first defer the callback (BLE_DEFER_CONN_EVENTS)
# while the connection event is not yet delivered; that is not modelled.
MODEL = r"""
static bool validate(const struct ble_gap_upd_params *p)
{
    if (p->itvl_min > p->itvl_max) return false;
    if (p->itvl_min < 6 || p->itvl_max > 0x0c80) return false;
    if (p->latency > 0x01F3) return false;
    if (p->supervision_timeout <= (((1 + p->latency) * p->itvl_max) / 4)) return false;
    if (p->supervision_timeout < 0x000A || p->supervision_timeout > 0xC80) return false;
    return true;
}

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

/* The same in all three releases; what is sent is what is left in *params. */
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
     * itvl_max, latency, timeout, settling. stdout, a line each: whether it
     * is accepted (0, else the reply is a reject), then what is applied
     * (interval, latency, timeout), the latency kept, and whether the
     * request was valid as it was asked. */
    char rel[16], proc[16];
    unsigned lo, hi, lat, to, settling;
    while (scanf("%%15s %%15s %%u %%u %%u %%u %%u", rel, proc, &lo, &hi, &lat, &to, &settling) == 7) {
        struct ble_gap_upd_params p = {0};
        p.itvl_min = lo; p.itvl_max = hi; p.latency = lat; p.supervision_timeout = to;
        s_settling = settling;
        s_asked_latency = 0;
        bool asked_valid = validate(&p);
        int out = 0;
        if (strcmp(proc, "ll") == 0) {
            out = rx_param_req(&p);
            if (out == 0 && !validate(&p)) out = 100;   /* the controller refuses */
        } else {
            int rc = rel[0] == '5' ? rx_l2cap_update_req_555(&p) : rx_l2cap_update_req_6x(&p);
            out = rc;
            if (rc == 0 && !validate(&p)) out = 100;    /* ble_gap_update_params refuses */
        }
        printf("%%d %%u %%u %%u %%u %%u %%d\n", out, p.itvl_min, p.itvl_max, p.latency,
               p.supervision_timeout, s_asked_latency, asked_valid);
    }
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
    done = subprocess.run([cc, "-O1"] + flags + ["-o", str(exe), str(c)],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    return str(exe)


RELEASES = ["5.5.5", "6.0.3", "6.1.1"]
PROCEDURES = ["l2cap", "ll"]
ACCEPTED = 0


def run(exe, cases):
    """What the model applies for each (release, procedure, itvl_min, itvl_max, latency, timeout, settling).

    Each answer is (outcome, itvl_min, itvl_max, latency, timeout, asked latency kept,
    valid as asked); outcome 0 is an update that is accepted and applied.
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
    """NimBLE's ble_gap_validate_conn_params, written again here (the same in 5.5.5, 6.0.3 and 6.1.1)."""
    return (6 <= lo <= hi <= 0x0C80 and latency <= 0x01F3
            and timeout > (1 + latency) * hi // 4 and 10 <= timeout <= 0x0C80)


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
    out = applied(exe, release, procedure, ms(30), ms(50), 100, 300)
    # 4 * timeout must be above 101 * 40: 1011 at least.
    assert out[:5] == (ACCEPTED, ms(30), ms(50), 100, 1011)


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
        outcome, glo, ghi, glat, gto, _, was_valid = out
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
        assert out == (ACCEPTED, case[2], case[3], case[4], case[5], case[4], 1), case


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
    done = subprocess.run([cc, "-O1", "-w", "-o", exe, str(c)],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    cases = [(itvl, latency) for itvl in (6, 12, 24, 39, 40, 41, 64, 80, 127, 128, 1000, 3199, 3200)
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


def test_the_battery_is_right_for_the_handler_as_it_is(exe):
    cases = battery()
    for case, out in zip(cases, run(exe, cases)):
        rel, proc, lo, hi, lat, to, settling = case
        if settling:
            assert out[:5] == (ACCEPTED, lo, hi, lat, to), case
        else:
            assert (out[0], out[1:5]) == (ACCEPTED, expected(lo, hi, lat, to)), case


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
        rel, proc, lo, hi, lat, to, settling = case
        if settling:
            want = (ACCEPTED, lo, hi, lat, to)
        else:
            want = (ACCEPTED,) + expected(lo, hi, lat, to)
        if out[:5] != want:
            caught = True
    assert caught, "%s was not caught" % mutant
