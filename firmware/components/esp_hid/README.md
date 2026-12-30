# esp_hid, with nesp32's changes to its NimBLE host

ESP-IDF's own `esp_hid` component, copied from ESP-IDF v6.1.1 so that it
takes the place of the one in ESP-IDF (a component of the project's has
the precedence). Two files differ from v6.1.1's, by the changes below:
`src/nimble_hidh.c`, and `include/esp_hidh_nimble.h`, which has three
declarations more. `test_apps` is left out.

Until v6.1.1 the copy was v5.5.5's with ESP-IDF master's `nimble_hidh.c`
from commit 56f1ae2 ("fix(nimble): Fix nimble HID service discovery",
2026-09-11). In v5.5.5 and v6.0.3 the HID service's characteristics fall
into the Device Information service's branch and are passed over: a
keyboard's report map is never read, none of its reports is recorded, and
none of their notifications is turned on. The keyboard connects and
pairs, and nothing it types arrives (`firmware/main/keyboard.c`). v6.1.1
has that fix, and its `esp_hid_common.c` checks a report map's sizes and
counts for overflow, where v5.5.5's did not.

`src/nimble_hidh.c` has changes of nesp32's own, each marked "nesp32:".
Most are since Wi-Fi shares the radio with Bluetooth:

- A paired keyboard that is asleep is looked for only part of the time
  (`esp_ble_hidh_nesp_looking`: `firmware/main/keyboard.c` asks for half
  the time for 10 s after Bluetooth turns on, then 10%), where NimBLE's own
  parameters look all the time. One being paired is looked for all the
  time (at 10% an MX Keys S was missed half the time, and the pairing
  failed), for 5 s: one that has not connected by then has failed.
- A connection to a keyboard being paired is made at 30 to 50 ms, and
  asks for 7.5 to 15 ms at once; one to a keyboard paired is made at 7.5
  to 15 ms. That is for reading the keyboard's services (some hundred reads and writes, each
  an interval or two), and goes back to 30 to 50 ms, with the latency the
  keyboard asked for, once its reports are on. A keyboard that asks for a
  shorter interval than that after then has 30 to 50 ms, and the
  supervision timeout that its latency needs, if it asks by L2CAP
  (`BLE_GAP_EVENT_L2CAP_UPDATE_REQ`): that is written to `self_params` where
  NimBLE passes one (ESP-IDF 6), else to `peer_params` (5.5, where
  `self_params` is NULL). `tests/test_firmware_l2cap_update.py` holds both.
- A keyboard's reports are turned on only once the link is encrypted: one
  pairing for the first time may finish after its services are read. A
  TECKNET keyboard types nothing on that connection even so, and
  `firmware/main/keyboard.c` connects to one again once it is paired, but
  for a Logitech one, which then sleeps until a key is pressed.
- A paired keyboard's layout (its report maps, its reports and their
  handles, its names and IDs) is given as bytes to keep
  (`esp_ble_hidh_nesp_layout`), and one kept is given back
  (`esp_ble_hidh_nesp_use_layout`): the keyboard is then opened with no
  reading of its services, which took an MX Keys S 3.3 to 3.5 s: its
  keys were then on 1.2 to 1.4 s after it connected, where they had been
  3.8 s.
  `firmware/main/keyboard.c` keeps it in NVS from the pairing, and forgets
  it with the keyboard. A bonded keyboard keeps its handles; one whose
  firmware is updated may not, and is paired again.
- The log says how long each step of a connection took: looking for the
  keyboard, reading its services, and turning its reports on.

Delete this directory if ESP-IDF's own NimBLE HID host comes to do what
those changes do. When the firmware moves to a newer ESP-IDF, copy that
version's `esp_hid` here and carry over the changes marked "nesp32:" in
`src/nimble_hidh.c`, and the three declarations and their comments added
to `include/esp_hidh_nimble.h`. Then check the NimBLE behaviour that those
changes rely on, as a copy that compiles can still do nothing: the update
limit above, written to `peer_params` as in 5.5, did nothing in 6.1.1.
