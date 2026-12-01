
int ieee80211_add_ie_vendor_esp_now(int param_1,undefined4 param_2,uint param_3)

{
  param_3 = param_3 & 0xff;
  (*(code *)PTR_ieee80211_add_ie_vendor_esp_head_000100e4)(param_1,4,1,param_3 + 5 & 0xff);
  (*(code *)PTR_memcpy_000100e8)(param_1 + 7,param_2,param_3);
  return param_1 + param_3 + 7;
}

