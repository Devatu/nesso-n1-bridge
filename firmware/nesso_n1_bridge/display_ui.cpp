#include "display_ui.h"
#include "app_config.h"
#include "log.h"
#include "modbus_client.h"
#include "wifi_manager.h"
#include "zigbee_coordinator.h"
#include <stdio.h>
#include <string.h>

#if NESSO_ENABLE_HW
#include <Arduino_Nesso_N1.h>
#include <lgfx/utility/lgfx_qrcode.h>

static NessoDisplay g_display;
static NessoTouch g_touch;
static bool g_ok = false;
static bool g_touch_ok = false;
static bool g_touch_down = false;
static HeatpumpConfig *g_hp = nullptr;

enum DisplayHitScreen {
  HIT_NONE = 0,
  HIT_MENU,
  HIT_HEATPUMP,
  HIT_HEATPUMP_EDIT,
  HIT_ZIGBEE,
  HIT_CONFIRM
};

static DisplayHitScreen g_hit_screen = HIT_NONE;
static uint8_t g_hit_menu_start = 0;
static uint8_t g_hit_zb_slots[NESSO_MAX_SHELLY_SLOTS];
static uint8_t g_hit_zb_count = 0;

/* Gedimde QR: backlight is alleen aan/uit; minder wit = minder camera-glare. */
static const uint16_t kQrLight = 0x5ACB;
static const uint16_t kQrDark = TFT_BLACK;

static void clear_screen() {
  g_hit_screen = HIT_NONE;
  g_display.fillScreen(TFT_BLACK);
  g_display.setTextWrap(false);
}

static void draw_qr_dimmed(const char *payload, int32_t x, int32_t y, int32_t w) {
  if (payload == nullptr || w <= 0) {
    return;
  }
  for (uint8_t version = 1; version <= 40; ++version) {
    QRCode qrcode;
    auto *qrcodeData = (uint8_t *)alloca(lgfx_qrcode_getBufferSize(version));
    if (0 != lgfx_qrcode_initText(&qrcode, qrcodeData, version, 0, payload)) {
      continue;
    }
    const int_fast16_t thickness = w / qrcode.size;
    if (thickness <= 0) {
      break;
    }
    const int_fast16_t lineLength = qrcode.size * thickness;
    const int_fast16_t offset = (w - lineLength) >> 1;

    g_display.fillRect(x, y, w, w, kQrLight);
    int_fast16_t dy = y + offset;
    for (int_fast16_t iy = 0; iy < qrcode.size; ++iy) {
      int_fast16_t dx = x + offset;
      for (int_fast16_t ix = 0; ix < qrcode.size; ++ix) {
        if (lgfx_qrcode_getModule(&qrcode, ix, iy)) {
          g_display.fillRect(dx, dy, thickness, thickness, kQrDark);
        }
        dx += thickness;
      }
      dy += thickness;
    }
    break;
  }
}

static void footer(const char *text) {
  g_display.setTextColor(TFT_DARKGREY);
  g_display.setTextSize(1);
  g_display.setCursor(6, 118);
  g_display.print(text ? text : "");
}

static void draw_header(const char *title) {
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(2);
  g_display.setCursor(6, 6);
  g_display.print(title ? title : "Qvantum");
}

/* Verticale label rechts naast de groene knop (1 char per regel). */
static void draw_vertical_label(int x, int y0, const char *text, uint16_t color) {
  if (text == nullptr || text[0] == '\0') {
    return;
  }
  g_display.setTextColor(color);
  g_display.setTextSize(1);
  int y = y0;
  for (const char *p = text; *p; ++p) {
    char ch[2] = {*p, '\0'};
    g_display.setCursor(x, y);
    g_display.print(ch);
    y += 12;
  }
}

/* Knop2 boven → hint rechtsboven; knop1 rechts → verticale hint. */
static void draw_nav_cues(const char *top_cue, const char *side_cue) {
  g_display.setTextSize(1);
  if (top_cue != nullptr && top_cue[0] != '\0') {
    const int w = (int)strlen(top_cue) * 6;
    const int x = 240 - 4 - w; /* zo ver mogelijk naar rechts */
    g_display.setTextColor(TFT_DARKGREY);
    g_display.setCursor(x < 0 ? 0 : x, 10);
    g_display.print(top_cue);
  }
  if (side_cue != nullptr && side_cue[0] != '\0') {
    const int n = (int)strlen(side_cue);
    const int y0 = (135 - n * 12) / 2;
    draw_vertical_label(228, y0 < 28 ? 28 : y0, side_cue, TFT_GREEN);
  }
}
#endif

bool display_touch_poll(DisplayTouch *out) {
  if (out == nullptr) {
    return false;
  }
  out->kind = DISPLAY_TOUCH_NONE;
  out->value = 0;
#if NESSO_ENABLE_HW
  if (!g_ok || !g_touch_ok) {
    return false;
  }
  int16_t raw_x = 0;
  int16_t raw_y = 0;
  const bool down = g_touch.read(raw_x, raw_y);
  if (!down) {
    g_touch_down = false;
    return false;
  }
  if (g_touch_down) {
    return false;
  }
  g_touch_down = true;

  /* Panel is 135x240; UI gebruikt rotation 1 (240x135). */
  int16_t x = raw_y;
  int16_t y = (int16_t)(134 - raw_x);
  if (x < 0) {
    x = 0;
  }
  if (y < 0) {
    y = 0;
  }
  if (x > 239) {
    x = 239;
  }
  if (y > 134) {
    y = 134;
  }

  if (g_hit_screen == HIT_MENU) {
    if (x < 210 && y >= 28 && y < 120) {
      const int row = (y - 30) / 22;
      if (row >= 0 && row < 4) {
        out->kind = DISPLAY_TOUCH_MENU_ROW;
        out->value = (int16_t)(g_hit_menu_start + row);
        return true;
      }
    }
  } else if (g_hit_screen == HIT_HEATPUMP) {
    if (x < 210 && y >= 26 && y < 126) {
      const int row = (y - 28) / 18;
      if (row >= 0 && row < 5) {
        out->kind = DISPLAY_TOUCH_HEATPUMP_ROW;
        out->value = (int16_t)row;
        return true;
      }
    }
  } else if (g_hit_screen == HIT_HEATPUMP_EDIT) {
    /* 4x4: 1 2 3 ⌫ / 4 5 6 OK / 7 8 9 X / _ 0 _ _ */
    if (y >= 38 && y < 134 && x >= 4 && x < 236) {
      const int col = (x - 4) / 58;
      const int row = (y - 38) / 24;
      if (col >= 0 && col < 4 && row >= 0 && row < 4) {
        static const int8_t keys[4][4] = {
            {1, 2, 3, -1}, {4, 5, 6, -2}, {7, 8, 9, -3}, {-4, 0, -4, -4}};
        const int8_t key = keys[row][col];
        if (key >= 0) {
          out->kind = DISPLAY_TOUCH_DIGIT;
          out->value = key;
          return true;
        }
        if (key == -1) {
          out->kind = DISPLAY_TOUCH_BACKSPACE;
          return true;
        }
        if (key == -2) {
          out->kind = DISPLAY_TOUCH_OK;
          return true;
        }
        if (key == -3) {
          out->kind = DISPLAY_TOUCH_CANCEL;
          return true;
        }
      }
    }
  } else if (g_hit_screen == HIT_ZIGBEE) {
    if (!zigbee_join_is_open() && x < 210 && y >= 48 && y < 122) {
      const int row = (y - 48) / 18;
      if (row >= 0 && row < 4) {
        out->kind = DISPLAY_TOUCH_ZIGBEE_SLOT;
        out->value = (int16_t)(g_hit_menu_start + row);
        return true;
      }
    }
  } else if (g_hit_screen == HIT_CONFIRM) {
    if (y >= 90) {
      out->kind = (x < 120) ? DISPLAY_TOUCH_CONFIRM_NO : DISPLAY_TOUCH_CONFIRM_YES;
      return true;
    }
  }
  return false;
#else
  return false;
#endif
}

void display_bind_heatpump(HeatpumpConfig *hp) {
#if NESSO_ENABLE_HW
  g_hp = hp;
#else
  (void)hp;
#endif
}

bool display_begin() {
#if NESSO_ENABLE_HW
  g_ok = g_display.begin();
  if (!g_ok) {
    LOG_E("display", "NessoDisplay begin failed");
    return false;
  }
  g_touch_ok = g_touch.begin();
  if (!g_touch_ok) {
    LOG_W("display", "NessoTouch begin failed; KEY1/KEY2 blijven werken");
  }
  g_display.setRotation(1);
  clear_screen();
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(2);
  g_display.setCursor(6, 48);
  g_display.print("Qvantum");
  g_display.setTextColor(TFT_DARKGREY);
  g_display.setTextSize(1);
  g_display.setCursor(6, 78);
  g_display.print("Even geduld…");
  LOG_I("display", "OK 240x135");
  return true;
#else
  LOG_W("display", "scaffold (no panel)");
  return false;
#endif
}

void display_show_status(const char *line) {
  LOG_I("display", "%s", line ? line : "");
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  display_show_home();
  if (line && line[0]) {
    g_display.setTextColor(TFT_YELLOW);
    g_display.setTextSize(1);
    g_display.setCursor(6, 118);
    g_display.print(line);
  }
#else
  (void)line;
#endif
}

void display_show_service_qr(const char *payload) {
  display_show_ble_prov(payload, nullptr);
}

void display_show_ble_prov(const char *service_name, const char *pop) {
  LOG_I("display", "BLE setup screen + QR");
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();

  const char *name = service_name && service_name[0] ? service_name : "PROV_NESSO";
  const char *code = pop && pop[0] ? pop : "--------";

  /* Espressif BLE Prov app QR payload (zie WiFiProv::printQR). */
  char payload[160];
  snprintf(payload, sizeof(payload),
           "{\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"ble\"}", name, code);

  /* Links: korte uitleg + code. Rechts: gedimde QR (minder glare). */
  g_display.setTextColor(0x5ACB);
  g_display.setTextSize(1);
  g_display.setCursor(4, 4);
  g_display.print("Stap 1: Wi-Fi");

  g_display.setTextColor(0x8410);
  g_display.setCursor(4, 22);
  g_display.print("1. Open ESP BLE");
  g_display.setCursor(4, 34);
  g_display.print("   Provisioning");
  g_display.setCursor(4, 50);
  g_display.print("2. Scan QR-code");
  g_display.setCursor(4, 66);
  g_display.print("   of vul code in:");

  g_display.setTextColor(0xC600); /* gedempt geel */
  g_display.setTextSize(2);
  g_display.setCursor(4, 84);
  g_display.print(code);

  g_display.setTextColor(TFT_DARKGREY);
  g_display.setTextSize(1);
  g_display.setCursor(4, 118);
  g_display.printf("%s", name);

  draw_qr_dimmed(payload, 122, 6, 112);
#else
  (void)service_name;
  (void)pop;
#endif
}

void display_show_home() {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();
  g_hit_screen = HIT_NONE;
  draw_header("Qvantum");
  draw_nav_cues("^Menu", "Kies");

  char ip[20];
  const bool wifi_ok = wifi_sta_ip(ip, sizeof(ip));
  const bool hp_ok = g_hp != nullptr && heatpump_config_is_ready(g_hp);

  g_display.setTextSize(1);
  const char *zb_ev = zigbee_last_event();
  if (wifi_ok) {
    g_display.setTextColor(TFT_GREEN);
    g_display.setCursor(6, 30);
    g_display.print("Wi-Fi OK");
    if (!hp_ok) {
      g_display.setTextColor(TFT_YELLOW);
      g_display.setCursor(6, 46);
      g_display.print("Stap 2: Menu > Warmtepomp");
      g_display.setTextColor(TFT_WHITE);
      g_display.setCursor(6, 66);
      g_display.print("IP, poort en unit ID");
      g_display.setTextColor(TFT_DARKGREY);
      g_display.setCursor(6, 86);
      g_display.print("op dit scherm invullen");
      g_display.setCursor(6, 104);
      g_display.printf("Nesso %s", ip);
    } else {
      g_display.setTextColor(TFT_GREEN);
      g_display.setCursor(6, 46);
      g_display.print("Warmtepomp: ingesteld");
      g_display.setTextColor(TFT_WHITE);
      g_display.setCursor(6, 64);
      g_display.printf("%s  unit %u", g_hp->ipv4, (unsigned)g_hp->unit_id);
      g_display.setTextColor(TFT_DARKGREY);
      g_display.setCursor(6, 86);
      g_display.printf("Nesso %s", ip);
    }
  } else {
    g_display.setTextColor(TFT_ORANGE);
    g_display.setCursor(6, 42);
    g_display.print("Geen Wi-Fi");
    g_display.setTextColor(TFT_WHITE);
    g_display.setCursor(6, 62);
    if (zigbee_pairing_busy()) {
      g_display.print("Zigbee koppelen bezig");
    } else if (zigbee_is_running()) {
      g_display.print("Zigbee aan, Wi-Fi volgt");
    } else {
      g_display.print("Menu > Wi-Fi opnieuw");
    }
  }
  if (zb_ev != nullptr && zb_ev[0] != '\0') {
    g_display.setTextColor(TFT_CYAN);
    g_display.setCursor(6, 118);
    g_display.print(zb_ev);
  }
#endif
}

void display_show_menu(uint8_t selected) {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  if (selected >= (uint8_t)UI_MENU_COUNT) {
    selected = 0;
  }
  clear_screen();
  g_hit_screen = HIT_MENU;
  draw_header("Menu");
  draw_nav_cues("^Volgende", "Kies");

  /* 4 regels; rechtsruimte vrijhouden voor verticaal "Kies". */
  const int window = 4;
  const int row_w = 200;
  int start = (int)selected - 1;
  if (start < 0) {
    start = 0;
  }
  if (start > (int)UI_MENU_COUNT - window) {
    start = (int)UI_MENU_COUNT - window;
  }
  if (start < 0) {
    start = 0;
  }
  g_hit_menu_start = (uint8_t)start;

  g_display.setTextSize(1);
  for (int i = 0; i < window && (start + i) < (int)UI_MENU_COUNT; i++) {
    const uint8_t idx = (uint8_t)(start + i);
    const int y = 32 + i * 22;
    if (idx == selected) {
      g_display.fillRect(4, y - 2, row_w, 18, TFT_NAVY);
      g_display.setTextColor(TFT_YELLOW);
      g_display.setCursor(8, y);
      g_display.printf("> %s", ui_menu_label(ui_menu_id_at(idx)));
    } else {
      g_display.setTextColor(TFT_WHITE);
      g_display.setCursor(8, y);
      g_display.printf("  %s", ui_menu_label(ui_menu_id_at(idx)));
    }
  }
#else
  (void)selected;
#endif
}

void display_show_info() {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(2);
  g_display.setCursor(6, 4);
  g_display.print("Info");
  draw_nav_cues("^Menu", "Kies");
  g_display.setTextColor(TFT_WHITE);
  g_display.setTextSize(1);
  g_display.setCursor(6, 36);
  g_display.printf("FW %s", NESSO_FW_VERSION);
  g_display.setCursor(6, 52);
  g_display.printf("Product %s", NESSO_PRODUCT_ID);
  char ip[20];
  if (wifi_sta_ip(ip, sizeof(ip))) {
    g_display.setCursor(6, 68);
    g_display.printf("IP %s", ip);
  } else {
    g_display.setCursor(6, 68);
    g_display.print("IP —");
  }
  if (g_hp != nullptr && heatpump_config_is_ready(g_hp)) {
    g_display.setCursor(6, 84);
    g_display.printf("WP %s:%u", g_hp->ipv4, (unsigned)g_hp->tcp_port);
  }
#endif
}

void display_show_factory_confirm() {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();
  g_hit_screen = HIT_CONFIRM;
  g_display.setTextColor(TFT_ORANGE);
  g_display.setTextSize(2);
  g_display.setCursor(6, 8);
  g_display.print("Reset?");
  draw_nav_cues("^Nee", "Ja");
  g_display.setTextColor(TFT_WHITE);
  g_display.setTextSize(1);
  g_display.setCursor(6, 44);
  g_display.print("Wi-Fi en warmtepomp-");
  g_display.setCursor(6, 60);
  g_display.print("instellingen wissen.");
#endif
}

void display_show_wifi_confirm() {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();
  g_hit_screen = HIT_CONFIRM;
  g_display.setTextColor(TFT_ORANGE);
  g_display.setTextSize(2);
  g_display.setCursor(6, 8);
  g_display.print("Wi-Fi opnieuw?");
  draw_nav_cues("^Nee", "Ja");
  g_display.setTextColor(TFT_WHITE);
  g_display.setTextSize(1);
  g_display.setCursor(6, 44);
  g_display.print("Huidig netwerk wissen");
  g_display.setCursor(6, 60);
  g_display.print("en opnieuw koppelen");
  g_display.setCursor(6, 76);
  g_display.print("via de telefoon-app.");
#endif
}

void display_refresh_zigbee_join() {
#if NESSO_ENABLE_HW
  if (!g_ok || !zigbee_join_is_open()) {
    return;
  }
  g_display.fillRect(6, 64, 200, 12, TFT_BLACK);
  g_display.setTextSize(1);
  g_display.setTextColor(TFT_YELLOW);
  g_display.setCursor(6, 64);
  g_display.printf("Join open: %us", (unsigned)zigbee_join_remaining_s());
  g_display.fillRect(6, 48, 228, 12, TFT_BLACK);
  g_display.setTextColor(wifi_sta_connected() ? TFT_GREEN : TFT_ORANGE);
  g_display.setCursor(6, 48);
  g_display.print(wifi_sta_connected() ? "Wi-Fi OK tijdens join" : "Wi-Fi herstelt, join gaat door");
#endif
}

void display_refresh_zigbee_bind() {
#if NESSO_ENABLE_HW
  if (!g_ok || !zigbee_bind_is_open()) {
    return;
  }
  g_display.fillRect(6, 64, 200, 12, TFT_BLACK);
  g_display.setTextSize(1);
  g_display.setTextColor(TFT_YELLOW);
  g_display.setCursor(6, 64);
  g_display.printf("Bind open: %us", (unsigned)zigbee_bind_remaining_s());
  g_display.fillRect(6, 48, 228, 12, TFT_BLACK);
  g_display.setTextColor(wifi_sta_connected() ? TFT_GREEN : TFT_ORANGE);
  g_display.setCursor(6, 48);
  g_display.print(wifi_sta_connected() ? "Wi-Fi OK tijdens bind" : "Wi-Fi herstelt, bind gaat door");
  const char *zb_ev = zigbee_last_event();
  if (zb_ev != nullptr && zb_ev[0] != '\0') {
    g_display.fillRect(6, 114, 220, 12, TFT_BLACK);
    g_display.setTextColor(TFT_CYAN);
    g_display.setCursor(6, 114);
    g_display.print(zb_ev);
  }
#endif
}

void display_show_zigbee(uint8_t selected) {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(2);
  g_display.setCursor(6, 4);
  g_display.print("Zigbee");

  const bool joining = zigbee_join_is_open();
  const bool binding = zigbee_bind_is_open();
  /* Tijdens join/bind: geen ^Menu — per ongeluk wegdrukken breekt pairing. */
  draw_nav_cues((joining || binding) ? "^Wacht" : "^Volgende",
                (joining || binding) ? "Stop" : "Kies");

  g_display.setTextSize(1);
  g_display.setTextColor(TFT_WHITE);
  g_display.setCursor(6, 32);
  g_display.printf("Gekoppeld: %d / %d", zigbee_shelly_count(), NESSO_MAX_SHELLY_SLOTS);

  if (!zigbee_is_running()) {
    g_display.setTextColor(TFT_ORANGE);
    g_display.setCursor(6, 50);
    g_display.print("Radio uit of gepauzeerd");
    return;
  }

  if (joining) {
    g_display.setTextColor(wifi_sta_connected() ? TFT_GREEN : TFT_ORANGE);
    g_display.setCursor(6, 48);
    g_display.print(wifi_sta_connected() ? "Wi-Fi OK tijdens join" : "Wi-Fi herstelt, join gaat door");
    g_display.setTextColor(TFT_YELLOW);
    g_display.setCursor(6, 64);
    g_display.printf("Join open: %us", (unsigned)zigbee_join_remaining_s());
    g_display.setTextColor(TFT_DARKGREY);
    g_display.setCursor(6, 82);
    g_display.print("Shelly: 5x knop (paars LED)");
    g_display.setCursor(6, 98);
    g_display.print("Dichtbij houden; groen=OK");
    g_display.setCursor(6, 114);
    g_display.print("Groene knop = join stoppen");
    return;
  }

  if (binding) {
    g_display.setTextColor(wifi_sta_connected() ? TFT_GREEN : TFT_ORANGE);
    g_display.setCursor(6, 48);
    g_display.print(wifi_sta_connected() ? "Wi-Fi OK tijdens bind" : "Wi-Fi herstelt, bind gaat door");
    g_display.setTextColor(TFT_YELLOW);
    g_display.setCursor(6, 64);
    g_display.printf("Bind open: %us", (unsigned)zigbee_bind_remaining_s());
    g_display.setTextColor(TFT_DARKGREY);
    g_display.setCursor(6, 82);
    g_display.print("Per knop: 2x + vasthouden");
    g_display.setCursor(6, 98);
    g_display.print("Paars, daarna groen = OK");
    g_display.setTextColor(TFT_CYAN);
    g_display.setCursor(6, 114);
    const char *zb_ev = zigbee_last_event();
    g_display.print((zb_ev != nullptr && zb_ev[0] != '\0') ? zb_ev : "Groene knop = bind stoppen");
    return;
  }

  g_hit_screen = HIT_ZIGBEE;
  g_hit_zb_count = 0;
  for (uint8_t i = 0; i < NESSO_MAX_SHELLY_SLOTS; ++i) {
    if (zigbee_shelly_slot_occupied(i)) {
      g_hit_zb_slots[g_hit_zb_count++] = i;
    }
  }
  const uint8_t extra = (g_hit_zb_count > 0) ? 3 : 2; /* join + bind? + wissen... + terug */
  const uint8_t rows = (uint8_t)(g_hit_zb_count + extra);
  if (selected >= rows) {
    selected = 0;
  }

  const int window = 4;
  int start = (int)selected - 1;
  if (start < 0) {
    start = 0;
  }
  if (start > (int)rows - window) {
    start = (int)rows - window;
  }
  if (start < 0) {
    start = 0;
  }
  g_hit_menu_start = (uint8_t)start;

  for (int i = 0; i < window && (start + i) < (int)rows; ++i) {
    const uint8_t idx = (uint8_t)(start + i);
    const int y = 50 + i * 18;
    char line[28];
    if (idx == 0) {
      snprintf(line, sizeof(line), "Join openen");
    } else if (g_hit_zb_count > 0 && idx == 1) {
      snprintf(line, sizeof(line), "Binden");
    } else if (idx == (uint8_t)(rows - 1)) {
      snprintf(line, sizeof(line), "Terug");
    } else {
      const uint8_t slot = g_hit_zb_slots[idx - ((g_hit_zb_count > 0) ? 2 : 1)];
      char label[16];
      zigbee_shelly_slot_label(slot, label, sizeof(label));
      snprintf(line, sizeof(line), "Wis %u %s", (unsigned)(slot + 1), label);
    }
    if (idx == selected) {
      g_display.fillRect(4, y - 1, 200, 16, TFT_NAVY);
      g_display.setTextColor(TFT_YELLOW);
      g_display.setCursor(8, y);
      g_display.print("> ");
    } else {
      g_display.setTextColor(TFT_WHITE);
      g_display.setCursor(8, y);
      g_display.print("  ");
    }
    g_display.print(line);
  }
  const char *zb_ev = zigbee_last_event();
  if (zb_ev != nullptr && zb_ev[0] != '\0') {
    g_display.setTextColor(TFT_CYAN);
    g_display.setCursor(6, 118);
    g_display.print(zb_ev);
  }
#else
  (void)selected;
#endif
}

void display_show_modbus_test(uint8_t selected, const char *status) {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  /* 0 Uit, 1 Gereduceerd, 2 Normaal, 3 Extra, 4 Terug — zelfde volgorde als knoppen later */
  static const uint16_t k_modes[] = {VENT_OFF, VENT_REDUCED, VENT_NORMAL, VENT_EXTRA};
  if (selected > 4) {
    selected = 4;
  }

  clear_screen();
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(2);
  g_display.setCursor(6, 4);
  g_display.print("Ventilatie");
  draw_nav_cues("^Volgende", "Kies");

  g_display.setTextSize(1);
  for (uint8_t i = 0; i < 5; i++) {
    const int y = 28 + (int)i * 14;
    if (i == selected) {
      g_display.fillRect(4, y - 1, 200, 13, TFT_NAVY);
      g_display.setTextColor(TFT_YELLOW);
      g_display.setCursor(8, y);
      g_display.print("> ");
    } else {
      g_display.setTextColor(TFT_WHITE);
      g_display.setCursor(8, y);
      g_display.print("  ");
    }
    if (i < 4) {
      g_display.printf("%s (%u)", ventilation_mode_label(k_modes[i]), (unsigned)k_modes[i]);
    } else {
      g_display.print("Terug");
    }
  }
  if (status && status[0]) {
    g_display.setTextColor(TFT_ORANGE);
    g_display.setCursor(6, 102);
    g_display.print(status);
  }
#else
  (void)selected;
  (void)status;
#endif
}

void display_show_ota(const OtaStatus *ota) {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(2);
  g_display.setCursor(6, 4);
  g_display.print("Software");

  const bool update_ready =
      ota != nullptr && ota->availability == OTA_AVAIL_UPDATE_AVAILABLE;
  const bool downloading = ota != nullptr && ota->state == OTA_DOWNLOAD;

  if (downloading) {
    g_display.setTextColor(TFT_YELLOW);
    g_display.setTextSize(1);
    g_display.setCursor(6, 52);
    g_display.print("Bezig met installeren…");
    g_display.setTextColor(TFT_DARKGREY);
    g_display.setCursor(6, 72);
    g_display.print("Even geduld, herstart volgt.");
    footer("Niet uitschakelen");
    return;
  }

  draw_nav_cues("^Menu", update_ready ? "Ja" : "Kies");

  g_display.setTextColor(TFT_WHITE);
  g_display.setTextSize(1);
  g_display.setCursor(6, 30);
  g_display.printf("Nu: %s", ota ? ota->current_version : "?");

  const char *msg = "Nog niet gecontroleerd";
  uint16_t color = TFT_WHITE;
  if (ota != nullptr) {
    switch (ota->availability) {
    case OTA_AVAIL_CHECKING:
      msg = "Bezig met controleren…";
      color = TFT_YELLOW;
      break;
    case OTA_AVAIL_UP_TO_DATE:
      msg = "Je hebt de nieuwste versie";
      color = TFT_GREEN;
      break;
    case OTA_AVAIL_UPDATE_AVAILABLE:
      msg = "Nieuwe firmware beschikbaar";
      color = TFT_YELLOW;
      break;
    case OTA_AVAIL_OFFLINE:
      msg = "Geen Wi-Fi voor check";
      color = TFT_ORANGE;
      break;
    case OTA_AVAIL_ERROR:
      msg = ota->last_error[0] ? ota->last_error : "Geen updateinfo (nog)";
      color = TFT_ORANGE;
      break;
    default:
      break;
    }
    if (ota->remote_version[0] && update_ready) {
      g_display.setCursor(6, 46);
      g_display.printf("Nieuw: %s", ota->remote_version);
    }
  }
  g_display.setTextColor(color);
  g_display.setCursor(6, update_ready ? 62 : 52);
  g_display.print(msg);
  if (update_ready) {
    g_display.setTextColor(TFT_DARKGREY);
    g_display.setCursor(6, 86);
    g_display.print("Groene knop = installeren");
  }
#else
  (void)ota;
#endif
}

void display_show_zigbee_remove_confirm(uint8_t slot) {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  clear_screen();
  g_hit_screen = HIT_CONFIRM;
  g_display.setTextColor(TFT_ORANGE);
  g_display.setTextSize(2);
  g_display.setCursor(6, 8);
  g_display.print("Wissen?");
  draw_nav_cues("^Nee", "Ja");
  g_display.setTextColor(TFT_WHITE);
  g_display.setTextSize(1);
  g_display.setCursor(6, 44);
  char label[16];
  if (zigbee_shelly_slot_label(slot, label, sizeof(label))) {
    g_display.printf("Knop %u: %s", (unsigned)(slot + 1), label);
  } else {
    g_display.printf("Knop %u", (unsigned)(slot + 1));
  }
  g_display.setCursor(6, 64);
  g_display.print("Allowlist-slot vrijmaken.");
  g_display.setTextColor(TFT_DARKGREY);
  g_display.setCursor(6, 100);
  g_display.print("Tik links=nee  rechts=ja");
#else
  (void)slot;
#endif
}

void display_show_heatpump(uint8_t selected, const HeatpumpEditor *ed, const char *status) {
#if NESSO_ENABLE_HW
  if (!g_ok) {
    return;
  }
  if (selected > 4) {
    selected = 4;
  }
  clear_screen();
  g_hit_screen = HIT_HEATPUMP;
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(2);
  g_display.setCursor(6, 4);
  g_display.print("Warmtepomp");
  draw_nav_cues("^Volgende", "Kies");

  char ip[16] = "—";
  char port[8] = "502";
  char unit[8] = "1";
  if (ed != nullptr) {
    heatpump_editor_format_ip(ed, ip, sizeof(ip));
    heatpump_editor_format_port(ed, port, sizeof(port));
    heatpump_editor_format_unit(ed, unit, sizeof(unit));
  }
  char rows[5][28];
  snprintf(rows[0], sizeof(rows[0]), "IP  %s", ip);
  snprintf(rows[1], sizeof(rows[1]), "Poort  %s", port);
  snprintf(rows[2], sizeof(rows[2]), "Unit  %s", unit);
  snprintf(rows[3], sizeof(rows[3]), "Opslaan");
  snprintf(rows[4], sizeof(rows[4]), "Terug");

  g_display.setTextSize(1);
  for (uint8_t i = 0; i < 5; ++i) {
    const int y = 28 + (int)i * 18;
    if (i == selected) {
      g_display.fillRect(4, y - 1, 200, 16, TFT_NAVY);
      g_display.setTextColor(TFT_YELLOW);
      g_display.setCursor(8, y);
      g_display.print("> ");
    } else {
      g_display.setTextColor(TFT_WHITE);
      g_display.setCursor(8, y);
      g_display.print("  ");
    }
    g_display.print(rows[i]);
  }
  if (status && status[0]) {
    g_display.setTextColor(TFT_ORANGE);
    g_display.setCursor(6, 118);
    g_display.print(status);
  }
#else
  (void)selected;
  (void)ed;
  (void)status;
#endif
}

void display_show_heatpump_edit(const HeatpumpEditor *ed, const char *status) {
#if NESSO_ENABLE_HW
  if (!g_ok || ed == nullptr) {
    return;
  }
  clear_screen();
  g_hit_screen = HIT_HEATPUMP_EDIT;
  const char *title = "IP-adres";
  if (ed->field == HP_EDIT_PORT) {
    title = "Poort";
  } else if (ed->field == HP_EDIT_UNIT) {
    title = "Unit ID";
  }
  g_display.setTextColor(TFT_CYAN);
  g_display.setTextSize(1);
  g_display.setCursor(6, 4);
  g_display.print(title);
  draw_nav_cues("^Volgende", "+1");

  g_display.setTextColor(TFT_WHITE);
  g_display.setTextSize(2);
  g_display.setCursor(6, 16);
  if (ed->field == HP_EDIT_IP) {
    char shown[16];
    snprintf(shown, sizeof(shown), "%u%u%u.%u%u%u.%u%u%u.%u%u%u", ed->ip_digits[0], ed->ip_digits[1],
             ed->ip_digits[2], ed->ip_digits[3], ed->ip_digits[4], ed->ip_digits[5], ed->ip_digits[6],
             ed->ip_digits[7], ed->ip_digits[8], ed->ip_digits[9], ed->ip_digits[10],
             ed->ip_digits[11]);
    g_display.print(shown);
  } else if (ed->field == HP_EDIT_PORT) {
    g_display.printf("%u%u%u%u%u", ed->port_digits[0], ed->port_digits[1], ed->port_digits[2],
                     ed->port_digits[3], ed->port_digits[4]);
  } else {
    g_display.printf("%u%u%u", ed->unit_digits[0], ed->unit_digits[1], ed->unit_digits[2]);
  }

  static const char *labels[4][4] = {
      {"1", "2", "3", "<"}, {"4", "5", "6", "OK"}, {"7", "8", "9", "X"}, {"", "0", "", ""}};
  const uint8_t digits = heatpump_editor_digit_count(ed);
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; col < 4; ++col) {
      if (labels[row][col][0] == '\0') {
        continue;
      }
      const int x = 4 + col * 58;
      const int y = 38 + row * 24;
      const bool ok_sel = ed->cursor == digits && row == 1 && col == 3;
      const bool cancel_sel = ed->cursor == (uint8_t)(digits + 1) && row == 2 && col == 3;
      g_display.drawRect(x, y, 54, 22, (ok_sel || cancel_sel) ? TFT_YELLOW : TFT_DARKGREY);
      g_display.setTextColor((ok_sel || cancel_sel) ? TFT_YELLOW : TFT_WHITE);
      g_display.setTextSize(1);
      g_display.setCursor(x + 20, y + 7);
      g_display.print(labels[row][col]);
    }
  }
  if (status && status[0]) {
    g_display.setTextColor(TFT_ORANGE);
    g_display.setCursor(6, 118);
    g_display.print(status);
  }

  /* Cursor onder het actieve cijfer. */
  if (ed->cursor < digits) {
    int digit_x = 6;
    if (ed->field == HP_EDIT_IP) {
      const int group = ed->cursor / 3;
      const int in_group = ed->cursor % 3;
      digit_x = 6 + (group * 4 + in_group) * 12;
    } else {
      digit_x = 6 + (int)ed->cursor * 12;
    }
    g_display.drawFastHLine(digit_x, 34, 10, TFT_YELLOW);
  }
#else
  (void)ed;
  (void)status;
#endif
}
