
undefined4 ieee80211_regdomain_is_active_scan(uint param_1)

{
  uint uVar1;
  undefined4 uVar2;
  
  param_1 = param_1 & 0xff;
  uVar1 = (*(code *)PTR_ieee80211_regdomain_max_chan_0001027c)();
  if ((*(int *)(*(int *)PTR_g_wifi_nvs_00010278 + 0x404) == 0) && (0xb < uVar1)) {
    uVar1 = 0xb;
  }
  uVar2 = 0;
  if (param_1 <= uVar1) {
    uVar2 = (*(code *)PTR_ieee80211_regdomain_chan_in_range_00010280)(param_1);
  }
  return uVar2;
}

