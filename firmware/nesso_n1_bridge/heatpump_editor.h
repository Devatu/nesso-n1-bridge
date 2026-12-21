#ifndef NESSO_HEATPUMP_EDITOR_H
#define NESSO_HEATPUMP_EDITOR_H

#include "heatpump_config.h"
#include <stdbool.h>
#include <stdint.h>

enum HeatpumpEditorField {
  HP_EDIT_IP = 0,
  HP_EDIT_PORT,
  HP_EDIT_UNIT
};

struct HeatpumpEditor {
  uint8_t ip_digits[12];
  uint8_t port_digits[5];
  uint8_t unit_digits[3];
  HeatpumpEditorField field;
  uint8_t cursor;
};

void heatpump_editor_load(HeatpumpEditor *ed, const HeatpumpConfig *cfg);
void heatpump_editor_begin_field(HeatpumpEditor *ed, HeatpumpEditorField field);
uint8_t heatpump_editor_digit_count(const HeatpumpEditor *ed);
void heatpump_editor_next_digit(HeatpumpEditor *ed);
void heatpump_editor_inc_digit(HeatpumpEditor *ed);
bool heatpump_editor_set_digit(HeatpumpEditor *ed, uint8_t digit);
void heatpump_editor_backspace(HeatpumpEditor *ed);
bool heatpump_editor_apply(const HeatpumpEditor *ed, HeatpumpConfig *cfg, const char *keep_label);
void heatpump_editor_format_ip(const HeatpumpEditor *ed, char *out, unsigned out_len);
void heatpump_editor_format_port(const HeatpumpEditor *ed, char *out, unsigned out_len);
void heatpump_editor_format_unit(const HeatpumpEditor *ed, char *out, unsigned out_len);

#endif
