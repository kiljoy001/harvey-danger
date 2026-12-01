
void esp_wifi_set_promiscuous_len_filter(undefined4 param_1,uint param_2)

{
  if (param_2 < 0x5dd) {
    *(uint *)0x0 = param_2;
  }
  else {
    *(undefined4 *)0x0 = 0x5dc;
  }
  *(undefined4 *)0x0 = param_1;
  return;
}

