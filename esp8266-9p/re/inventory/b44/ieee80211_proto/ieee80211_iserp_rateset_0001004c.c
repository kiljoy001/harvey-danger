
undefined4 ieee80211_iserp_rateset(byte *param_1)

{
  byte *pbVar1;
  int iVar2;
  byte *pbVar3;
  
  if (*param_1 < 7) {
    return 0;
  }
  iVar2 = 0;
  do {
    pbVar3 = param_1;
    while( true ) {
      if ((int)(uint)*param_1 <= (int)pbVar3 - (int)param_1) {
        return 0;
      }
      pbVar1 = pbVar3 + 1;
      if ((*pbVar1 & 0x7f) == *(uint *)(DAT_0001016c + iVar2)) break;
      pbVar3 = pbVar3 + 1;
      if ((int)*(uint *)(DAT_0001016c + iVar2) < (int)(*pbVar1 & 0x7f)) {
        return 0;
      }
    }
    iVar2 = iVar2 + 4;
    if (iVar2 == 0x1c) {
      return 1;
    }
  } while( true );
}

