
void wDev_SetRxPolicy(int param_1,char param_2,undefined *param_3)

{
  uint *puVar1;
  undefined *puVar2;
  
  if (param_1 == 0) {
    puVar1 = 0x3ff20c44;
    if (param_2 == '\0') {
      puVar1 = 0x3ff20c3c;
    }
    memw();
    memw();
    *puVar1 = *puVar1 & 0xfffeffff;
  }
  else {
    puVar2 = PTR_ieee80211_ethbroadcast_00012664;
    if ((param_1 == 1) || ((param_3 != (undefined *)0x0 && (puVar2 = param_3, param_1 == 2)))) {
      (*(code *)PTR_wDev_SetBssid_00012668)(param_2,puVar2);
    }
  }
  return;
}

