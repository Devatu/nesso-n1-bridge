#include "heatpump_editor.h"
#include <stdio.h>
#include <string.h>

static void fill_digits_u32(uint8_t *digits, uint8_t count, unsigned value) {
  for (int i = (int)count - 1; i >= 0; --i) {
    digits[i] = (uint8_t)(value % 10u);
    value /= 10u;
  }
}

static unsigned digits_to_u32(const uint8_t *digits, uint8_t count) {
  unsigned value = 0;
  for (uint8_t i = 0; i < count; ++i) {
    value = value * 10u + digits[i];
  }
  return value;
}

static uint8_t field_digit_count(HeatpumpEditorField field) {
  if (field == HP_EDIT_PORT) {
    return 5;
  }
  if (field == HP_EDIT_UNIT) {
    return 3;
  }
  return 12;
}

static uint8_t *field_digits(HeatpumpEditor *ed) {
  if (ed->field == HP_EDIT_PORT) {
    return ed->port_digits;
  }
  if (ed->field == HP_EDIT_UNIT) {
    return ed->unit_digits;
  }
  return ed->ip_digits;
}

void heatpump_editor_load(HeatpumpEditor *ed, const HeatpumpConfig *cfg) {
  if (ed == nullptr) {
    return;
  }
  memset(ed, 0, sizeof(*ed));
  ed->field = HP_EDIT_IP;
  ed->cursor = 0;

  uint8_t octets[4] = {192, 168, 1, 50};
  uint16_t port = NESSO_HEATPUMP_PORT_DEFAULT;
  uint8_t unit = NESSO_HEATPUMP_UNIT_DEFAULT;
  if (cfg != nullptr && heatpump_config_is_ready(cfg)) {
    heatpump_parse_ipv4(cfg->ipv4, octets);
    port = cfg->tcp_port;
    unit = cfg->unit_id;
  }
  for (uint8_t i = 0; i < 4; ++i) {
    fill_digits_u32(&ed->ip_digits[i * 3], 3, octets[i]);
  }
  fill_digits_u32(ed->port_digits, 5, port);
  fill_digits_u32(ed->unit_digits, 3, unit);
}

void heatpump_editor_begin_field(HeatpumpEditor *ed, HeatpumpEditorField field) {
  if (ed == nullptr) {
    return;
  }
  ed->field = field;
  ed->cursor = 0;
}

uint8_t heatpump_editor_digit_count(const HeatpumpEditor *ed) {
  if (ed == nullptr) {
    return 0;
  }
  return field_digit_count(ed->field);
}

void heatpump_editor_next_digit(HeatpumpEditor *ed) {
  if (ed == nullptr) {
    return;
  }
  const uint8_t count = heatpump_editor_digit_count(ed);
  if (count == 0) {
    return;
  }
  ed->cursor = (uint8_t)((ed->cursor + 1) % count);
}

void heatpump_editor_inc_digit(HeatpumpEditor *ed) {
  if (ed == nullptr) {
    return;
  }
  const uint8_t count = heatpump_editor_digit_count(ed);
  uint8_t *digits = field_digits(ed);
  if (count == 0 || ed->cursor >= count) {
    return;
  }
  digits[ed->cursor] = (uint8_t)((digits[ed->cursor] + 1) % 10);
}

bool heatpump_editor_set_digit(HeatpumpEditor *ed, uint8_t digit) {
  if (ed == nullptr || digit > 9) {
    return false;
  }
  const uint8_t count = heatpump_editor_digit_count(ed);
  uint8_t *digits = field_digits(ed);
  if (count == 0 || ed->cursor >= count) {
    return false;
  }
  digits[ed->cursor] = digit;
  if (ed->cursor + 1 < count) {
    ed->cursor++;
  }
  return true;
}

void heatpump_editor_backspace(HeatpumpEditor *ed) {
  if (ed == nullptr) {
    return;
  }
  const uint8_t count = heatpump_editor_digit_count(ed);
  uint8_t *digits = field_digits(ed);
  if (count == 0) {
    return;
  }
  if (ed->cursor > 0) {
    ed->cursor--;
  }
  digits[ed->cursor] = 0;
}

bool heatpump_editor_apply(const HeatpumpEditor *ed, HeatpumpConfig *cfg, const char *keep_label) {
  if (ed == nullptr || cfg == nullptr) {
    return false;
  }
  char ipv4[16];
  heatpump_editor_format_ip(ed, ipv4, sizeof(ipv4));
  const unsigned port = digits_to_u32(ed->port_digits, 5);
  const unsigned unit = digits_to_u32(ed->unit_digits, 3);
  if (port == 0 || port > 65535 || unit > 247) {
    return false;
  }
  return heatpump_config_set(cfg, ipv4, (uint16_t)port, (uint8_t)unit, keep_label) == HP_OK;
}

void heatpump_editor_format_ip(const HeatpumpEditor *ed, char *out, unsigned out_len) {
  if (out == nullptr || out_len == 0) {
    return;
  }
  out[0] = '\0';
  if (ed == nullptr) {
    return;
  }
  const unsigned a = digits_to_u32(&ed->ip_digits[0], 3);
  const unsigned b = digits_to_u32(&ed->ip_digits[3], 3);
  const unsigned c = digits_to_u32(&ed->ip_digits[6], 3);
  const unsigned d = digits_to_u32(&ed->ip_digits[9], 3);
  snprintf(out, out_len, "%u.%u.%u.%u", a, b, c, d);
}

void heatpump_editor_format_port(const HeatpumpEditor *ed, char *out, unsigned out_len) {
  if (out == nullptr || out_len == 0) {
    return;
  }
  if (ed == nullptr) {
    out[0] = '\0';
    return;
  }
  snprintf(out, out_len, "%u", digits_to_u32(ed->port_digits, 5));
}

void heatpump_editor_format_unit(const HeatpumpEditor *ed, char *out, unsigned out_len) {
  if (out == nullptr || out_len == 0) {
    return;
  }
  if (ed == nullptr) {
    out[0] = '\0';
    return;
  }
  snprintf(out, out_len, "%u", digits_to_u32(ed->unit_digits, 3));
}
