
uint RxNodeNum(void)

{
  uint uVar1;
  
  (*(code *)PTR_vPortETSIntrLock_00010bf0)();
  uVar1 = *(uint *)0x0;
  uVar1 = (uVar1 - (uVar1 >> 1 & 0xdb6db6db)) - (uVar1 >> 2 & 0x49249249);
  uVar1 = (uVar1 >> 3) + uVar1 & 0xc71c71c7;
  (*(code *)PTR_vPortETSIntrUnlock_00010bf4)();
  for (; 0x3f < uVar1; uVar1 = (uVar1 >> 6) + (uVar1 & 0x3f)) {
  }
  return uVar1 & 0xff;
}

