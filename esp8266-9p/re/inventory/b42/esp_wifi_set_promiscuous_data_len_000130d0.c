
void esp_wifi_set_promiscuous_data_len(uint param_1)

{
  if (0x5dc < param_1) {
    *(undefined4 *)0x0 = 0x5dc;
    return;
  }
  *(uint *)0x0 = param_1;
  return;
}

