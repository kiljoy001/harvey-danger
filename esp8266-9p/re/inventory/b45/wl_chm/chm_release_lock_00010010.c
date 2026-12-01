
void chm_release_lock(void)

{
  undefined *puVar1;
  
  puVar1 = DAT_000103b8;
  *(undefined4 *)(DAT_000103b8 + 0x20) = 0;
  *(undefined4 *)(puVar1 + 0x1c) = 0;
  puVar1[0x5d] = 0;
  puVar1[0x5e] = 0;
  return;
}

