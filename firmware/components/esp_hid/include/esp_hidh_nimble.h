/*
 * SPDX-FileCopyrightText: 2017-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif
#include "sdkconfig.h"

#if CONFIG_BT_NIMBLE_ENABLED
/**
 * @brief Open BlueTooth HID Device using BlueDroid
 * @param bda               : BT Device Address
 * @param transport         : BT Device Protocol (Classic/HID)
 * @param remote_addr_type  : BLE Remote address type
 *
 * @return: ESP_OK on success
 */
esp_hidh_dev_t *esp_hidh_dev_open(uint8_t *bda, esp_hid_transport_t transport, uint8_t remote_addr_type);

/**
 * nesp32: how esp_hidh_dev_open looks for a device already paired: a window
 * of window_ms in every interval_ms, given up after timeout_ms. 20 ms in 200
 * for 30 s until it is called. One not paired is looked for all the time,
 * for 5 s.
 */
void esp_ble_hidh_nesp_looking(uint16_t interval_ms, uint16_t window_ms, int32_t timeout_ms);

/**
 * nesp32: the layout of a device opened (its report maps, reports, handles,
 * names and IDs), as bytes to keep, into out. Its length, or 0 if it did not
 * fit or there is none.
 */
size_t esp_ble_hidh_nesp_layout(esp_hidh_dev_t *dev, uint8_t *out, size_t max);

/**
 * nesp32: a layout kept (copied), with which esp_hidh_dev_open opens the
 * paired device it is of without reading its services. NULL: none.
 */
void esp_ble_hidh_nesp_use_layout(const uint8_t *layout, size_t len);
#endif /* CONFIG_BT_NIMBLE_ENABLED */

#ifdef __cplusplus
}
#endif
