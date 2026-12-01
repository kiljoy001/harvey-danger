
void chm_end_op(undefined4 param_1)

{
  undefined *puVar1;
  code *pcVar2;
  
  pcVar2 = *(code **)(DAT_000103b8 + 0x14);
  puVar1 = DAT_000103b8;
  (*(code *)PTR_memset_0001002c)(DAT_000103bc,0,0x18);
  puVar1[0x18] = 0xff;
  if (pcVar2 != (code *)0x0) {
    (*pcVar2)(*(undefined4 *)(puVar1 + 0xc),param_1);
  }
  return;
}

