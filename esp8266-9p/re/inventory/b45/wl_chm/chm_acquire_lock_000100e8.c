
undefined4 chm_acquire_lock(byte param_1,undefined4 param_2,undefined4 param_3)

{
  undefined *puVar1;
  
  puVar1 = DAT_000103b8;
  if (DAT_000103b8[0x5d] != '\0') {
    if ((byte)DAT_000103b8[0x5e] < param_1) {
      return 3;
    }
    (*(code *)PTR_chm_cancel_op_000100e4)(3);
  }
  puVar1[0x5d] = 1;
  puVar1[0x5e] = param_1;
  *(undefined4 *)(puVar1 + 0x1c) = param_2;
  *(undefined4 *)(puVar1 + 0x20) = param_3;
  return 0;
}

