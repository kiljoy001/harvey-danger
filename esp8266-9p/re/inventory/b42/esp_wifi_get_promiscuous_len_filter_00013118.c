
void esp_wifi_get_promiscuous_len_filter(undefined4 *param_1,undefined4 *param_2)

{
  undefined4 uVar1;
  
  if ((param_1 != (undefined4 *)0x0) && (param_2 != (undefined4 *)0x0)) {
    uVar1 = *(undefined4 *)0x0;
    *param_1 = uVar1;
    *param_2 = uVar1;
  }
  return;
}

