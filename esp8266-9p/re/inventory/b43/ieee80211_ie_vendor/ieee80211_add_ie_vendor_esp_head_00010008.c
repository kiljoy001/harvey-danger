
undefined1 *
ieee80211_add_ie_vendor_esp_head
          (undefined1 *param_1,undefined1 param_2,undefined1 param_3,undefined1 param_4)

{
  undefined1 uVar1;
  undefined1 uVar2;
  undefined1 uVar3;
  
  param_1[1] = param_4;
  uVar1 = *DAT_00010000;
  uVar2 = DAT_00010000[1];
  uVar3 = DAT_00010000[2];
  *param_1 = 0xdd;
  param_1[2] = uVar1;
  param_1[3] = uVar2;
  param_1[4] = uVar3;
  param_1[5] = param_2;
  param_1[6] = param_3;
  return param_1 + 7;
}

