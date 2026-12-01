
void wdev_disable_unicast_pkt(void)

{
  undefined4 uVar1;
  undefined4 *puVar2;
  undefined4 uVar3;
  uint *puVar4;
  
  memw();
  *0x3ff20c48 = 0xffffffff;
  puVar2 = 0x3ff20c5c;
  uVar1 = 0xffff;
  memw();
  *0x3ff20c4c = 0xffff;
  memw();
  *0x3ff20c58 = 0xffffffff;
  uVar3 = 0x1ffff;
  memw();
  *puVar2 = 0x1ffff;
  memw();
  *0x3ff20c28 = 0xffffffff;
  memw();
  *0x3ff20c2c = uVar1;
  puVar2 = 0x3ff20c38;
  memw();
  *0x3ff20c38 = 0xffffffff;
  puVar4 = 0x3ff2006c;
  memw();
  *puVar2 = uVar3;
  memw();
  memw();
  *puVar4 = *puVar4 | 1;
  memw();
  memw();
  *puVar4 = *puVar4 | 2;
  return;
}

