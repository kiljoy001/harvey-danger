
void ieee80211_set_shortslottime(int param_1,int param_2)

{
  uint uVar1;
  
  if (param_2 == 0) {
    uVar1 = *(uint *)(param_1 + 0x10) & 0xfffffbff;
  }
  else {
    uVar1 = *(uint *)(param_1 + 0x10) | 0x400;
  }
  *(uint *)(param_1 + 0x10) = uVar1;
  return;
}

