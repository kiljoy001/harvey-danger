
void ieee80211_setup_ratetable(int param_1)

{
  byte bVar1;
  int iVar2;
  byte *pbVar3;
  undefined *puVar4;
  byte bVar5;
  
  iVar2 = 0x00011100;
  *(undefined1 *)(0x00011100 + 99) = 0;
  puVar4 = PTR_g_ic_00010028;
  if (param_1 == 1) {
    *(undefined1 *)(iVar2 + 100) = 3;
    pbVar3 = DAT_00010194;
  }
  else {
    *(undefined1 *)(iVar2 + 100) = 0xb;
    pbVar3 = DAT_000100c0;
  }
  bVar1 = *pbVar3;
  puVar4[0x14] = bVar1;
  pbVar3 = pbVar3 + 0x1e;
  for (bVar5 = 0; bVar5 < bVar1; bVar5 = bVar5 + 1) {
    puVar4[0x15] = *pbVar3;
    pbVar3 = pbVar3 + 0x10;
    puVar4 = puVar4 + 1;
  }
  return;
}

