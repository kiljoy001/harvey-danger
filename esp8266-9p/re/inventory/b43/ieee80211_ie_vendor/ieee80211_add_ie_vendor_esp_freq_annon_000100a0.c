
int ieee80211_add_ie_vendor_esp_freq_annon
              (int param_1,undefined1 param_2,undefined1 param_3,undefined4 param_4)

{
  ushort uVar1;
  
  uVar1 = (ushort)((uint)param_4 >> 8) & 0xff;
  (*(code *)PTR_ieee80211_add_ie_vendor_esp_head_0001009c)(param_1,3,1,9);
  *(char *)(param_1 + 9) = (char)uVar1;
  *(undefined1 *)(param_1 + 7) = param_2;
  *(undefined1 *)(param_1 + 8) = param_3;
  *(char *)(param_1 + 10) = (char)(uVar1 >> 8);
  return param_1 + 0xb;
}

