"""The Stick's firmware on a computer (host/nesp_host.c), from Python.

    stick = Stick(port)         port: read() -> bytes or None, write(bytes)
    stick.poll()                call often: answers the console if it asked

The link and the services are the firmware's own C, built for this machine
by `make host`; only the hardware under them is a stand-in, which the
caller sets (set_wifi, scan_add, ...) and looks into (joins, password, ...).
frame() and parse() are the console's side of a frame, for tests that have
no console.
"""

import ctypes
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.environ.get("NESP_BUILD", os.path.join(HERE, "..", "build"))
sys.path.insert(0, BUILD)

import nesp_proto as proto  # noqa: E402

LIBRARY = "libnesp_host.dylib" if sys.platform == "darwin" else "libnesp_host.so"

_u8p = ctypes.POINTER(ctypes.c_uint8)
# What the firmware asks of the line with framing off (nesp_hal_t's line_*).
_RATE = ctypes.CFUNCTYPE(None, ctypes.c_uint8)
_WRITE = ctypes.CFUNCTYPE(ctypes.c_size_t, _u8p, ctypes.c_size_t)
_IDLE = ctypes.CFUNCTYPE(ctypes.c_bool)
_lib = None
FILE_NAME = 64                  # a kept file's name, with its 0 (nesp_services.h)


def library():
    global _lib
    if _lib is None:
        lib = ctypes.CDLL(os.path.join(BUILD, LIBRARY))
        lib.host_new.restype = ctypes.c_void_p
        lib.host_free.argtypes = [ctypes.c_void_p]
        lib.host_feed.restype = ctypes.c_size_t
        lib.host_feed.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, _u8p]
        lib.host_gap.restype = ctypes.c_bool
        lib.host_gap.argtypes = [ctypes.c_void_p]
        lib.host_region.restype = ctypes.c_uint8
        lib.host_region.argtypes = [ctypes.c_void_p]
        lib.host_settled.restype = ctypes.c_bool
        lib.host_settled.argtypes = [ctypes.c_void_p]
        lib.host_set_region.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_event.argtypes = [ctypes.c_void_p, ctypes.c_uint8, ctypes.c_uint8]
        lib.host_note_turnaround.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        lib.host_set_wifi.argtypes = [ctypes.c_void_p, ctypes.c_uint8, ctypes.c_uint8,
                                      ctypes.c_int8, ctypes.c_char_p]
        lib.host_set_saved.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint8]
        lib.host_set_battery.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_set_drive.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_drive.restype = ctypes.c_uint8
        lib.host_drive.argtypes = [ctypes.c_void_p]
        lib.host_drive_stops.restype = ctypes.c_uint32
        lib.host_drive_stops.argtypes = [ctypes.c_void_p]
        lib.host_set_screen.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_screen.restype = ctypes.c_uint8
        lib.host_screen.argtypes = [ctypes.c_void_p]
        lib.host_set_time.argtypes = [ctypes.c_void_p, ctypes.c_bool, ctypes.c_uint32]
        lib.host_scan_clear.argtypes = [ctypes.c_void_p]
        lib.host_scan_add.restype = ctypes.c_bool
        lib.host_scan_add.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint8,
                                      ctypes.c_int8, ctypes.c_uint8, ctypes.c_uint8]
        lib.host_scan_finish.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        for name in ("host_kbd_absent", "host_kbd_found_clear"):
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_kbd_set_state.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_kbd_set_paired.restype = ctypes.c_bool
        lib.host_kbd_set_paired.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint8]
        lib.host_kbd_found_add.restype = ctypes.c_bool
        lib.host_kbd_found_add.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint8,
                                           ctypes.c_int8]
        lib.host_kbd_type.restype = ctypes.c_bool
        lib.host_kbd_type.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_term_feed.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_term_feed.restype = ctypes.c_size_t
        lib.host_term_demo.argtypes = [ctypes.c_void_p, ctypes.c_uint16]
        lib.host_term_emulation.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_term_settings_keeps.restype = ctypes.c_uint32
        lib.host_term_settings_keeps.argtypes = [ctypes.c_void_p]
        lib.host_term_settings_copy.restype = ctypes.c_bool
        lib.host_term_settings_copy.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
        lib.host_term_settings_first.argtypes = [ctypes.c_void_p, ctypes.c_bool]
        lib.host_term_settings_get.restype = ctypes.c_int
        lib.host_term_settings_get.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_term_settings_set.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_term_menu_on.restype = ctypes.c_bool
        lib.host_term_menu_on.argtypes = [ctypes.c_void_p]
        lib.host_term_connect.restype = ctypes.c_bool
        lib.host_term_connect.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint16,
                                          ctypes.c_uint8]
        lib.host_term_connect_ssh.restype = ctypes.c_bool
        lib.host_term_connect_ssh.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint16,
                                              ctypes.c_char_p, ctypes.c_char_p]
        lib.host_ssh_ask.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_bool]
        lib.host_ssh_answers.restype = ctypes.c_size_t
        lib.host_ssh_answers.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_ssh_able.argtypes = [ctypes.c_void_p, ctypes.c_bool]
        lib.host_ssh_opens.restype = ctypes.c_uint32
        lib.host_ssh_opens.argtypes = [ctypes.c_void_p]
        lib.host_ssh_login.restype = ctypes.c_size_t
        lib.host_ssh_login.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_ssh_set_key.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_ssh_resizes.restype = ctypes.c_uint32
        lib.host_ssh_resizes.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint8),
                                         ctypes.POINTER(ctypes.c_uint8)]
        lib.host_term_hang_up.argtypes = [ctypes.c_void_p]
        lib.host_term_link.restype = ctypes.c_uint8
        lib.host_term_link.argtypes = [ctypes.c_void_p]
        lib.host_term_screen.restype = ctypes.c_bool
        lib.host_term_screen.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]
        lib.host_term_slowest.restype = ctypes.c_size_t
        lib.host_term_slowest.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t]
        lib.host_term_colours.restype = ctypes.c_bool
        lib.host_term_colours.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_term_wide.restype = ctypes.c_bool
        lib.host_term_wide.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                                       ctypes.c_char_p]
        lib.host_term_petscii_key.restype = ctypes.c_uint8
        lib.host_term_petscii_key.argtypes = [ctypes.c_uint8, ctypes.c_bool, ctypes.c_bool]
        for name in ("host_kbd_state", "host_kbd_pair_index"):
            getattr(lib, name).restype = ctypes.c_uint8
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_kbd_on.restype = ctypes.c_bool
        lib.host_kbd_on.argtypes = [ctypes.c_void_p]
        for name in ("host_kbd_enables", "host_kbd_disables", "host_kbd_scans", "host_kbd_pairs",
                     "host_kbd_forgets"):
            getattr(lib, name).restype = ctypes.c_uint32
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_kbd_unread.restype = ctypes.c_size_t
        lib.host_kbd_unread.argtypes = [ctypes.c_void_p]
        lib.host_files_absent.argtypes = [ctypes.c_void_p]
        lib.host_drop_service.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_file_put.restype = ctypes.c_bool
        lib.host_file_put.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                                      ctypes.c_size_t]
        lib.host_file_size.restype = ctypes.c_long
        lib.host_file_size.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_file_get.restype = ctypes.c_size_t
        lib.host_file_get.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                                      ctypes.c_size_t]
        lib.host_file_count.restype = ctypes.c_uint16
        lib.host_file_count.argtypes = [ctypes.c_void_p]
        lib.host_file_name.argtypes = [ctypes.c_void_p, ctypes.c_uint16, ctypes.c_char_p]
        lib.host_file_writes.restype = ctypes.c_uint32
        lib.host_file_writes.argtypes = [ctypes.c_void_p]
        lib.host_files_fail.argtypes = [ctypes.c_void_p, ctypes.c_bool]
        for name in ("host_scan_state", "host_wifi_state", "host_app_version"):
            getattr(lib, name).restype = ctypes.c_uint8
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        for name in ("host_scans", "host_joins", "host_forgets", "host_hellos"):
            getattr(lib, name).restype = ctypes.c_uint32
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        for name in ("host_joined_name", "host_joined_password"):
            getattr(lib, name).restype = ctypes.c_uint8
            getattr(lib, name).argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_app.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_active.restype = ctypes.c_bool
        lib.host_active.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_counter.restype = ctypes.c_uint32
        lib.host_counter.argtypes = [ctypes.c_void_p, ctypes.c_int]
        for name in ("host_fetches", "host_fetch_stops", "host_fetch_id", "host_allocated"):
            getattr(lib, name).restype = ctypes.c_uint32
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_fetching.restype = ctypes.c_bool
        lib.host_fetching.argtypes = [ctypes.c_void_p]
        for name in ("host_fetch_url", "host_fetch_agent"):
            getattr(lib, name).restype = ctypes.c_char_p
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_set_fetch_refused.argtypes = [ctypes.c_void_p, ctypes.c_bool]
        lib.host_set_alloc_most.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        lib.host_fetch_body.restype = ctypes.c_bool
        lib.host_fetch_body.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p,
                                        ctypes.c_size_t]
        lib.host_fetch_done.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_bool,
                                        ctypes.c_char_p]
        lib.host_fetch_wants_icy.restype = ctypes.c_bool
        lib.host_fetch_wants_icy.argtypes = [ctypes.c_void_p]
        lib.host_fetch_icy.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]
        lib.host_fetch_wants_head.restype = ctypes.c_bool
        lib.host_fetch_wants_head.argtypes = [ctypes.c_void_p]
        lib.host_fetch_head.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint16,
                                        ctypes.c_char_p, ctypes.c_uint32]
        lib.host_to_ascii.restype = ctypes.c_int
        lib.host_to_ascii.argtypes = [ctypes.c_uint32, ctypes.c_char_p]
        lib.host_vgm_to_jbs.restype = ctypes.c_size_t
        lib.host_vgm_to_jbs.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p,
                                        ctypes.c_char_p, ctypes.c_size_t]
        lib.host_nsf_frames.restype = ctypes.c_size_t
        lib.host_nsf_frames.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint8,
                                        ctypes.c_uint32, ctypes.c_char_p, ctypes.c_size_t,
                                        ctypes.POINTER(ctypes.c_uint8)]
        lib.host_nsf_to_jbs.restype = ctypes.c_size_t
        lib.host_nsf_to_jbs.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint8,
                                        ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p,
                                        ctypes.c_char_p, ctypes.c_size_t,
                                        ctypes.POINTER(ctypes.c_uint8)]
        lib.host_nsf_track_end.restype = ctypes.c_uint32
        lib.host_nsf_track_end.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint8,
                                           ctypes.c_uint32, ctypes.c_uint32,
                                           ctypes.POINTER(ctypes.c_uint8)]
        lib.host_nsf_frames_of.restype = ctypes.c_uint32
        lib.host_nsf_frames_of.argtypes = [ctypes.c_int64]
        lib.host_nsf_tracks.restype = ctypes.c_size_t
        lib.host_nsf_tracks.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_size_t,
                                        ctypes.c_void_p, ctypes.c_size_t]
        lib.host_nsf_track_size.restype = ctypes.c_size_t
        lib.host_track_add_nsf.restype = ctypes.c_bool
        lib.host_track_add_nsf.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t,
                                           ctypes.c_uint8, ctypes.c_uint32, ctypes.c_uint32,
                                           ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint8)]
        lib.host_nsf_made.restype = ctypes.c_size_t
        lib.host_nsf_made.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint8,
                                      ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p,
                                      ctypes.c_size_t, ctypes.c_uint32, ctypes.c_char_p,
                                      ctypes.c_size_t, ctypes.POINTER(ctypes.c_uint8),
                                      ctypes.c_bool]
        lib.host_inflate.restype = ctypes.c_size_t
        lib.host_inflate.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p,
                                     ctypes.c_size_t]
        lib.host_zip_count.restype = ctypes.c_size_t
        lib.host_zip_count.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        lib.host_zip_entry.restype = ctypes.c_bool
        lib.host_zip_entry.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_size_t,
                                       ctypes.c_char_p, ctypes.c_size_t,
                                       ctypes.POINTER(ctypes.c_uint16),
                                       ctypes.POINTER(ctypes.c_uint32),
                                       ctypes.POINTER(ctypes.c_uint32),
                                       ctypes.POINTER(ctypes.c_bool)]
        lib.host_zip_unpack.restype = ctypes.c_bool
        lib.host_zip_unpack.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_size_t,
                                        ctypes.c_char_p, ctypes.c_size_t]
        lib.host_zophar_page.restype = ctypes.c_size_t
        lib.host_zophar_page.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_size_t,
                                         ctypes.c_char_p, ctypes.c_size_t]
        for name in ("host_zophar_search_url",):
            getattr(lib, name).restype = ctypes.c_size_t
            getattr(lib, name).argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p,
                                           ctypes.c_size_t]
        lib.host_zophar_page_url.restype = ctypes.c_size_t
        lib.host_zophar_page_url.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_zophar_init.restype = ctypes.c_bool
        lib.host_zophar_init.argtypes = [ctypes.c_void_p]
        lib.host_zophar_search.restype = ctypes.c_bool
        lib.host_zophar_search.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_zophar_open.restype = ctypes.c_bool
        lib.host_zophar_open.argtypes = [ctypes.c_void_p, ctypes.c_uint16]
        lib.host_zophar_tick.argtypes = [ctypes.c_void_p]
        lib.host_zophar_state.restype = ctypes.c_uint8
        lib.host_zophar_state.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_zophar_games.restype = ctypes.c_uint16
        lib.host_zophar_games.argtypes = [ctypes.c_void_p]
        lib.host_zophar_game.restype = ctypes.c_bool
        lib.host_zophar_game.argtypes = [ctypes.c_void_p, ctypes.c_uint16, ctypes.c_void_p]
        lib.host_zophar_game_size.restype = ctypes.c_size_t
        lib.host_zophar_take.restype = ctypes.c_size_t
        lib.host_zophar_take.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t,
                                         ctypes.c_void_p, ctypes.c_size_t,
                                         ctypes.POINTER(ctypes.c_uint16)]
        lib.host_make_frames.restype = ctypes.c_uint32
        lib.host_make_frames.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_bool]
        lib.host_wiki_url.restype = ctypes.c_size_t
        lib.host_wiki_url.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p,
                                      ctypes.c_size_t]
        lib.host_wrap_new.restype = ctypes.c_void_p
        lib.host_wrap_new.argtypes = [ctypes.c_uint8]
        lib.host_wrap_free.argtypes = [ctypes.c_void_p]
        for name in ("host_wrap_title", "host_wrap_put"):
            getattr(lib, name).argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_wrap_close.argtypes = [ctypes.c_void_p]
        for name in ("host_wrap_count", "host_wrap_held"):
            getattr(lib, name).restype = ctypes.c_size_t
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_wrap_lines.restype = ctypes.c_void_p
        lib.host_wrap_lines.argtypes = [ctypes.c_void_p]
        lib.host_extract_new.restype = ctypes.c_void_p
        lib.host_extract_free.argtypes = [ctypes.c_void_p]
        lib.host_extract_feed.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_extract_titles.restype = ctypes.c_int
        lib.host_extract_titles.argtypes = [ctypes.c_void_p]
        lib.host_extract_title.restype = ctypes.c_size_t
        lib.host_extract_title.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_extract_text_len.restype = ctypes.c_size_t
        lib.host_extract_text_len.argtypes = [ctypes.c_void_p]
        lib.host_extract_text.restype = ctypes.c_void_p
        lib.host_extract_text.argtypes = [ctypes.c_void_p]
        for name in ("host_extract_found", "host_extract_done"):
            getattr(lib, name).restype = ctypes.c_bool
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_tick.restype = ctypes.c_bool
        lib.host_tick.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        lib.host_set_line.argtypes = [ctypes.c_void_p, _RATE, _WRITE, _IDLE]
        lib.host_track_add.restype = ctypes.c_bool
        lib.host_track_add.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_track_name.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_track_name.restype = None
        lib.host_work_hold.argtypes = [ctypes.c_void_p, ctypes.c_bool]
        lib.host_work_hold.restype = None
        lib.host_track_cut.argtypes = [ctypes.c_void_p, ctypes.c_uint16, ctypes.c_size_t]
        lib.host_juke_set.argtypes = [ctypes.c_void_p, ctypes.c_uint8, ctypes.c_bool]
        for name in ("host_track_reads", "host_juke_resent", "host_juke_underruns",
                     "host_tuner_held", "host_tuner_dropped", "host_tuner_dry",
                     "host_tuner_page", "host_make_begins", "host_make_stops"):
            getattr(lib, name).restype = ctypes.c_uint32
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_make_state.restype = ctypes.c_uint8
        lib.host_make_state.argtypes = [ctypes.c_void_p]
        lib.host_tuner_turn.restype = None
        lib.host_tuner_turn.argtypes = [ctypes.c_void_p]
        lib.host_watched.restype = ctypes.c_char_p
        lib.host_watched.argtypes = [ctypes.c_void_p]
        lib.host_watched_back.restype = ctypes.c_char_p
        lib.host_watch_count.restype = ctypes.c_uint32
        lib.host_peer_dump.restype = None
        lib.host_peer_dump.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_watch_count.argtypes = [ctypes.c_void_p]
        lib.host_watched_back.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        lib.host_shown.restype = ctypes.c_char_p
        lib.host_shown.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_juke_index.restype = ctypes.c_uint16
        lib.host_juke_index.argtypes = [ctypes.c_void_p]
        lib.host_raw_state.restype = ctypes.c_uint8
        lib.host_raw_state.argtypes = [ctypes.c_void_p]
        for name in ("host_conn", "host_peer_lobby"):
            getattr(lib, name).restype = ctypes.c_uint8
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_conn_port.restype = ctypes.c_uint16
        lib.host_conn_port.argtypes = [ctypes.c_void_p]
        lib.host_conn_target.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_conn_set.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_conn_refuse.argtypes = [ctypes.c_void_p, ctypes.c_bool]
        lib.host_conn_room.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        for name in ("host_listens", "host_calls", "host_closes", "host_keeps",
                     "host_peer_requests", "host_peer_repeats"):
            getattr(lib, name).restype = ctypes.c_uint32
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        for name in ("host_meets", "host_punches"):
            getattr(lib, name).restype = ctypes.c_uint32
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_set_candidates.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint8]
        lib.host_punch.restype = ctypes.c_uint8
        lib.host_punch.argtypes = [ctypes.c_void_p, ctypes.c_char_p,
                                   ctypes.POINTER(ctypes.c_bool), ctypes.POINTER(ctypes.c_uint32)]
        lib.host_set_rendezvous.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_conn_take.restype = ctypes.c_size_t
        lib.host_conn_take.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_conn_give.restype = ctypes.c_size_t
        lib.host_tcp.restype = ctypes.c_uint8
        lib.host_tcp.argtypes = [ctypes.c_void_p]
        lib.host_tcp_set.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
        lib.host_tcp_target.restype = ctypes.c_uint16
        lib.host_tcp_target.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_tcp_opens.restype = ctypes.c_uint32
        lib.host_tcp_opens.argtypes = [ctypes.c_void_p]
        lib.host_tcp_take.restype = ctypes.c_size_t
        lib.host_tcp_take.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_tcp_give.restype = ctypes.c_size_t
        lib.host_tcp_give.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_conn_give.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_set_last.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_conn_rtt.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        lib.host_conn_took.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]
        lib.host_arq_rtt_count.restype = ctypes.c_uint32
        lib.host_arq_rtt_count.argtypes = [ctypes.c_void_p]
        lib.host_notes.restype = ctypes.c_uint32
        lib.host_notes.argtypes = [ctypes.c_void_p]
        lib.host_note_take.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_note_give.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_arq_new.restype = ctypes.c_void_p
        lib.host_arq_new.argtypes = [ctypes.c_uint32]
        lib.host_arq_free.argtypes = [ctypes.c_void_p]
        lib.host_arq_write.restype = ctypes.c_size_t
        lib.host_arq_write.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_arq_read.restype = ctypes.c_size_t
        lib.host_arq_read.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        lib.host_arq_due.restype = ctypes.c_bool
        lib.host_arq_due.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        lib.host_arq_packet.restype = ctypes.c_size_t
        lib.host_arq_packet.argtypes = [ctypes.c_void_p, ctypes.c_uint8, ctypes.c_uint32,
                                        ctypes.c_char_p]
        lib.host_arq_take.restype = ctypes.c_int
        lib.host_arq_take.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p,
                                      ctypes.c_size_t]
        for name in ("host_arq_rtt", "host_arq_rtt_last", "host_arq_rtt_least"):
            getattr(lib, name).restype = ctypes.c_uint32
            getattr(lib, name).argtypes = [ctypes.c_void_p]
        lib.host_arq_last_at.restype = ctypes.c_uint32
        lib.host_arq_last_at.argtypes = [ctypes.c_void_p]
        lib.host_arq_unsaid.restype = ctypes.c_uint16
        lib.host_arq_unsaid.argtypes = [ctypes.c_void_p]
        lib.host_arq_note.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_arq_noted.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.nesp_stun_request.restype = ctypes.c_size_t
        lib.nesp_stun_request.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
        lib.nesp_stun_mapped.restype = ctypes.c_bool
        lib.nesp_stun_mapped.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p,
                                         ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint16)]
        lib.host_set_airport.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32,
                                         ctypes.c_int32]
        lib.host_airport.restype = ctypes.c_bool
        lib.host_airport.argtypes = [ctypes.c_void_p, ctypes.c_char_p,
                                     ctypes.POINTER(ctypes.c_int32)]
        lib.host_airport_keeps.restype = ctypes.c_uint32
        lib.host_airport_keeps.argtypes = [ctypes.c_void_p]
        lib.host_set_place.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_place.restype = ctypes.c_bool
        lib.host_place.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_place_size.restype = ctypes.c_size_t
        lib.host_place_keeps.restype = ctypes.c_uint32
        lib.host_place_keeps.argtypes = [ctypes.c_void_p]
        lib.host_kept_dump.restype = ctypes.c_bool
        lib.host_kept_dump.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32),
                                       ctypes.POINTER(ctypes.c_uint32), ctypes.c_char_p,
                                       ctypes.POINTER(ctypes.c_uint8), ctypes.c_char_p,
                                       ctypes.c_char_p]
        lib.host_set_kept_dump.restype = None
        lib.host_set_kept_dump.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                                           ctypes.c_char_p, ctypes.c_uint8, ctypes.c_char_p,
                                           ctypes.c_char_p]
        lib.host_dump_keeps.restype = ctypes.c_uint32
        lib.host_dump_keeps.argtypes = [ctypes.c_void_p]
        lib.host_set_favorites.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint8]
        lib.host_favorites.restype = ctypes.c_int
        lib.host_favorites.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_favorites_keeps.restype = ctypes.c_uint32
        lib.host_favorites_keeps.argtypes = [ctypes.c_void_p]
        lib.host_last.restype = ctypes.c_bool
        lib.host_last.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        lib.host_checks.argtypes = [ctypes.c_char_p, ctypes.c_size_t, _u8p]
        lib.host_pattern.argtypes = [ctypes.c_uint16, _u8p, ctypes.c_size_t]
        _lib = lib
    return _lib


def crc16(data):
    """CRC-16/CCITT-FALSE, a bit at a time: Python's own, so that the tests
    hold the firmware's and the console's to something."""
    crc = proto.NESP_CRC_INIT
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ proto.NESP_CRC_POLY) if crc & 0x8000 else crc << 1
        crc &= 0xFFFF
    return crc


def checks(data):
    """The two check bytes of a frame's bytes after its marker: their CRC,
    high byte first."""
    crc = crc16(data)
    return bytes((crc >> 8, crc & 0xFF))


def frame(svc, op, seq, payload=b""):
    """A request as the console sends it."""
    body = bytes((svc, op, seq, len(payload))) + bytes(payload)
    return bytes((proto.NESP_REQUEST_MARKER,)) + body + checks(body)


def reply_frame(svc, status, seq, payload=b""):
    """A reply as the Stick sends it."""
    body = bytes((svc, status, seq, len(payload))) + bytes(payload)
    return bytes((proto.NESP_REPLY_MARKER,)) + body + checks(body)


def short_frame(count, data=b""):
    """A short request as the console sends it: two bytes of data if its
    count is under 2, and three if not."""
    length = 2 if count < 2 else 3
    body = bytes((proto.NESP_SHORT_REQUEST | count,)) + bytes(data)[:length].ljust(length, b"\0")
    return body + checks(body)


def parse_short(data, request):
    """A short reply's bytes as (count, its data). Its CRC begins with the
    first byte of data of the request it answers. Raises if they are not
    one whole good one."""
    data = bytes(data)
    if (len(data) not in (4, 5) or data[0] & proto.NESP_SHORT_MARK != proto.NESP_SHORT_REPLY
            or checks(request[1:2] + data[:-2]) != data[-2:]):
        raise ValueError("not a short reply: %r" % data)
    return data[0] & ~proto.NESP_SHORT_MARK & 0xFF, data[1:-2]


class Reply:
    def __init__(self, svc, status, seq, payload):
        self.svc = svc
        self.status = status & ~proto.NESP_ST_ATTENTION
        self.attention = bool(status & proto.NESP_ST_ATTENTION)
        self.seq = seq
        self.payload = payload

    @property
    def ok(self):
        return self.status == proto.NESP_ST_OK

    def __repr__(self):
        return "Reply(svc=%d, status=0x%02X, seq=%d, payload=%r)" % (
            self.svc, self.status, self.seq, self.payload)


def parse(data):
    """A reply's bytes as a Reply. Raises if they are not one whole good
    frame."""
    data = bytes(data)
    if len(data) < proto.NESP_OVERHEAD or data[0] != proto.NESP_REPLY_MARKER:
        raise ValueError("not a reply: %r" % data)
    length = data[4]
    if len(data) != proto.NESP_OVERHEAD + length:
        raise ValueError("a reply of the wrong length: %r" % data)
    if checks(data[1:-2]) != data[-2:]:
        raise ValueError("a reply with bad check bytes: %r" % data)
    return Reply(data[1], data[2], data[3], data[5:5 + length])


# How a nesp32's connection to another stands (nesp_services.h's NESP_CONN_*).
(CONN_NONE, CONN_LISTENING, CONN_CALLING, CONN_ANSWERED, CONN_CALLED, CONN_FAILED,
 CONN_LOST, CONN_MEETING, CONN_MET) = range(9)
CONN_UP = (CONN_ANSWERED, CONN_CALLED)


class Line:
    """The line with framing off, for a nesp32 that has none: it keeps what
    a run of RAW's did with it.

        period      the UART's rate now, in CPU cycles a bit
        rates       every rate it was set to, in order
        sent        the bytes written, as they were
        room        if not None, the most the UART takes at one write
        busy        True: not everything written has left yet
    """

    def __init__(self):
        self.period = proto.NESP_PERIOD
        self.rates = []
        self.sent = bytearray()
        self.room = None
        self.busy = False

    def line_rate(self, period):
        self.period = period
        self.rates.append(period)

    def line_write(self, data):
        count = len(data) if self.room is None else min(len(data), self.room)
        self.sent += data[:count]
        return count

    def line_idle(self):
        return not self.busy


class Stick:
    """port, if given, has read() and write(). It may also be the line with
    framing off (line_rate, line_write, line_idle, as Line has them) and a
    clock (now_ms); without those the nesp32 has a Line of its own, `line`,
    and tick() is the caller's to call."""

    def __init__(self, port=None):
        self.port = port
        self._lib = library()
        self._host = ctypes.c_void_p(self._lib.host_new())
        self._out = (ctypes.c_uint8 * proto.NESP_FRAME_MAX)()
        self._seq = 0
        self.line = port if hasattr(port, "line_rate") else Line()
        line = self.line
        # Kept, or ctypes lets go of them while the library still calls.
        self._line = (_RATE(lambda period: line.line_rate(period)),
                      _WRITE(lambda data, count: line.line_write(bytes(data[:count]))),
                      _IDLE(lambda: line.line_idle()))
        self._lib.host_set_line(self._host, *self._line)

    def __del__(self):
        if getattr(self, "_host", None):
            # Its services are stopped as it goes, and one of them may give
            # the line back: not to a port that is itself being let go of.
            self._lib.host_set_line(self._host, _RATE(), _WRITE(), _IDLE())
            self._lib.host_free(self._host)
            self._host = None

    # --- the link ---------------------------------------------------------------

    def feed(self, data):
        """Bytes from the console. Returns the reply's bytes, b"" for none."""
        data = bytes(data)
        count = self._lib.host_feed(self._host, data, len(data), self._out)
        return bytes(self._out[:count])

    def poll(self):
        """Answer the console if it has asked, and let the services do what
        they do between requests, if the port has a clock. True if a reply
        went out."""
        heard = self.port.read()
        if heard and hasattr(self.port, "now_ms"):
            # The line quiet since the last byte, as the nesp32's link task
            # sees it (firmware/main/link.c): no short request spans that.
            now = self.port.now_ms()
            if now - getattr(self, "_heard_ms", now) >= proto.NESP_LINK_GAP_US / 1000.0:
                if self.gap():
                    heard = b""     # at the old clock's rate, as the firmware drops them
            self._heard_ms = now
        reply = self.feed(heard) if heard else b""
        if reply:
            self.port.write(reply)
        if hasattr(self.port, "now_ms"):
            self.tick(self.port.now_ms())
        return bool(reply)

    def gap(self):
        """The line has been quiet for NESP_LINK_GAP_US before what is fed
        next. True if the console's clock was changed for the other there
        (docs/PAL.md)."""
        return self._lib.host_gap(self._host)

    @property
    def region(self):
        """The console's clock as the nesp32 hears it: NESP_REGION_*."""
        return self._lib.host_region(self._host)

    @region.setter
    def region(self, region):
        """The one to start at, as the firmware's kept one is."""
        self._lib.host_set_region(self._host, region)

    @property
    def settled(self):
        """A request has been good at the clock."""
        return self._lib.host_settled(self._host)

    def tick(self, now_ms):
        """What the services do by the clock. True if they want another
        within a couple of milliseconds."""
        return self._lib.host_tick(self._host, int(now_ms) & 0xFFFFFFFF)

    def ask(self, svc, op, payload=b"", seq=None):
        """One request, as a console with no line would make it. Returns the
        Reply."""
        if seq is None:
            self._seq = (self._seq + 1) & 0xFF
            seq = self._seq
        return parse(self.feed(frame(svc, op, seq, payload)))

    def quick(self, count, data=b""):
        """One short request. Returns the reply's (count, data), or None if
        there was no reply."""
        request = short_frame(count, data)
        reply = self.feed(request)
        return parse_short(reply, request) if reply else None

    def hello(self, app=b"TEST", version=1, reply_max=proto.NESP_PAYLOAD_MAX, services=()):
        payload = bytes((proto.NESP_PROTOCOL,)) + app + bytes((version, reply_max))
        return self.ask(proto.NESP_SVC_SYS, proto.NESP_SYS_HELLO, payload + bytes(services))

    def event(self, code, arg=0):
        self._lib.host_event(self._host, code, arg)

    def note_turnaround(self, microseconds):
        self._lib.host_note_turnaround(self._host, microseconds)

    # --- the stand-in hardware ---------------------------------------------------

    def set_wifi(self, state, why=proto.NESP_WHY_NONE, rssi=0, address=(0, 0, 0, 0)):
        self._lib.host_set_wifi(self._host, state, why, rssi, bytes(address))

    def set_saved(self, name):
        self._lib.host_set_saved(self._host, name, len(name))

    def set_battery(self, percent):
        self._lib.host_set_battery(self._host, percent)

    def set_drive(self, state):
        """How the nesp32's files stand as a USB drive (NESP_DRIVE_*), as a
        computer taking it or letting it go would make it."""
        self._lib.host_set_drive(self._host, state)

    @property
    def drive(self):
        return self._lib.host_drive(self._host)

    @property
    def drive_stops(self):
        return self._lib.host_drive_stops(self._host)

    def set_screen(self, state):
        """Which way up the nesp32's screen is (NESP_SCREEN_*); NONE for a
        firmware that cannot turn it."""
        self._lib.host_set_screen(self._host, state)

    @property
    def screen(self):
        return self._lib.host_screen(self._host)

    def set_time(self, seconds):
        self._lib.host_set_time(self._host, seconds is not None, seconds or 0)

    def scan_set(self, networks):
        """What a scan finds: (name, rssi, auth) or (name, rssi, auth,
        channel) each."""
        self._lib.host_scan_clear(self._host)
        for network in networks:
            name, rssi, auth = network[:3]
            channel = network[3] if len(network) > 3 else 1
            if not self._lib.host_scan_add(self._host, name, len(name), rssi, auth, channel):
                raise ValueError("too many networks, or a name too long")

    def scan_finish(self, state=proto.NESP_SCAN_DONE):
        self._lib.host_scan_finish(self._host, state)

    # --- the Bluetooth keyboard ------------------------------------------------------

    def kbd_absent(self):
        """A board with no Bluetooth."""
        self._lib.host_kbd_absent(self._host)

    @property
    def kbd_state(self):
        """How the keyboard stands (NESP_KEYBOARD_*). A scan or a pairing
        the console starts stays as it is until this is set."""
        return self._lib.host_kbd_state(self._host)

    @kbd_state.setter
    def kbd_state(self, state):
        self._lib.host_kbd_set_state(self._host, state)

    def kbd_paired(self, name):
        """The keyboard paired, b"" for none."""
        if not self._lib.host_kbd_set_paired(self._host, name, len(name)):
            raise ValueError("a name too long")

    def kbd_found(self, keyboards):
        """What a scan found: (name, rssi) each. The scan is over when the
        state is set to SCANNED."""
        self._lib.host_kbd_found_clear(self._host)
        for name, rssi in keyboards:
            if not self._lib.host_kbd_found_add(self._host, name, len(name), rssi):
                raise ValueError("too many keyboards, or a name too long")

    def kbd_type(self, keys):
        """Keys typed: characters, and NESP_KEY_* as bytes."""
        keys = bytes(keys)
        if not self._lib.host_kbd_type(self._host, keys, len(keys)):
            raise ValueError("too much typed at once")

    def term_feed(self, data):
        """Characters for TERM's terminal, as a connection would bring them:
        how many it took (all, unless its waiting text is full)."""
        data = bytes(data)
        return self._lib.host_term_feed(self._host, data, len(data))

    def term_emulation(self, emulation):
        """What TERM's terminal makes of what comes: 0 PETSCII, 1 ASCII."""
        self._lib.host_term_emulation(self._host, emulation)

    def term_settings_first(self, first):
        """Whether TERM's settings screen opens at a hello, as on a board."""
        self._lib.host_term_settings_first(self._host, first)

    @property
    def term_menu_on(self):
        return self._lib.host_term_menu_on(self._host)

    @property
    def term_settings_keeps(self):
        return self._lib.host_term_settings_keeps(self._host)

    @property
    def term_settings(self):
        """TERM's settings as the nesp32 keeps them over power-off: the
        firmware's struct as bytes, or None if it keeps none."""
        out = ctypes.create_string_buffer(4096)
        size = self._lib.host_term_settings_get(self._host, out, len(out))
        return None if size < 0 else out.raw[:size]

    @term_settings.setter
    def term_settings(self, kept):
        kept = bytes(kept or b"")
        self._lib.host_term_settings_set(self._host, kept, len(kept))

    def term_settings_copy_to(self, other):
        """Put the settings this one kept in other's flash, as if it were
        this one switched off and on."""
        return self._lib.host_term_settings_copy(self._host, other._host)

    def term_connect(self, host, port, protocol=0):
        """TERM's terminal calls a BBS: protocol 0 telnet, 1 raw TCP."""
        return self._lib.host_term_connect(self._host, host.encode(), port, protocol)

    def term_connect_ssh(self, host, port, user, key=None):
        """TERM's terminal calls a server by SSH; key the trusted one's SHA-256."""
        return self._lib.host_term_connect_ssh(self._host, host.encode(), port, user.encode(),
                                               key)

    def ssh_ask(self, prompt, echo=False):
        """A prompt of the server's, for the terminal to ask while it logs in."""
        self._lib.host_ssh_ask(self._host, prompt.encode(), echo)

    def ssh_answers(self):
        """The answers the terminal has given since the open, in order."""
        buffer = ctypes.create_string_buffer(512)
        self._lib.host_ssh_answers(self._host, buffer, len(buffer))
        return buffer.value.decode().splitlines()

    def ssh_able(self, able):
        """SSH on this board (the hal's ssh_*), as the S3's have it, or not."""
        self._lib.host_ssh_able(self._host, able)

    @property
    def ssh_opens(self):
        return self._lib.host_ssh_opens(self._host)

    def ssh_login(self):
        """The last SSH login the hal was asked for, as a dict."""
        buffer = ctypes.create_string_buffer(256)
        size = self._lib.host_ssh_login(self._host, buffer, len(buffer))
        user, term, columns, rows, known, key = struct.unpack("32s16sBB?32s", buffer.raw[:size])
        text = lambda raw: raw.split(b"\0")[0].decode()
        return {"user": text(user), "term": text(term), "columns": columns, "rows": rows,
                "key": key if known else None}

    def ssh_set_key(self, key):
        """The server's key's SHA-256, as the session has it (None: not yet)."""
        self._lib.host_ssh_set_key(self._host, key)

    def ssh_resizes(self):
        """(resizes asked for, (columns, rows) of the last)."""
        columns, rows = ctypes.c_uint8(), ctypes.c_uint8()
        count = self._lib.host_ssh_resizes(self._host, ctypes.byref(columns), ctypes.byref(rows))
        return count, (columns.value, rows.value)

    def term_hang_up(self):
        self._lib.host_term_hang_up(self._host)

    @property
    def term_link(self):
        """The terminal's connection: 0 none, 1 connecting, 2 online."""
        return self._lib.host_term_link(self._host)

    def term_screen(self):
        """TERM's terminal: (25 rows of 40 cells, row, column, lower case,
        reversed), or None before its first hello."""
        cells = ctypes.create_string_buffer(40 * 25)
        state = ctypes.create_string_buffer(4)
        if not self._lib.host_term_screen(self._host, cells, state):
            return None
        rows = [list(cells.raw[at:at + 40]) for at in range(0, 40 * 25, 40)]
        return rows, state.raw[0], state.raw[1], bool(state.raw[2]), bool(state.raw[3])

    def term_colours(self):
        """TERM's terminal's colours: 25 rows of 40, a C64's 0 to 15; None
        before its first hello."""
        colours = ctypes.create_string_buffer(40 * 25)
        if not self._lib.host_term_colours(self._host, colours):
            return None
        return [list(colours.raw[at:at + 40]) for at in range(0, 40 * 25, 40)]

    def term_wide(self):
        """TERM's terminal at its full width: (25 rows of 80 cells, 25 rows of
        80 colour bytes, row, column, wrap waits), or None before its first
        hello."""
        cells = ctypes.create_string_buffer(80 * 25)
        colours = ctypes.create_string_buffer(80 * 25)
        state = ctypes.create_string_buffer(3)
        if not self._lib.host_term_wide(self._host, cells, colours, state):
            return None
        rows = [list(cells.raw[at:at + 80]) for at in range(0, 80 * 25, 80)]
        colour_rows = [list(colours.raw[at:at + 80]) for at in range(0, 80 * 25, 80)]
        return rows, colour_rows, state.raw[0], state.raw[1], bool(state.raw[2])

    def term_slowest(self):
        """TERM's slowest of each part of its work since the last call, in
        microseconds of this computer's, by term.c's TIME_*; cleared."""
        out = (ctypes.c_uint32 * 64)()
        count = self._lib.host_term_slowest(self._host, out, 64)
        return list(out)[:count]

    def term_petscii_key(self, key, ctrl=False, alt=False):
        """What a key sends in PETSCII: 0 for nothing."""
        return self._lib.host_term_petscii_key(key, ctrl, alt)

    def term_demo(self, rate):
        """The rate TERM's demo types at from the next hello, in characters a
        second; 0 for none."""
        self._lib.host_term_demo(self._host, rate)

    @property
    def kbd_on(self):
        return self._lib.host_kbd_on(self._host)

    @property
    def kbd_enables(self):
        return self._lib.host_kbd_enables(self._host)

    @property
    def kbd_disables(self):
        return self._lib.host_kbd_disables(self._host)

    @property
    def kbd_scans(self):
        return self._lib.host_kbd_scans(self._host)

    @property
    def kbd_pairs(self):
        return self._lib.host_kbd_pairs(self._host)

    @property
    def kbd_pair_index(self):
        return self._lib.host_kbd_pair_index(self._host)

    @property
    def kbd_forgets(self):
        return self._lib.host_kbd_forgets(self._host)

    @property
    def kbd_unread(self):
        """Keys typed that the nesp32 has not handed on."""
        return self._lib.host_kbd_unread(self._host)

    def drop_service(self, svc):
        """The nesp32 as a firmware from before a service."""
        self._lib.host_drop_service(self._host, svc)

    def files_absent(self):
        """The nesp32 as a board that keeps no files for a ROM."""
        self._lib.host_files_absent(self._host)

    def put_file(self, name, data):
        """A file among those a ROM keeps (TAPE), in place of any of that
        name."""
        data = bytes(data)
        if not self._lib.host_file_put(self._host, name.encode(), data, len(data)):
            raise ValueError("no room for %s" % name)

    def file(self, name):
        """A file's bytes, or None if there is none of that name."""
        size = self._lib.host_file_size(self._host, name.encode())
        if size < 0:
            return None
        out = ctypes.create_string_buffer(max(size, 1))
        count = self._lib.host_file_get(self._host, name.encode(), out, size)
        return out.raw[:count]

    @property
    def file_names(self):
        """The files' names, in the order they are listed."""
        out = ctypes.create_string_buffer(FILE_NAME)
        names = []
        for index in range(self._lib.host_file_count(self._host)):
            self._lib.host_file_name(self._host, index, out)
            names.append(out.value.decode())
        return names

    @property
    def file_writes(self):
        return self._lib.host_file_writes(self._host)

    def fail_files(self, failing=True):
        """Every write of a file fails from now on, or no more."""
        self._lib.host_files_fail(self._host, failing)

    def add_track(self, data, name=None):
        """A file among the nesp32's tracks, after those already there, and
        what it is called. A service finds it at its next hello."""
        data = bytes(data)
        if not self._lib.host_track_add(self._host, data, len(data)):
            raise ValueError("too many tracks")
        if name is not None:
            self._lib.host_track_name(self._host, name.encode("utf-8"))

    def hold_work(self, held=True):
        """The task that decodes an MP3 file stands still, or goes on."""
        self._lib.host_work_hold(self._host, held)

    def add_nsf_track(self, data, song, length, fade, title):
        """A track of an NSF's, after those already there: a song of it, of
        `length` frames and a fade of `fade`, made as it plays. A service
        finds it at its next hello. ValueError, with the reason, if it
        cannot be played."""
        data = bytes(data)
        why = ctypes.c_uint8()
        title = title.encode("utf-8") if isinstance(title, str) else title
        if not self._lib.host_track_add_nsf(self._host, data, len(data), song, length, fade,
                                            title, ctypes.byref(why)):
            raise ValueError("no track: %s" % NSF_WHY[why.value])

    def make_frames(self, frames=0, held=False):
        """How the tracks of NSFs are made: `frames` frames each time the
        service looks (0: as many as there is room for), or, held, none.
        Returns how many frames have been made so far."""
        return self._lib.host_make_frames(self._host, frames, held)

    # --- Zophar's (zophar.c), as the jukebox will have it ------------------------------

    def zophar_init(self):
        assert self._lib.host_zophar_game_size() == ctypes.sizeof(_ZopharGame)
        return self._lib.host_zophar_init(self._host)

    def zophar_search(self, words):
        words = words.encode("utf-8") if isinstance(words, str) else bytes(words)
        return self._lib.host_zophar_search(self._host, words, len(words))

    def zophar_open(self, index):
        return self._lib.host_zophar_open(self._host, index)

    def zophar_tick(self):
        self._lib.host_zophar_tick(self._host)

    def zophar_state(self):
        """(one of ZOPHAR_STATES, and its words for the screen)."""
        why = ctypes.create_string_buffer(32)
        state = self._lib.host_zophar_state(self._host, why)
        return ZOPHAR_STATES[state], why.value.decode("latin-1")

    def zophar_games(self):
        """The results: [(slug, title, year, maker)]."""
        games = []
        for index in range(self._lib.host_zophar_games(self._host)):
            game = _ZopharGame()
            if self._lib.host_zophar_game(self._host, index, ctypes.byref(game)):
                games.append(tuple(value.decode("latin-1")
                                   for value in (game.slug, game.title, game.year, game.maker)))
        return games

    def zophar_take(self):
        """An opened game: (its NSF, [(song, title, length_ms, fade_ms)]), or
        None if there is none to take."""
        nsf_data = ctypes.create_string_buffer(1 << 20)
        tracks = (_NsfTrack * 256)()
        count = ctypes.c_uint16()
        made = self._lib.host_zophar_take(self._host, nsf_data, 1 << 20, tracks, 256,
                                          ctypes.byref(count))
        if not made:
            return None
        return nsf_data.raw[:made], [
            (track.song, track.title, None if track.length_ms < 0 else track.length_ms,
             None if track.fade_ms < 0 else track.fade_ms) for track in tracks[:count.value]]

    def cut_track(self, index, length):
        """A track's file has gone bad: it reads as only this long."""
        self._lib.host_track_cut(self._host, index, length)

    def set_juke(self, loops=2, repeat=True):
        self._lib.host_juke_set(self._host, loops, repeat)

    # --- the connection to another nesp32: the caller is the network ----------------

    @property
    def conn(self):
        """How the connection stands: one of CONN_*."""
        return self._lib.host_conn(self._host)

    @conn.setter
    def conn(self, state):
        self._lib.host_conn_set(self._host, state)

    @property
    def conn_target(self):
        """The address the nesp32 last called."""
        buffer = ctypes.create_string_buffer(4)
        self._lib.host_conn_target(self._host, buffer)
        return buffer.raw

    @property
    def conn_port(self):
        return self._lib.host_conn_port(self._host)

    def conn_take(self):
        """What the nesp32 has sent to the other since the last call."""
        buffer = ctypes.create_string_buffer(256)
        count = self._lib.host_conn_take(self._host, buffer, len(buffer))
        return buffer.raw[:count]

    @property
    def tcp(self):
        """How the TCP connection stands (NESP_TCP_*)."""
        return self._lib.host_tcp(self._host)

    @tcp.setter
    def tcp(self, state):
        self._lib.host_tcp_set(self._host, state)

    def tcp_target(self):
        """(host, port) the last open asked for."""
        name = ctypes.create_string_buffer(128)
        port = self._lib.host_tcp_target(self._host, name, len(name))
        return name.value.decode(), port

    @property
    def tcp_opens(self):
        return self._lib.host_tcp_opens(self._host)

    def tcp_take(self):
        """What the nesp32 has sent to the server since the last call."""
        buffer = ctypes.create_string_buffer(4096)
        count = self._lib.host_tcp_take(self._host, buffer, len(buffer))
        return buffer.raw[:count]

    def tcp_give(self, data):
        """Bytes from the server. Returns how many there was room for."""
        data = bytes(data)
        return self._lib.host_tcp_give(self._host, data, len(data))

    def conn_give(self, data):
        """Bytes from the other nesp32. Returns how many there was room for."""
        data = bytes(data)
        return self._lib.host_conn_give(self._host, data, len(data))

    @property
    def rtt(self):
        raise AttributeError("the network's time is the caller's to set")

    @rtt.setter
    def rtt(self, microseconds):
        """How long the network takes there and back; 0 for not known."""
        self._lib.host_conn_rtt(self._host, int(microseconds))

    def took(self, microseconds, times=1):
        """A measurement of the network's time there and back, or several
        alike."""
        self._lib.host_conn_took(self._host, int(microseconds), times)

    @property
    def notes(self):
        """How many notes the service has left for the other nesp32."""
        return self._lib.host_notes(self._host)

    def note_take(self):
        """The latest of them."""
        buffer = ctypes.create_string_buffer(proto_note())
        self._lib.host_note_take(self._host, buffer)
        return buffer.raw

    def note_give(self, note):
        """The other nesp32's latest note."""
        self._lib.host_note_give(self._host, bytes(note))

    def refuse_conns(self, refused=True):
        self._lib.host_conn_refuse(self._host, refused)

    def conn_room(self, size):
        """The most the connection takes at one send; 0 for any."""
        self._lib.host_conn_room(self._host, size)

    @property
    def last(self):
        """The address the nesp32 keeps as the last it joined, or None."""
        buffer = ctypes.create_string_buffer(4)
        return buffer.raw if self._lib.host_last(self._host, buffer) else None

    @last.setter
    def last(self, address):
        self._lib.host_set_last(self._host, None if address is None else bytes(address))

    @property
    def airport(self):
        """The airport the nesp32 keeps over power-off: (its letters, its
        latitude, its longitude), the two in millionths of a degree. None
        if it keeps none."""
        code = ctypes.create_string_buffer(4)
        place = (ctypes.c_int32 * 2)()
        if not self._lib.host_airport(self._host, code, place):
            return None
        return code.raw, place[0], place[1]

    @airport.setter
    def airport(self, kept):
        if kept is None:
            self._lib.host_set_airport(self._host, None, 0, 0)
        else:
            self._lib.host_set_airport(self._host, bytes(kept[0]), kept[1], kept[2])

    @property
    def airport_keeps(self):
        return self._lib.host_airport_keeps(self._host)

    # WEATHER's kept place, as weather.c's nesp_weather_place_t lays it out.
    PLACE_LAYOUT = "<ii%dsBB2x%ds" % (proto.NESP_WEATHER_QUERY_MAX, proto.NESP_WEATHER_PLACE_MAX)

    @property
    def place(self):
        """The place the nesp32 keeps over power-off: (as it was typed, its
        latitude, its longitude, its name for the report, its flags), the
        two in millionths of a degree and the name with no spaces after it.
        None if it keeps none."""
        size = self._lib.host_place_size()
        assert size == struct.calcsize(self.PLACE_LAYOUT)
        raw = ctypes.create_string_buffer(size)
        if not self._lib.host_place(self._host, raw):
            return None
        latitude, longitude, query, length, flags, name = struct.unpack(self.PLACE_LAYOUT,
                                                                        raw.raw)
        return query[:length], latitude, longitude, name.rstrip(b" "), flags

    @place.setter
    def place(self, kept):
        if kept is None:
            self._lib.host_set_place(self._host, None)
            return
        query, latitude, longitude, name, flags = kept
        self._lib.host_set_place(self._host, struct.pack(
            self.PLACE_LAYOUT, latitude, longitude, bytes(query), len(query), flags,
            bytes(name).ljust(proto.NESP_WEATHER_PLACE_MAX)))

    @property
    def place_keeps(self):
        return self._lib.host_place_keeps(self._host)

    @property
    def favorites(self):
        """BSKY's favorites as the nesp32 keeps them over power-off: a list
        of handles, or None if it keeps none."""
        size = proto.NESP_BSKY_HANDLE_MAX
        handles = ctypes.create_string_buffer(proto.NESP_BSKY_FAVORITES * size)
        count = self._lib.host_favorites(self._host, handles)
        if count < 0:
            return None
        return [handles.raw[index * size:(index + 1) * size].rstrip(b"\0")
                for index in range(count)]

    @favorites.setter
    def favorites(self, kept):
        if kept is None:
            self._lib.host_set_favorites(self._host, None, 0)
        else:
            size = proto.NESP_BSKY_HANDLE_MAX
            self._lib.host_set_favorites(
                self._host, b"".join(bytes(handle).ljust(size, b"\0") for handle in kept),
                len(kept))

    @property
    def favorites_keeps(self):
        return self._lib.host_favorites_keeps(self._host)

    @property
    def listens(self):
        return self._lib.host_listens(self._host)

    @property
    def calls(self):
        return self._lib.host_calls(self._host)

    @property
    def closes(self):
        return self._lib.host_closes(self._host)

    @property
    def keeps(self):
        return self._lib.host_keeps(self._host)

    @property
    def meets(self):
        return self._lib.host_meets(self._host)

    @property
    def punches(self):
        return self._lib.host_punches(self._host)

    @property
    def candidates(self):
        raise AttributeError("the nesp32's addresses are set, not read")

    @candidates.setter
    def candidates(self, pairs):
        """The addresses the meeting's socket has: (4-byte address, port)
        each, its own on its network first."""
        data = b"".join(bytes(address) + port.to_bytes(2, "big") for address, port in pairs)
        self._lib.host_set_candidates(self._host, data, len(pairs))

    @property
    def punch(self):
        """What the nesp32 was told of the other at the rendezvous:
        (listen, session, [(address, port), ...])."""
        buffer = ctypes.create_string_buffer(6 * 4)
        listen = ctypes.c_bool()
        session = ctypes.c_uint32()
        count = self._lib.host_punch(self._host, buffer, ctypes.byref(listen),
                                     ctypes.byref(session))
        raw = buffer.raw
        return listen.value, session.value, [
            (raw[6 * index:6 * index + 4], int.from_bytes(raw[6 * index + 4:6 * index + 6], "big"))
            for index in range(count)]

    def set_rendezvous(self, url):
        self._url = url.encode()
        self._lib.host_set_rendezvous(self._host, self._url)

    @property
    def kept_dump(self):
        """The last DUMP as the flash keeps it: a dict of its head and its
        RAM, or None."""
        count, tick, version = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint8()
        app = ctypes.create_string_buffer(proto.NESP_APP_ID)
        firmware = ctypes.create_string_buffer(32)
        ram = ctypes.create_string_buffer(proto.NESP_PEER_DUMP_BYTES)
        if not self._lib.host_kept_dump(self._host, ctypes.byref(count), ctypes.byref(tick), app,
                                        ctypes.byref(version), firmware, ram):
            return None
        return {"count": count.value, "tick": tick.value, "app": app.raw.rstrip(b"\0").decode(),
                "version": version.value, "firmware": firmware.value.decode(), "ram": ram.raw}

    def set_kept_dump(self, count, tick, app, version, firmware, ram):
        """One in the flash already, as from before a power-off."""
        self._lib.host_set_kept_dump(self._host, count, tick, app.encode().ljust(proto.NESP_APP_ID, b"\0"),
                                     version, firmware.encode(), bytes(ram))

    @property
    def dump_keeps(self):
        """How often a whole DUMP was written to the flash."""
        return self._lib.host_dump_keeps(self._host)

    @property
    def peer_dump(self):
        """The console's RAM as PEER's last DUMP left it."""
        buffer = ctypes.create_string_buffer(proto.NESP_PEER_DUMP_BYTES)
        self._lib.host_peer_dump(self._host, buffer)
        return buffer.raw

    @property
    def peer_requests(self):
        """PEER: TICKS requests in this session, and how many of them
        brought nothing new."""
        return self._lib.host_peer_requests(self._host)

    @property
    def peer_repeats(self):
        return self._lib.host_peer_repeats(self._host)

    @property
    def lobby(self):
        return self._lib.host_peer_lobby(self._host)

    # --- what happened -------------------------------------------------------------

    @property
    def track_reads(self):
        return self._lib.host_track_reads(self._host)

    @property
    def make_begins(self):
        """Tracks of NSFs the hal was asked to make (make_begin)."""
        return self._lib.host_make_begins(self._host)

    @property
    def make_stops(self):
        return self._lib.host_make_stops(self._host)

    @property
    def make_state(self):
        """The hal's making, as one of MAKE_STATES."""
        return MAKE_STATES[self._lib.host_make_state(self._host)]

    def shown(self, row):
        """A line of the nesp32's screen that the application wrote."""
        return self._lib.host_shown(self._host, row).decode("ascii")

    @property
    def juke_index(self):
        return self._lib.host_juke_index(self._host)

    @property
    def juke_resent(self):
        return self._lib.host_juke_resent(self._host)

    @property
    def juke_underruns(self):
        return self._lib.host_juke_underruns(self._host)

    @property
    def raw_state(self):
        return self._lib.host_raw_state(self._host)

    @property
    def tuner_held(self):
        """Samples of the station held for the console."""
        return self._lib.host_tuner_held(self._host)

    @property
    def tuner_dropped(self):
        return self._lib.host_tuner_dropped(self._host)

    @property
    def tuner_dry(self):
        return self._lib.host_tuner_dry(self._host)

    @property
    def watched(self):
        """The last line a service gave for the nesp32's log."""
        return self._lib.host_watched(self._host).decode("ascii")

    @property
    def watch_count(self):
        """How many lines the services have given the log, in all."""
        return self._lib.host_watch_count(self._host)

    @property
    def watched_lines(self):
        """The last few lines for the log, oldest first."""
        lines = [self._lib.host_watched_back(self._host, back).decode("ascii")
                 for back in range(8)]
        return [line for line in reversed(lines) if line]

    @property
    def tuner_page(self):
        """Which of the station's titles the run has sent, or is sending:
        1 for the first, 0 for none yet."""
        return self._lib.host_tuner_page(self._host)

    def tuner_turn(self):
        """Let a page that is waiting go now, not a couple of seconds
        after the last."""
        self._lib.host_tuner_turn(self._host)

    @property
    def scan_state(self):
        return self._lib.host_scan_state(self._host)

    @property
    def wifi_state(self):
        return self._lib.host_wifi_state(self._host)

    @property
    def scans(self):
        return self._lib.host_scans(self._host)

    @property
    def joins(self):
        return self._lib.host_joins(self._host)

    @property
    def forgets(self):
        return self._lib.host_forgets(self._host)

    @property
    def hellos(self):
        return self._lib.host_hellos(self._host)

    @property
    def joined_name(self):
        buffer = ctypes.create_string_buffer(proto.NESP_NAME_MAX)
        length = self._lib.host_joined_name(self._host, buffer)
        return buffer.raw[:length]

    @property
    def joined_password(self):
        buffer = ctypes.create_string_buffer(proto.NESP_PASSWORD_MAX)
        length = self._lib.host_joined_password(self._host, buffer)
        return buffer.raw[:length]

    @property
    def app(self):
        buffer = ctypes.create_string_buffer(proto.NESP_APP_ID)
        self._lib.host_app(self._host, buffer)
        return buffer.raw, self._lib.host_app_version(self._host)

    def active(self, service):
        return self._lib.host_active(self._host, service)

    # --- fetches: the caller is the Internet ----------------------------------------

    @property
    def fetches(self):
        return self._lib.host_fetches(self._host)

    @property
    def fetch_stops(self):
        return self._lib.host_fetch_stops(self._host)

    @property
    def fetch_id(self):
        """The id of the last fetch asked for."""
        return self._lib.host_fetch_id(self._host)

    @property
    def fetching(self):
        return self._lib.host_fetching(self._host)

    @property
    def fetch_url(self):
        return self._lib.host_fetch_url(self._host).decode("ascii")

    @property
    def fetch_agent(self):
        return self._lib.host_fetch_agent(self._host).decode("ascii")

    @property
    def allocated(self):
        """Big blocks of memory the services hold."""
        return self._lib.host_allocated(self._host)

    def refuse_fetches(self, refused=True):
        self._lib.host_set_fetch_refused(self._host, refused)

    def alloc_most(self, size):
        """The most memory a service can have in one piece; 0 for any."""
        self._lib.host_set_alloc_most(self._host, size)

    def fetch_body(self, data, fetch=None):
        """More of a fetch's reply: the last fetch's, or the one with this
        id. Returns whether more is wanted."""
        data = bytes(data)
        return self._lib.host_fetch_body(self._host, self.fetch_id if fetch is None else fetch,
                                         data, len(data))

    @property
    def fetch_wants_icy(self):
        """The last fetch asked a stream for its titles."""
        return self._lib.host_fetch_wants_icy(self._host)

    def fetch_icy(self, metaint, fetch=None):
        """The reply's icy-metaint, before any of its body: bytes of sound
        between two of the stream's blocks of titles."""
        self._lib.host_fetch_icy(self._host, self.fetch_id if fetch is None else fetch, metaint)

    @property
    def fetch_wants_head(self):
        """The last fetch's sink hears every status, and the reply's headers."""
        return self._lib.host_fetch_wants_head(self._host)

    def fetch_head(self, status=200, content_type=b"", length=proto.NESP_HTTP_LENGTH_UNKNOWN,
                   fetch=None):
        """The reply's status, Content-Type and Content-Length, before any of
        its body."""
        self._lib.host_fetch_head(self._host, self.fetch_id if fetch is None else fetch,
                                  status, content_type, length)

    def fetch_done(self, ok=True, why=b"", fetch=None):
        self._lib.host_fetch_done(self._host, self.fetch_id if fetch is None else fetch,
                                  ok, why)

    @property
    def requests(self):
        return self._lib.host_counter(self._host, 0)

    @property
    def repeats(self):
        return self._lib.host_counter(self._host, 1)

    @property
    def dropped(self):
        return self._lib.host_counter(self._host, 2)

    @property
    def noise(self):
        return self._lib.host_counter(self._host, 3)

    @property
    def hunts(self):
        return self._lib.host_counter(self._host, 4)


ARQ_NOTE = 4
ARQ_PACKET = 56
ARQ_CARRY = 32
ARQ_HELD = 2048            # bytes kept each way (NESP_ARQ_HELD)
ARQ_CALL, ARQ_ANSWER, ARQ_DATA, ARQ_BYE = range(4)


def proto_note():
    return ARQ_NOTE


class Arq:
    """One end of a stream over datagrams (the firmware's arq.c), with no
    socket: the test is the network. Times are microseconds."""

    def __init__(self, session=0x1234ABCD):
        self._lib = library()
        self._arq = self._lib.host_arq_new(session)

    def __del__(self):
        if getattr(self, "_arq", None):
            self._lib.host_arq_free(self._arq)
            self._arq = None

    def write(self, data):
        data = bytes(data)
        return self._lib.host_arq_write(self._arq, data, len(data))

    def read(self, most=256):
        buffer = ctypes.create_string_buffer(most)
        count = self._lib.host_arq_read(self._arq, buffer, most)
        return buffer.raw[:count]

    def due(self, now):
        return self._lib.host_arq_due(self._arq, now & 0xFFFFFFFF)

    def packet(self, now, kind=ARQ_DATA):
        buffer = ctypes.create_string_buffer(ARQ_PACKET)
        count = self._lib.host_arq_packet(self._arq, kind, now & 0xFFFFFFFF, buffer)
        return buffer.raw[:count]

    def take(self, now, data):
        data = bytes(data)
        return self._lib.host_arq_take(self._arq, now & 0xFFFFFFFF, data, len(data))

    @property
    def rtt(self):
        return self._lib.host_arq_rtt(self._arq)

    @property
    def rtt_last(self):
        return self._lib.host_arq_rtt_last(self._arq)

    @property
    def rtt_least(self):
        return self._lib.host_arq_rtt_least(self._arq)

    @property
    def rtt_count(self):
        """How many times the network's time has been measured."""
        return self._lib.host_arq_rtt_count(self._arq)

    @property
    def heard_at(self):
        """When anything of the other end last came."""
        return self._lib.host_arq_last_at(self._arq)

    @property
    def unsaid(self):
        """Bytes written that the other end has not said it has."""
        return self._lib.host_arq_unsaid(self._arq)

    def note(self, note):
        self._lib.host_arq_note(self._arq, bytes(note))

    @property
    def noted(self):
        buffer = ctypes.create_string_buffer(ARQ_NOTE)
        self._lib.host_arq_noted(self._arq, buffer)
        return buffer.raw


STUN_ID = 12
STUN_REQUEST = 20


def stun_request(ident):
    """A STUN Binding Request with this 12-byte id (the firmware's stun.c)."""
    buffer = ctypes.create_string_buffer(STUN_REQUEST)
    count = library().nesp_stun_request(bytes(ident), buffer)
    return buffer.raw[:count]


def stun_mapped(data, ident):
    """The (address, port) a STUN answer to the request with this id gives,
    the address as 4 bytes, or None if it is not one."""
    data = bytes(data)
    address = ctypes.create_string_buffer(4)
    port = ctypes.c_uint16()
    if not library().nesp_stun_mapped(data, len(data), bytes(ident), address,
                                      ctypes.byref(port)):
        return None
    return address.raw, port.value


def c_checks(data):
    """The firmware's check bytes for these bytes."""
    out = (ctypes.c_uint8 * 2)()
    library().host_checks(bytes(data), len(data), out)
    return bytes(out)


def pattern(seed, count):
    """The test pattern, from the firmware's code."""
    out = (ctypes.c_uint8 * count)()
    library().host_pattern(seed, out, count)
    return bytes(out)


# --- the text code, without a Stick round it ----------------------------------------

HEADING = 0x80                  # set on every character of a heading line


def to_ascii(code):
    """A Unicode character as ASCII bytes, maybe none; None if there is
    nothing like it."""
    out = ctypes.create_string_buffer(4)
    count = library().host_to_ascii(code, out)
    return None if count < 0 else out.raw[:count]


def vgm_to_jbs(data, name=None, room=1 << 20):
    """The .jbs file the firmware makes of an uncompressed .vgm, or None if
    it makes none. name is the title of a rip that has none of its own."""
    out = ctypes.create_string_buffer(room)
    name = name.encode("utf-8") if isinstance(name, str) else name
    length = library().host_vgm_to_jbs(bytes(data), len(data), name, out, room)
    return out.raw[:length] if length else None


# Why an NSF's song cannot be played, as nsf.c's NESP_NSF_* number them (the
# names apps/jukebox/tools/nsf.py gives them).
NSF_WHY = ("ok", "not_nsf", "chips", "load", "song", "slow", "opcode", "many", "stopped")
MAKE_STATES = ("idle", "busy", "ready", "failed")
NSF_STREAM_UNKNOWN = 0x7FFFFFFF  # a made track's length in its header (nsf.c)


def nsf_frames(data, song, frames, room=1 << 22):
    """The firmware's writes of a song's first `frames` frames, as
    ([[(register, value)]], "ok"), or (None, why) if it cannot play it."""
    out = ctypes.create_string_buffer(room)
    why = ctypes.c_uint8()
    length = library().host_nsf_frames(bytes(data), len(data), song, frames, out, room,
                                       ctypes.byref(why))
    if not length:
        return None, NSF_WHY[why.value]
    raw, made, at = out.raw[:length], [], 0
    while at < length:
        count = raw[at] | raw[at + 1] << 8
        at += 2
        made.append([(raw[at + 2 * i], raw[at + 2 * i + 1]) for i in range(count)])
        at += 2 * count
    return made, "ok"


def nsf_to_jbs(data, song, length, fade, title, room=1 << 20):
    """The .jbs file the firmware makes of a track of a song of an NSF,
    `length` frames and a fade of `fade`, as (bytes, "ok"), or (None, why):
    why "ok" there is one that did not fit."""
    out = ctypes.create_string_buffer(room)
    why = ctypes.c_uint8()
    title = title.encode("utf-8") if isinstance(title, str) else title
    made = library().host_nsf_to_jbs(bytes(data), len(data), song, length, fade, title, out,
                                     room, ctypes.byref(why))
    return (out.raw[:made], "ok") if made else (None, NSF_WHY[why.value])


def nsf_made(data, song, length, fade, title, chunk=48, again=0, room=1 << 20, raw=False):
    """A track's .jbs file as the firmware makes it as it plays, read
    `chunk` bytes at a time (and with `again`, from the start again once
    that far into its stream), as (bytes, "ok") or (None, why). Its
    header's stream length is the one known at its end, or with `raw` what
    the maker's header says: NSF_STREAM_UNKNOWN."""
    out = ctypes.create_string_buffer(room)
    why = ctypes.c_uint8()
    title = title.encode("utf-8") if isinstance(title, str) else title
    made = library().host_nsf_made(bytes(data), len(data), song, length, fade, title, chunk,
                                   again, out, room, ctypes.byref(why), raw)
    return (out.raw[:made], "ok") if made else (None, NSF_WHY[why.value])


def inflate(data, room=1 << 20):
    """What the firmware's inflater makes of raw deflate, or None."""
    out = ctypes.create_string_buffer(room)
    made = library().host_inflate(bytes(data), len(data), out, room)
    return None if made == ctypes.c_size_t(-1).value else out.raw[:made]


def zip_entries(zip_data):
    """The firmware's reading of a zip: [(name, method, packed, size,
    found)], one for each entry it says it has (64 at most)."""
    zip_data = bytes(zip_data)
    lib = library()
    entries = []
    for index in range(min(64, lib.host_zip_count(zip_data, len(zip_data)))):
        name = ctypes.create_string_buffer(256)
        method, packed, size, found = (ctypes.c_uint16(), ctypes.c_uint32(), ctypes.c_uint32(),
                                       ctypes.c_bool())
        lib.host_zip_entry(zip_data, len(zip_data), index, name, 256, ctypes.byref(method),
                           ctypes.byref(packed), ctypes.byref(size), ctypes.byref(found))
        entries.append((name.value, method.value, packed.value, size.value, found.value))
    return entries


def zip_unpack(zip_data, index, room=1 << 20):
    """An entry's bytes as the firmware unpacks them, or None."""
    zip_data = bytes(zip_data)
    out = ctypes.create_string_buffer(room)
    entries = zip_entries(zip_data)
    if index >= len(entries) or not library().host_zip_unpack(zip_data, len(zip_data), index,
                                                               out, room):
        return None
    return out.raw[:entries[index][3]]


def zophar_page(html, chunk=4096):
    """What the firmware reads in a page of Zophar's, fed `chunk` bytes at a
    time: {"games": [(slug, title, year, maker)], "tracks": [name],
    "zip": the link to its zip or None}."""
    html = html.encode("utf-8") if isinstance(html, str) else bytes(html)
    room = 1 << 20
    out = ctypes.create_string_buffer(room)
    length = library().host_zophar_page(html, len(html), chunk, out, room)
    found = {"games": [], "tracks": [], "zip": None}
    for line in out.raw[:length].decode("latin-1").split("\n"):
        fields = line.split("\t")
        if fields[0] == "G":
            found["games"].append(tuple(fields[1:5]))
        elif fields[0] == "T":
            found["tracks"].append(fields[1])
        elif fields[0] == "Z":
            found["zip"] = fields[1]
    return found


def zophar_search_url(words):
    words = words.encode("utf-8") if isinstance(words, str) else bytes(words)
    out = ctypes.create_string_buffer(512)
    made = library().host_zophar_search_url(words, len(words), out, 512)
    return out.raw[:made].decode() if made else None


def zophar_page_url(slug):
    out = ctypes.create_string_buffer(512)
    made = library().host_zophar_page_url(slug.encode(), out, 512)
    return out.raw[:made].decode() if made else None


ZOPHAR_STATES = ("idle", "searching", "found", "opening", "opened", "failed")


class _ZopharGame(ctypes.Structure):
    _fields_ = [("slug", ctypes.c_char * 96), ("title", ctypes.c_char * 64),
                ("year", ctypes.c_char * 8), ("maker", ctypes.c_char * 32)]


def nsf_track_end(data, song, length, fade):
    """How many frames the firmware makes a track of, as (frames, "ok"),
    or (None, why)."""
    why = ctypes.c_uint8()
    end = library().host_nsf_track_end(bytes(data), len(data), song, length, fade,
                                       ctypes.byref(why))
    return (None, NSF_WHY[why.value]) if end == 0xFFFFFFFF else (end, "ok")


def nsf_frames_of(ms):
    return library().host_nsf_frames_of(ms)


class _NsfTrack(ctypes.Structure):
    _fields_ = [("song", ctypes.c_uint8), ("title", ctypes.c_char * 128),
                ("length_ms", ctypes.c_int64), ("fade_ms", ctypes.c_int64)]


def nsf_tracks(data, nsfe=False, room=300):
    """The firmware's tracks of a playlist (an .m3u's text), or of an
    NSFe's own: [(song, title bytes, length_ms or None, fade_ms or None)],
    and how many there were in all."""
    assert library().host_nsf_track_size() == ctypes.sizeof(_NsfTrack)
    tracks = (_NsfTrack * room)()
    count = library().host_nsf_tracks(1 if nsfe else 0, bytes(data), len(data), tracks, room)
    made = [(track.song, track.title, None if track.length_ms < 0 else track.length_ms,
             None if track.fade_ms < 0 else track.fade_ms) for track in tracks[:min(count, room)]]
    return made, count


def wiki_url(query):
    """The address a search is fetched from."""
    query = query.encode("utf-8") if isinstance(query, str) else bytes(query)
    out = ctypes.create_string_buffer(512)
    length = library().host_wiki_url(query, len(query), out, len(out))
    return out.raw[:length].decode("ascii")


class Wrap:
    """The firmware's wrapper: plain text in, lines of `width` out."""

    def __init__(self, width=proto.NESP_WIKI_COLUMNS):
        self.width = width
        self._lib = library()
        self._wrap = ctypes.c_void_p(self._lib.host_wrap_new(width))

    def __del__(self):
        if getattr(self, "_wrap", None):
            self._lib.host_wrap_free(self._wrap)
            self._wrap = None

    def title(self, text):
        self._lib.host_wrap_title(self._wrap, bytes(text), len(text))

    def put(self, data):
        self._lib.host_wrap_put(self._wrap, bytes(data), len(data))

    def close(self):
        self._lib.host_wrap_close(self._wrap)

    @property
    def held(self):
        """Bytes of a paragraph waiting for its end."""
        return self._lib.host_wrap_held(self._wrap)

    @property
    def lines(self):
        """The lines laid out so far, each `width` bytes: tile numbers."""
        count = self._lib.host_wrap_count(self._wrap)
        if not count:
            return []
        data = ctypes.string_at(self._lib.host_wrap_lines(self._wrap), count * self.width)
        return [data[start:start + self.width] for start in range(0, len(data), self.width)]


def text_of(line):
    """A line's (text, is a heading), having checked that it is all one or
    all the other."""
    heading = bool(line[0] & HEADING) if line.strip() else False
    text = bytes(char & 0x7F for char in line).rstrip()
    if any(bool(char & HEADING) != heading for char in line[:len(text)]):
        raise AssertionError("a line that is part heading: %r" % line)
    return text, heading


class Extract:
    """The firmware's extractor: an API reply in, title and text out."""

    def __init__(self):
        self._lib = library()
        self._extract = ctypes.c_void_p(self._lib.host_extract_new())

    def __del__(self):
        if getattr(self, "_extract", None):
            self._lib.host_extract_free(self._extract)
            self._extract = None

    def feed(self, data):
        self._lib.host_extract_feed(self._extract, bytes(data), len(data))

    @property
    def title(self):
        """The page's title, or None if none has been seen."""
        count = self._lib.host_extract_titles(self._extract)
        if count > 1:
            raise AssertionError("the title was given %d times" % count)
        if not count:
            return None
        out = ctypes.create_string_buffer(256)
        length = self._lib.host_extract_title(self._extract, out)
        return out.raw[:length]

    @property
    def text(self):
        length = self._lib.host_extract_text_len(self._extract)
        if not length:
            return b""
        return ctypes.string_at(self._lib.host_extract_text(self._extract), length)

    @property
    def found(self):
        return self._lib.host_extract_found(self._extract)

    @property
    def done(self):
        return self._lib.host_extract_done(self._extract)
