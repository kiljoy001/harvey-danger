
int ieee80211_add_ie_vendor_esp_ssid(int param_1,undefined4 param_2,uint param_3)

{
  param_3 = param_3 & 0xff;
  (*(code *)PTR_ieee80211_add_ie_vendor_esp_head_0001012c)(param_1,6,1,param_3 + 7 & 0xff);
  *(undefined1 *)(param_1 + 7) = 0;
  *(char *)(param_1 + 8) = (char)param_3;
  (*(code *)PTR_memcpy_00010130)(param_1 + 9,param_2,param_3);
  return param_1 + param_3 + 9;
}

