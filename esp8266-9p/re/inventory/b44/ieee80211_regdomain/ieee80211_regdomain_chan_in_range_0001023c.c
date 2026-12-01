
uint ieee80211_regdomain_chan_in_range(uint param_1)

{
  uint uVar1;
  uint uVar2;
  uint uVar3;
  
  param_1 = param_1 & 0xff;
  uVar1 = (*(code *)PTR_ieee80211_regdomain_max_chan_00010234)();
  uVar3 = 0;
  if (param_1 <= uVar1) {
    uVar2 = (*(code *)PTR_ieee80211_regdomain_min_chan_00010238)();
    uVar1 = 1;
    if (param_1 < uVar2) {
      uVar1 = uVar3;
    }
    uVar3 = uVar1 & 0xff;
  }
  return uVar3;
}

