
void ieee80211_wme_updateparams(undefined4 param_1,int param_2)

{
  undefined1 *puVar1;
  int iVar2;
  int iVar3;
  
  puVar1 = (undefined1 *)(param_2 + 2);
  iVar2 = 0;
  do {
    iVar3 = iVar2 + 1;
    (*(code *)PTR_ic_set_ac_param_00010094)(iVar2,*puVar1,puVar1[1],puVar1[2],puVar1[3]);
    puVar1 = puVar1 + 6;
    iVar2 = iVar3;
  } while (iVar3 != 4);
  return;
}

