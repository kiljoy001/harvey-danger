
void ieee80211_getmgtframe(int *param_1,int param_2,int param_3)

{
  int iVar1;
  undefined4 uVar2;
  uint uVar3;
  
  uVar3 = param_2 + param_3 + 3;
  uVar2 = 4;
  if ((uVar3 & 0xfffffffc) < 0x41) {
    uVar2 = 5;
  }
  iVar1 = (*(code *)PTR_esf_buf_alloc_00010000)(0,uVar2,uVar3 & 0xfffc);
  if (iVar1 != 0) {
    *param_1 = *(int *)(iVar1 + 0xc) + param_2;
  }
  return;
}

