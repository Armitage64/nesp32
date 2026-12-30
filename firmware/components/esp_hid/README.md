# esp_hid, with a fix to its NimBLE host

ESP-IDF's own `esp_hid` component, copied from ESP-IDF v5.5.5 so that it
takes the place of the one in ESP-IDF (a component of the project's has
the precedence). One file is not v5.5.5's: `src/nimble_hidh.c` is ESP-IDF
master's at commit 56f1ae2 ("fix(nimble): Fix nimble HID service
discovery", 2026-09-11), and that commit is the only difference.

In v5.5.5 (and in v6.0.3) the HID service's characteristics fall into the
Device Information service's branch and are passed over: a keyboard's
report map is never read, none of its reports is recorded, and none of
their notifications is turned on. The keyboard connects and pairs, and
nothing it types arrives (`firmware/main/keyboard.c`).

`src/nimble_hidh.c` has changes of nesp32's own too, each marked "nesp32:".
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
  supervision timeout that its latency needs, or, where that would be more
  than the 32 s a timeout can be (a latency of 319 or more at 50 ms), the
  most latency that 32 s is enough for, with 32 s: NimBLE (or, for a
  reply by the Link-Layer procedure, the controller) should refuse the rest.
  An ask whose timeout is too short for its latency is given the timeout it
  needs, not refused, where NimBLE passes it on. That is for an ask by L2CAP
  (`BLE_GAP_EVENT_L2CAP_UPDATE_REQ`) or by the Link-Layer procedure
  (`BLE_GAP_EVENT_CONN_UPDATE_REQ`). The change is written to `self_params`
  where NimBLE passes one (a Link-Layer ask in 5.5.5, 6.0.3 and 6.1.1, the
  releases read; an L2CAP ask in 6.0.3 and 6.1.1), else to `peer_params`
  (an L2CAP ask in 5.5.5, where `self_params` is NULL).
  `tests/test_firmware_l2cap_update.py` holds those three releases against
  models of NimBLE written from its sources; the Link-Layer procedure and a
  latency of 319 or more at 50 ms were not run on a keyboard (the MX Keys S
  asks by L2CAP).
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

Delete this directory once the ESP-IDF the firmware is built with has the
fix, keeping those changes.

When the firmware moves to a newer ESP-IDF, check the NimBLE behaviour that
those changes rely on, as a copy that compiles can still do nothing: the
update limit above, which writes the one NimBLE applies (`self_params`
where it is given, else `peer_params`), is what works in 6.1.1: written to
`peer_params` alone, as in 5.5.5, it does nothing for an L2CAP ask there.
