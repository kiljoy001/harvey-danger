
int chm_start_op(char param_1,undefined4 param_2,undefined4 param_3,code *param_4,undefined4 param_5
                ,undefined4 param_6)

{
  undefined *puVar1;
  int iVar2;
  undefined *puVar3;
  
  puVar1 = DAT_000103b8;
  iVar2 = 3;
  if (DAT_000103b8[0x18] == -1) {
    *(undefined4 *)(DAT_000103b8 + 4) = param_2;
    puVar1[0x18] = param_1;
    *(undefined4 *)(puVar1 + 8) = param_3;
    *(code **)(puVar1 + 0x10) = param_4;
    *(undefined4 *)(puVar1 + 0x14) = param_5;
    *(undefined4 *)(puVar1 + 0xc) = param_6;
    if (puVar1[0x5c] != param_1) {
      (*(code *)PTR_chm_set_current_channel_000102a4)();
    }
    if (param_4 != (code *)0x0) {
      (*param_4)(param_6,0);
    }
    if (*(uint *)(puVar1 + 4) == 0) {
      iVar2 = *(int *)(puVar1 + 8);
      if (iVar2 == 0) {
        (*(code *)PTR_memset_000102a8)(DAT_000103bc,0,0x18);
        puVar1[0x18] = 0xff;
        return iVar2;
      }
    }
    else if (*(uint *)(puVar1 + 4) < *(uint *)(puVar1 + 8)) {
      puVar3 = DAT_000103dc;
      (*(code *)PTR_os_timer_disarm_000102ac)(DAT_000103dc);
      (*(code *)PTR_os_timer_arm_000102b0)(puVar3,*(undefined4 *)(puVar1 + 4),0);
    }
    puVar3 = DAT_000103f8;
    (*(code *)PTR_os_timer_disarm_000102b4)(DAT_000103f8);
    (*(code *)PTR_os_timer_arm_000102b8)(puVar3,*(undefined4 *)(puVar1 + 8),0);
    iVar2 = 0;
  }
  return iVar2;
}

