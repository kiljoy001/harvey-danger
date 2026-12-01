
void ieee80211_recv_action(undefined4 param_1,int param_2,byte *param_3)

{
  byte bVar1;
  undefined4 *puVar2;
  code *pcVar3;
  
  if ((*(byte *)(param_2 + 1) & 0x40) != 0) {
    param_3 = param_3 + *(int *)(PTR_ccmp_00010190 + 4);
  }
  bVar1 = *param_3;
  pcVar3 = (code *)PTR_FUN_0001018c;
  if (bVar1 == 7) {
    bVar1 = param_3[1];
    puVar2 = (undefined4 *)PTR_PTR_00010198;
joined_r0x000101ea:
    if (bVar1 != 0) goto LAB_00010215;
  }
  else {
    if (bVar1 < 8) {
      if (bVar1 != 3) goto LAB_00010215;
      bVar1 = param_3[1];
      puVar2 = (undefined4 *)PTR_PTR_00010194;
      goto joined_r0x000101ea;
    }
    if (bVar1 == 8) {
      if (param_3[1] < 2) {
        pcVar3 = *(code **)(PTR_PTR_000101a0 + (uint)param_3[1] * 4);
      }
      goto LAB_00010215;
    }
    puVar2 = (undefined4 *)PTR_PTR_0001019c;
    if (bVar1 != 0x7f) goto LAB_00010215;
  }
  pcVar3 = (code *)*puVar2;
LAB_00010215:
  (*pcVar3)();
  return;
}

