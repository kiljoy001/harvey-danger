
void ieee80211_phy_init(int param_1)

{
  undefined *puVar1;
  undefined1 uVar2;
  
  (*(code *)PTR_ieee80211_setup_ratetable_00010084)();
  puVar1 = PTR_g_ic_00010080;
  uVar2 = 0xc;
  if (param_1 != 3) {
    uVar2 = 3;
  }
  PTR_g_ic_00010080[100] = uVar2;
  puVar1[0x65] = 0;
  puVar1[0x66] = 0;
  puVar1[0x67] = 4;
  return;
}

