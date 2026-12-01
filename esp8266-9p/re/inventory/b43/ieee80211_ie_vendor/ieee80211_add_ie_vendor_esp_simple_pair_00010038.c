
void ieee80211_add_ie_vendor_esp_simple_pair
               (int param_1,undefined1 param_2,undefined1 param_3,undefined1 param_4,
               undefined1 param_5,undefined4 param_6,byte param_7)

{
  uint uVar1;
  
  uVar1 = (uint)param_7;
  (*(code *)PTR_ieee80211_add_ie_vendor_esp_head_00010030)(param_1,5,1,uVar1 + 9 & 0xff);
  *(undefined1 *)(param_1 + 10) = param_5;
  *(undefined1 *)(param_1 + 7) = param_2;
  *(undefined1 *)(param_1 + 8) = param_3;
  *(undefined1 *)(param_1 + 9) = param_4;
  (*(code *)PTR_memcpy_00010034)(param_1 + 0xb,param_6,uVar1);
  return;
}

