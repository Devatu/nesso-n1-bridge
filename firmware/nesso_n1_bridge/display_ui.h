#ifndef NESSO_DISPLAY_UI_H
#define NESSO_DISPLAY_UI_H

#include "heatpump_config.h"
#include "heatpump_editor.h"
#include "ota_manager.h"
#include "ui_menu.h"
#include <stdbool.h>
#include <stdint.h>

enum DisplayTouchKind {
  DISPLAY_TOUCH_NONE = 0,
  DISPLAY_TOUCH_MENU_ROW,
  DISPLAY_TOUCH_HEATPUMP_ROW,
  DISPLAY_TOUCH_DIGIT,
  DISPLAY_TOUCH_BACKSPACE,
  DISPLAY_TOUCH_OK,
  DISPLAY_TOUCH_CANCEL,
  DISPLAY_TOUCH_ZIGBEE_SLOT,
  DISPLAY_TOUCH_CONFIRM_YES,
  DISPLAY_TOUCH_CONFIRM_NO
};

struct DisplayTouch {
  DisplayTouchKind kind;
  int16_t value;
};

bool display_begin();
void display_bind_heatpump(HeatpumpConfig *hp);
bool display_touch_poll(DisplayTouch *out);
void display_show_status(const char *line);
void display_show_service_qr(const char *payload);
void display_show_ble_prov(const char *service_name, const char *pop);
void display_show_home();
void display_show_ota(const OtaStatus *ota);
void display_show_menu(uint8_t selected);
void display_show_info();
void display_show_factory_confirm();
void display_show_wifi_confirm();
void display_show_zigbee(uint8_t selected);
void display_refresh_zigbee_join();
void display_refresh_zigbee_bind();
void display_show_zigbee_remove_confirm(uint8_t slot);
/* index 0..3 = modes, 4 = terug; status mag nullptr zijn */
void display_show_modbus_test(uint8_t selected, const char *status);
void display_show_heatpump(uint8_t selected, const HeatpumpEditor *ed, const char *status);
void display_show_heatpump_edit(const HeatpumpEditor *ed, const char *status);

#endif
