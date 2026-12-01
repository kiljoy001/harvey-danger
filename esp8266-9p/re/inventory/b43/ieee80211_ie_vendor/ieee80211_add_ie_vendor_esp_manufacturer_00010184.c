
int ieee80211_add_ie_vendor_esp_manufacturer
              (int param_1,undefined1 *param_2,int param_3,uint param_4)

{
  undefined1 uVar1;
  undefined1 uVar2;
  
  param_4 = param_4 & 0xff;
  (*(code *)PTR_ieee80211_add_ie_vendor_esp_head_0001017c)(param_1,0xdd,1,param_4 + 8 & 0xff);
  uVar1 = param_2[1];
  *(undefined1 *)(param_1 + 7) = *param_2;
  uVar2 = param_2[2];
  *(undefined1 *)(param_1 + 8) = uVar1;
  *(undefined1 *)(param_1 + 9) = uVar2;
  if ((param_4 != 0) && (param_3 != 0)) {
    (*(code *)PTR_memcpy_00010180)(param_1 + 10,param_3,param_4);
  }
  return param_1 + param_4 + 10;
}

