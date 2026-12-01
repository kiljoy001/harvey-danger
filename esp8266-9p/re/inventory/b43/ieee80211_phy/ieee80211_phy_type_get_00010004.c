
undefined1 ieee80211_phy_type_get(int param_1,int param_2)

{
  undefined1 uVar1;
  
  uVar1 = 0;
  if (*(char *)(param_2 + 0xc) != '\x01') {
    if (*(char *)(param_2 + 0xc) != '\x03') {
      return 1;
    }
    uVar1 = 2;
    if ((*(uint *)(param_1 + 0x84) & 0x00008000) != 0) {
      uVar1 = 3;
    }
  }
  return uVar1;
}

