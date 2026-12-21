#include "action_dispatcher.h"
#include "app_config.h"
#include "ble_provision.h"
#include "display_ui.h"
#include "heatpump_editor.h"
#include "log.h"
#include "modbus_client.h"
#include "ota_manager.h"
#include "storage.h"
#include "ui_menu.h"
#include "wifi_manager.h"
#include "zigbee_coordinator.h"
#include <stdio.h>
#include <string.h>

#if NESSO_ENABLE_HW
#include <Arduino_Nesso_N1.h>
#include <esp_system.h>
#include "hal/brownout_ll.h"
#endif

enum UiScreen {
  UI_HOME = 0,
  UI_MENU,
  UI_OTA,
  UI_INFO,
  UI_WIFI_CONFIRM,
  UI_FACTORY_CONFIRM,
  UI_MODBUS_TEST,
  UI_ZIGBEE,
  UI_ZIGBEE_REMOVE,
  UI_BLE,
  UI_HEATPUMP,
  UI_HEATPUMP_EDIT
};

/* Lijstvolgorde op testscherm: Uit, Gereduceerd, Normaal, Extra, Terug */
static const uint16_t k_vent_test_modes[] = {VENT_OFF, VENT_REDUCED, VENT_NORMAL, VENT_EXTRA};

static AppConfigStore g_store;
static EventDedup g_dedup;
static BleProvStatus g_ble;
static OtaStatus g_ota;
static bool g_service_mode = false;
static bool g_post_prov_done = false;
static uint32_t g_last_home_ms = 0;
static UiScreen g_screen = UI_HOME;
static uint8_t g_menu_index = 0;
static uint8_t g_modbus_test_index = 0;
static bool g_modbus_job_pending = false;
static HeatpumpEditor g_hp_edit;
static HeatpumpEditor g_hp_edit_snapshot;
static uint8_t g_hp_row = 0;
static uint8_t g_zb_remove_slot = 0;
static uint8_t g_zb_row = 0;

#if NESSO_ENABLE_HW
static bool g_key1_latched = false;
static bool g_key2_latched = false;
#endif

static void start_ble_wifi_provision(bool reset_creds) {
  LOG_I("app", "Wi-Fi provision via BLE");
  zigbee_pause();
  ble_prov_set_reset_on_next_begin(reset_creds);
  if (ble_prov_begin(&g_ble, millis())) {
    g_service_mode = true;
    g_post_prov_done = false;
    g_screen = UI_BLE;
    display_show_ble_prov(g_ble.service_name, g_ble.pop);
  } else {
    g_screen = UI_HOME;
    display_show_status("Wi-Fi koppelen mislukt");
    zigbee_resume();
  }
}

static void start_normal_services() {
  /* Wi-Fi first; Zigbee starts later in poll() after STA is up + coex enable. */
  wifi_sta_begin();
  if (heatpump_config_is_ready(&g_store.heatpump)) {
    modbus_set_target(&g_store.heatpump);
  }
  zigbee_coordinator_begin(&g_store.registry, &g_dedup, &g_store);
  g_screen = UI_HOME;
  display_show_home();
}

static void do_factory_reset() {
  LOG_W("app", "factory reset requested");
  display_show_status("Bezig met reset…");
  wifi_erase_credentials();
  storage_factory_erase(); /* wis warmtepomp/Modbus + flags in NVS */
  storage_init_defaults(&g_store);
  delay(400);
#if NESSO_ENABLE_HW
  ESP.restart();
#endif
}

static void open_menu() {
  g_screen = UI_MENU;
  display_show_menu(g_menu_index);
}

static void open_heatpump_menu() {
  heatpump_editor_load(&g_hp_edit, &g_store.heatpump);
  g_hp_row = 0;
  g_screen = UI_HEATPUMP;
  display_show_heatpump(g_hp_row, &g_hp_edit, nullptr);
}

static void begin_heatpump_edit(HeatpumpEditorField field) {
  g_hp_edit_snapshot = g_hp_edit;
  heatpump_editor_begin_field(&g_hp_edit, field);
  g_screen = UI_HEATPUMP_EDIT;
  display_show_heatpump_edit(&g_hp_edit, nullptr);
}

static void finish_heatpump_edit(bool keep) {
  if (!keep) {
    g_hp_edit = g_hp_edit_snapshot;
  }
  g_screen = UI_HEATPUMP;
  display_show_heatpump(g_hp_row, &g_hp_edit, nullptr);
}

static void save_heatpump_from_editor() {
  HeatpumpConfig next = g_store.heatpump;
  const char *label = g_store.heatpump.label[0] ? g_store.heatpump.label : nullptr;
  if (!heatpump_editor_apply(&g_hp_edit, &next, label)) {
    display_show_heatpump(g_hp_row, &g_hp_edit, "Ongeldig IP/poort/unit");
    return;
  }
  if (!storage_save_heatpump(&g_store, &next)) {
    display_show_heatpump(g_hp_row, &g_hp_edit, "Opslaan mislukt");
    return;
  }
  display_bind_heatpump(&g_store.heatpump);
  modbus_set_target(&g_store.heatpump);
  display_show_heatpump(g_hp_row, &g_hp_edit, "Opgeslagen");
}

static void activate_heatpump_row() {
  switch (g_hp_row) {
  case 0:
    begin_heatpump_edit(HP_EDIT_IP);
    break;
  case 1:
    begin_heatpump_edit(HP_EDIT_PORT);
    break;
  case 2:
    begin_heatpump_edit(HP_EDIT_UNIT);
    break;
  case 3:
    save_heatpump_from_editor();
    break;
  default:
    g_screen = UI_MENU;
    display_show_menu(g_menu_index);
    break;
  }
}

static void heatpump_edit_next() {
  const uint8_t digits = heatpump_editor_digit_count(&g_hp_edit);
  if (g_hp_edit.cursor < digits) {
    g_hp_edit.cursor++;
  } else if (g_hp_edit.cursor == digits) {
    g_hp_edit.cursor = (uint8_t)(digits + 1);
  } else {
    g_hp_edit.cursor = 0;
  }
  display_show_heatpump_edit(&g_hp_edit, nullptr);
}

static void heatpump_edit_activate() {
  const uint8_t digits = heatpump_editor_digit_count(&g_hp_edit);
  if (g_hp_edit.cursor < digits) {
    heatpump_editor_inc_digit(&g_hp_edit);
    display_show_heatpump_edit(&g_hp_edit, nullptr);
    return;
  }
  finish_heatpump_edit(g_hp_edit.cursor == digits);
}

static void activate_menu_item() {
  switch (ui_menu_id_at(g_menu_index)) {
  case UI_MENU_HOME:
  case UI_MENU_CLOSE:
    g_screen = UI_HOME;
    display_show_home();
    break;
  case UI_MENU_WIFI:
    g_screen = UI_WIFI_CONFIRM;
    display_show_wifi_confirm();
    break;
  case UI_MENU_HEATPUMP:
    open_heatpump_menu();
    break;
  case UI_MENU_UPDATE:
    g_ota.availability = OTA_AVAIL_CHECKING;
    g_screen = UI_OTA;
    display_show_ota(&g_ota);
    ota_check_for_ui(&g_ota);
    display_show_ota(&g_ota);
    break;
  case UI_MENU_MODBUS_TEST:
    g_modbus_test_index = 0;
    g_screen = UI_MODBUS_TEST;
    if (heatpump_config_is_ready(&g_store.heatpump)) {
      modbus_set_target(&g_store.heatpump);
      display_show_modbus_test(g_modbus_test_index, nullptr);
    } else {
      display_show_modbus_test(4, "Eerst warmtepomp-IP");
    }
    break;
  case UI_MENU_ZIGBEE:
    g_zb_row = 0;
    g_screen = UI_ZIGBEE;
    display_show_zigbee(g_zb_row);
    break;
  case UI_MENU_INFO:
    g_screen = UI_INFO;
    display_show_info();
    break;
  case UI_MENU_FACTORY:
    g_screen = UI_FACTORY_CONFIRM;
    display_show_factory_confirm();
    break;
  default:
    break;
  }
}

static void activate_modbus_test() {
  if (g_modbus_test_index >= 4) {
    g_screen = UI_MENU;
    display_show_menu(g_menu_index);
    return;
  }
  if (!heatpump_config_is_ready(&g_store.heatpump)) {
    display_show_modbus_test(g_modbus_test_index, "Eerst warmtepomp-IP");
    return;
  }
  if (modbus_async_busy()) {
    display_show_modbus_test(g_modbus_test_index, "Nog bezig…");
    return;
  }
  modbus_set_target(&g_store.heatpump);
  const uint16_t mode = k_vent_test_modes[g_modbus_test_index];
  if (!modbus_async_start_write(mode)) {
    display_show_modbus_test(g_modbus_test_index, "Kon niet starten");
    return;
  }
  g_modbus_job_pending = true;
  display_show_modbus_test(g_modbus_test_index, "Bezig…");
}

static void poll_modbus_ui_result() {
  if (!g_modbus_job_pending || g_screen != UI_MODBUS_TEST) {
    return;
  }
  ModbusResult r = MB_OK;
  uint16_t mode = 0;
  if (!modbus_async_take_result(&r, &mode)) {
    return;
  }
  g_modbus_job_pending = false;
  char line[44];
  if (r == MB_OK) {
    snprintf(line, sizeof(line), "OK → %s", ventilation_mode_label(mode));
  } else {
    snprintf(line, sizeof(line), "%s", modbus_result_text(r));
  }
  display_show_modbus_test(g_modbus_test_index, line);
}

static uint8_t zigbee_menu_rows() {
  uint8_t occupied = 0;
  for (uint8_t i = 0; i < NESSO_MAX_SHELLY_SLOTS; ++i) {
    if (zigbee_shelly_slot_occupied(i)) {
      occupied++;
    }
  }
  return (uint8_t)(occupied + ((occupied > 0) ? 3 : 2)); /* join + bind? + wissen... + terug */
}

static int zigbee_slot_for_row(uint8_t row) {
  const uint8_t first_remove = (zigbee_shelly_count() > 0) ? 2 : 1;
  if (row < first_remove) {
    return -1;
  }
  uint8_t seen = 0;
  for (uint8_t i = 0; i < NESSO_MAX_SHELLY_SLOTS; ++i) {
    if (!zigbee_shelly_slot_occupied(i)) {
      continue;
    }
    seen++;
    if ((uint8_t)(first_remove + seen - 1) == row) {
      return (int)i;
    }
  }
  return -1;
}

static void activate_zigbee_row() {
  if (zigbee_join_is_open()) {
    zigbee_close_join();
    display_show_zigbee(g_zb_row);
    return;
  }
  if (zigbee_bind_is_open()) {
    zigbee_close_bind();
    display_show_zigbee(g_zb_row);
    return;
  }
  const uint8_t rows = zigbee_menu_rows();
  if (g_zb_row >= rows) {
    g_zb_row = 0;
  }
  if (g_zb_row == 0) {
    zigbee_open_join((uint8_t)NESSO_ZIGBEE_JOIN_WINDOW_S);
    display_show_zigbee(g_zb_row);
    return;
  }
  if (zigbee_shelly_count() > 0 && g_zb_row == 1) {
    zigbee_open_bind();
    display_show_zigbee(g_zb_row);
    return;
  }
  if (g_zb_row == (uint8_t)(rows - 1)) {
    g_screen = UI_MENU;
    display_show_menu(g_menu_index);
    return;
  }
  const int slot = zigbee_slot_for_row(g_zb_row);
  if (slot >= 0) {
    g_zb_remove_slot = (uint8_t)slot;
    g_screen = UI_ZIGBEE_REMOVE;
    display_show_zigbee_remove_confirm(g_zb_remove_slot);
  }
}

static void confirm_yes() {
  if (g_screen == UI_WIFI_CONFIRM) {
    start_ble_wifi_provision(true);
  } else if (g_screen == UI_FACTORY_CONFIRM) {
    do_factory_reset();
  } else if (g_screen == UI_ZIGBEE_REMOVE) {
    zigbee_remove_shelly_index(g_zb_remove_slot);
    g_zb_row = 0;
    g_screen = UI_ZIGBEE;
    display_show_zigbee(g_zb_row);
  }
}

static void confirm_no() {
  if (g_screen == UI_ZIGBEE_REMOVE) {
    g_screen = UI_ZIGBEE;
    display_show_zigbee(g_zb_row);
    return;
  }
  g_screen = UI_MENU;
  display_show_menu(g_menu_index);
}

static void handle_touch(const DisplayTouch *touch) {
  if (touch == nullptr || touch->kind == DISPLAY_TOUCH_NONE) {
    return;
  }
  if (g_screen == UI_MENU && touch->kind == DISPLAY_TOUCH_MENU_ROW) {
    if (touch->value >= 0 && touch->value < (int16_t)UI_MENU_COUNT) {
      g_menu_index = (uint8_t)touch->value;
      activate_menu_item();
    }
    return;
  }
  if (g_screen == UI_HEATPUMP && touch->kind == DISPLAY_TOUCH_HEATPUMP_ROW) {
    if (touch->value >= 0 && touch->value <= 4) {
      g_hp_row = (uint8_t)touch->value;
      activate_heatpump_row();
    }
    return;
  }
  if (g_screen == UI_HEATPUMP_EDIT) {
    if (touch->kind == DISPLAY_TOUCH_DIGIT) {
      if (g_hp_edit.cursor >= heatpump_editor_digit_count(&g_hp_edit)) {
        g_hp_edit.cursor = 0;
      }
      heatpump_editor_set_digit(&g_hp_edit, (uint8_t)touch->value);
      display_show_heatpump_edit(&g_hp_edit, nullptr);
    } else if (touch->kind == DISPLAY_TOUCH_BACKSPACE) {
      heatpump_editor_backspace(&g_hp_edit);
      display_show_heatpump_edit(&g_hp_edit, nullptr);
    } else if (touch->kind == DISPLAY_TOUCH_OK) {
      finish_heatpump_edit(true);
    } else if (touch->kind == DISPLAY_TOUCH_CANCEL) {
      finish_heatpump_edit(false);
    }
    return;
  }
  if (g_screen == UI_ZIGBEE && touch->kind == DISPLAY_TOUCH_ZIGBEE_SLOT) {
    if (touch->value >= 0) {
      g_zb_row = (uint8_t)touch->value;
      activate_zigbee_row();
    }
    return;
  }
  if ((g_screen == UI_WIFI_CONFIRM || g_screen == UI_FACTORY_CONFIRM ||
       g_screen == UI_ZIGBEE_REMOVE) &&
      (touch->kind == DISPLAY_TOUCH_CONFIRM_YES || touch->kind == DISPLAY_TOUCH_CONFIRM_NO)) {
    if (touch->kind == DISPLAY_TOUCH_CONFIRM_YES) {
      confirm_yes();
    } else {
      confirm_no();
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("=== Nesso serial ready ===");
#if NESSO_ENABLE_HW
  /* USB-powered Nesso: RF current spikes falsely trip BOD → reboot → "Geen Wi-Fi". */
  brownout_ll_ana_reset_enable(false);
  brownout_ll_reset_config(false, 0x3ff, BROWNOUT_RESET_LEVEL_SYSTEM);
  brownout_ll_intr_enable(false);
  brownout_ll_bod_enable(false);
  LOG_W("app", "reset_reason=%d", (int)esp_reset_reason());
#endif
  LOG_I("app", "boot %s schema=%u hw=%d", NESSO_FW_VERSION, NESSO_CONFIG_SCHEMA_VERSION,
        NESSO_ENABLE_HW);

  storage_load(&g_store);
  dispatcher_init(&g_dedup);
  ota_init(&g_ota, millis());
  ota_boot_validate_or_rollback(&g_ota, true);
  modbus_worker_begin();

  display_begin();
  display_bind_heatpump(&g_store.heatpump);

  wifi_sta_begin();
  if (wifi_has_saved_network() || g_store.wifi_provisioned || ble_prov_wifi_already_provisioned()) {
    g_store.wifi_provisioned = true;
    start_normal_services();
  } else {
    start_ble_wifi_provision(false);
  }
}

void loop() {
  uint32_t now = millis();

#if NESSO_ENABLE_HW
  const bool key1 = (digitalRead(KEY1) == LOW);
  const bool key2 = (digitalRead(KEY2) == LOW);

  if (key2 && !g_key2_latched) {
    g_key2_latched = true;
    if (g_screen == UI_BLE) {
      /* tijdens setup: negeren */
    } else if (g_screen == UI_MENU) {
      ui_menu_next(&g_menu_index);
      display_show_menu(g_menu_index);
    } else if (g_screen == UI_MODBUS_TEST) {
      g_modbus_test_index = (uint8_t)((g_modbus_test_index + 1) % 5);
      display_show_modbus_test(g_modbus_test_index, nullptr);
    } else if (g_screen == UI_HEATPUMP) {
      g_hp_row = (uint8_t)((g_hp_row + 1) % 5);
      display_show_heatpump(g_hp_row, &g_hp_edit, nullptr);
    } else if (g_screen == UI_HEATPUMP_EDIT) {
      heatpump_edit_next();
    } else if (g_screen == UI_ZIGBEE) {
      /* Tijdens join niet wegnavigeren — dat brak pairing + voelde als "terug naar menu". */
      if (zigbee_join_is_open()) {
        display_refresh_zigbee_join();
      } else if (zigbee_bind_is_open()) {
        display_refresh_zigbee_bind();
      } else {
        g_zb_row = (uint8_t)((g_zb_row + 1) % zigbee_menu_rows());
        display_show_zigbee(g_zb_row);
      }
    } else if (g_screen == UI_WIFI_CONFIRM || g_screen == UI_FACTORY_CONFIRM ||
               g_screen == UI_ZIGBEE_REMOVE) {
      confirm_no();
    } else {
      open_menu();
    }
  } else if (!key2) {
    g_key2_latched = false;
  }

  if (key1 && !g_key1_latched) {
    g_key1_latched = true;
    if (g_screen == UI_MENU) {
      activate_menu_item();
    } else if (g_screen == UI_MODBUS_TEST) {
      activate_modbus_test();
    } else if (g_screen == UI_HEATPUMP) {
      activate_heatpump_row();
    } else if (g_screen == UI_HEATPUMP_EDIT) {
      heatpump_edit_activate();
    } else if (g_screen == UI_ZIGBEE) {
      activate_zigbee_row();
    } else if (g_screen == UI_WIFI_CONFIRM || g_screen == UI_FACTORY_CONFIRM ||
               g_screen == UI_ZIGBEE_REMOVE) {
      confirm_yes();
    } else if (g_screen == UI_OTA) {
      if (g_ota.availability == OTA_AVAIL_UPDATE_AVAILABLE) {
        g_ota.state = OTA_DOWNLOAD;
        display_show_ota(&g_ota);
        if (!ota_apply_available(&g_ota)) {
          display_show_ota(&g_ota);
        }
      } else {
        open_menu();
      }
    } else if (g_screen == UI_HOME || g_screen == UI_INFO) {
      open_menu();
    }
  } else if (!key1) {
    g_key1_latched = false;
  }

  DisplayTouch touch;
  if (display_touch_poll(&touch)) {
    handle_touch(&touch);
  }
#else
  (void)g_service_mode;
#endif

  ble_prov_poll(&g_ble, now);

  if (g_ble.state == BLE_PROV_SUCCESS && !g_post_prov_done) {
    g_post_prov_done = true;
    g_service_mode = false;
    g_store.wifi_provisioned = true;
    storage_save(&g_store);
    start_normal_services();
  } else if (g_ble.state == BLE_PROV_FAILED || g_ble.state == BLE_PROV_TIMEOUT) {
    g_screen = UI_HOME;
    display_show_status(g_ble.state == BLE_PROV_TIMEOUT ? "Tijd verlopen — menu > Wi-Fi"
                                                       : "Mislukt — menu > Wi-Fi");
    zigbee_resume();
    g_ble.state = BLE_PROV_IDLE;
  }

  if (!ble_prov_is_active(&g_ble)) {
    zigbee_coordinator_poll();
    static uint32_t last_home_draw_ms = 0;
    static uint32_t last_zb_draw_ms = 0;
    static bool last_zb_join_open = false;
    static bool last_zb_bind_open = false;
    static char last_zb_event[48] = "";
    const char *zb_ev = zigbee_last_event();
    const bool zb_event_changed = (zb_ev != nullptr) && (strcmp(last_zb_event, zb_ev) != 0);
    if (zb_event_changed) {
      snprintf(last_zb_event, sizeof(last_zb_event), "%s", zb_ev);
    }
    if (zigbee_pairing_busy() && g_screen != UI_ZIGBEE) {
      g_screen = UI_ZIGBEE;
      display_show_zigbee(g_zb_row);
    }
    if (g_screen == UI_HOME && !g_service_mode &&
        ((now - last_home_draw_ms) > 5000 || zb_event_changed)) {
      last_home_draw_ms = now;
      display_show_home(); /* ook zonder Wi-Fi, zodat status klopt */
    }
    const bool zb_join_open = zigbee_join_is_open();
    const bool zb_bind_open = zigbee_bind_is_open();
    if (g_screen == UI_ZIGBEE &&
        ((last_zb_join_open && !zb_join_open) || (last_zb_bind_open && !zb_bind_open) ||
         zb_event_changed)) {
      display_show_zigbee(g_zb_row);
    }
    last_zb_join_open = zb_join_open;
    last_zb_bind_open = zb_bind_open;
    if (g_screen == UI_ZIGBEE && zb_join_open && (now - last_zb_draw_ms) > 1000) {
      last_zb_draw_ms = now;
      display_refresh_zigbee_join();
    }
    if (g_screen == UI_ZIGBEE && zb_bind_open && (now - last_zb_draw_ms) > 1000) {
      last_zb_draw_ms = now;
      display_refresh_zigbee_bind();
    }
  }
  wifi_sta_poll();
  modbus_poll();
  poll_modbus_ui_result();
  ota_poll(&g_ota, now);
  delay(40);
}
