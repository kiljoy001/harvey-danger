
void wDev_Option_Init(void)

{
  uint *puVar1;
  
  puVar1 = 0x3ff20c88;
  memw();
  memw();
  *0x3ff20c88 = *0x3ff20c88 | 0x8084a000;
  memw();
  memw();
  *puVar1 = *puVar1 & 0xffdfbff7;
  memw();
  memw();
  *0x3ff20c90 = *0x3ff20c90 | 8;
  memw();
  memw();
  *0x3ff20c94 = *0x3ff20c94 | 3;
  puVar1 = 0x3ff20c68;
  memw();
  memw();
  *0x3ff20e08 = *0x3ff20e08 & 0xffffff0f;
  memw();
  memw();
  memw();
  *puVar1 = ((*puVar1 >> 0x10) + 0x12 & 0xff) << 0x10 | *puVar1 & 0xff00ffff;
  puVar1 = 0x3ff20c6c;
  memw();
  memw();
  *0x3ff20c6c = *0x3ff20c6c & 0xffffff00 | 0x16;
  memw();
  memw();
  *puVar1 = *puVar1 & 0xffff00ff | 0x1600;
  puVar1 = 0x3ff20c14;
  memw();
  memw();
  *0x3ff20c14 = *0x3ff20c14 & 0xfffff000 | 0xf0;
  memw();
  memw();
  *puVar1 = *puVar1 | 0x80000000;
  memw();
  memw();
  *puVar1 = *puVar1 | 0x40000000;
  return;
}

