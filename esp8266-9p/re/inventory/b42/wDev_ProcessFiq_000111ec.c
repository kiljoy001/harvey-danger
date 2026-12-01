
void wDev_ProcessFiq(void)

{
  char cVar1;
  int *piVar2;
  undefined2 uVar3;
  uint *puVar4;
  int iVar5;
  int iVar6;
  int iVar7;
  undefined4 *puVar8;
  uint uVar9;
  undefined *puVar10;
  int iVar11;
  uint uVar12;
  uint uVar13;
  undefined4 uVar14;
  int iVar15;
  uint *puVar16;
  short sVar17;
  uint uVar18;
  uint uVar19;
  byte bVar20;
  char *pcVar21;
  int iVar22;
  uint uVar23;
  uint *puVar24;
  byte *pbVar25;
  undefined *puVar26;
  uint *puVar27;
  undefined4 *puVar28;
  uint *puVar29;
  uint uVar30;
  uint uVar31;
  uint *puVar32;
  uint *local_70;
  uint uStack_6c;
  uint uStack_68;
  uint uStack_64;
  uint uStack_60;
  int iStack_5c;
  
  puVar24 = 0x3ff20c20;
  pbVar25 = PTR_NMIIrqIsOn_00010ff8;
  *PTR_NMIIrqIsOn_00010ff8 = *PTR_NMIIrqIsOn_00010ff8 + '\x01';
  memw();
  uVar18 = *0x3ff20c18;
  memw();
  uStack_6c = *puVar24;
  memw();
  uVar23 = *0x3ff20c84;
  memw();
  *0x3ff20c18 = 0;
  if ((uStack_6c & 0x8000000) != 0) {
    if (*(code **)0x0 != (code *)0x0) {
      (**(code **)0x0)();
    }
    piVar2 = 0x3ff00000;
    bVar20 = *pbVar25;
    if (1 < bVar20) {
      do {
        memw();
        *piVar2 = 0;
        memw();
      } while (*piVar2 != 0);
      *pbVar25 = bVar20 - 1;
      uVar18 = 0x8000000;
      memw();
      *0x3ff20c24 = 0x8000000;
      memw();
      *0x3ff20c18 = uVar18;
      return;
    }
    memw();
    *0x3ff20c24 = 0x8000000;
    uStack_6c = uStack_6c & 0xf7ffffff;
  }
  if (*pbVar25 == 1) {
    memw();
    *0x3ff20c18 = 0x8000000;
  }
  piVar2 = 0x3ff00000;
  if (uStack_6c == 0) goto LAB_000123fd;
  if (((uStack_6c & 0x4000000) != 0) && (*(code **)(0x0 + 4) != (code *)0x0)) {
    (**(code **)(0x0 + 4))();
  }
  if (*PTR_wDevCtrl_0001101c == '\0') {
    memw();
    *0x3ff20c24 = uStack_6c;
  }
  if (((uStack_6c & 0xf0000) != 0) && ((uStack_6c & 0x80000) != 0)) {
    uVar19 = uVar23 >> 8 & 0xf;
    if ((7 < uVar19) && (uVar19 != 10)) {
      (*(code *)PTR_ets_printf_00011104)(PTR_s__s__u_00011028,0x9c,0x5d0);
      do {
                    /* WARNING: Do nothing block with infinite loop */
      } while( true );
    }
    uVar30 = uVar23 >> 0x1c;
    memw();
    uVar12 = 0x7f;
    if ((*0x3ff20e04 & 0x1000000) != 0) {
      uVar12 = *0x3ff20e04 >> 0x10 & 0xff;
    }
    (*(code *)PTR_lmac_set_status_00011108)(uVar19,uVar30);
    if (uVar30 == 2) {
      (*(code *)PTR_lmacProcessCtsTimeout_00011114)(uVar19);
    }
    else if (uVar30 < 3) {
      if (uVar30 == 0) {
        (*(code *)PTR_lmacProcessTxSuccess_0001110c)(uVar19,uVar12);
      }
      else {
        if (uVar30 != 1) {
LAB_00011369:
          (*(code *)PTR_ets_printf_00011120)(PTR_s__s__u_00011028,0x9c,0x5f3);
          do {
                    /* WARNING: Do nothing block with infinite loop */
          } while( true );
        }
        (*(code *)PTR_lmacProcessTxRtsError_00011110)(uVar23 >> 0x10 & 0xff,uVar19);
      }
    }
    else if (uVar30 == 4) {
      (*(code *)PTR_lmacProcessTxError_0001111c)(uVar23 >> 0x10 & 0xff,uVar19);
    }
    else {
      if (uVar30 != 5) goto LAB_00011369;
      (*(code *)PTR_lmacProcessAckTimeout_00011118)(uVar19);
    }
  }
  puVar24 = 0x3ff20c1c;
  if ((uStack_6c & 0xc) == 8) {
    memw();
    iVar5 = *0x3ff210fc;
LAB_000113ac:
    memw();
    if ((uint)(*0x3ff20c00 - iVar5) < 0x1e) goto LAB_000113a1;
    memw();
    if ((((*0x3ff20c1c & 4) == 0) || (memw(), 0x1d < (uint)(*0x3ff21100 - iVar5))) &&
       (memw(), 7 < (*0x3ff201d4 >> 8 & 0xff))) {
      memw();
      memw();
      *0x3ff20c70 = *0x3ff20c70 & 0xfffffffd;
      do {
        memw();
      } while ((*puVar24 & 4) == 0);
      memw();
      *0x3ff20c24 = 4;
      memw();
      if ((0x3d < (*0x3ff20038 - 0x42 & 0xff)) && ((*(uint *)0x0 & 8) != 0)) {
        puVar24 = *(uint **)(*(int *)(PTR_wDevCtrl_0001101c + 4) + 4);
        uVar23 = *puVar24 >> 0x10 & 0xfff;
        if ((*puVar24 & 0xc000) != 0) {
          uVar23 = puVar24[1] >> 8 & 0xffff;
        }
        if (((uVar23 <= *(uint *)0x0) && (*(uint *)0x0 <= uVar23)) &&
           ((uVar23 = (*(code *)PTR_heap_caps_get_dram_free_size_00011124)(), 0x7ff < uVar23 &&
            (puVar8 = (undefined4 *)
                      (*(code *)PTR__heap_caps_malloc_00011128)
                                (0x14,4,PTR_s_wdev_c_00011064,0xa19),
            puVar8 != (undefined4 *)0x0)))) {
          puVar28 = puVar8 + 2;
          (*(code *)PTR_memcpy_0001112c)(puVar28,puVar24,0xc);
          memw();
          uVar14 = 0xa24;
          if ((((iVar5 == *0x3ff210fc) && (uVar14 = 0xa2c, (puVar8[2] & 0xc000) != 0)
               ) && ((uVar23 = puVar8[3], (uVar23 & 0x80) != 0 || (7 < (uVar23 & 0x7f))))) &&
             ((uVar23 & 0x7f) < 0x20)) {
            uVar19 = (*(code *)PTR_chm_get_current_channel_00011130)
                               (uVar23 & 0x7f,0x1f,0xa24);
            uVar23 = 0xfff0ffff;
            puVar8[1] = puVar28;
            puVar8[4] = puVar8[4] & uVar23 | (uVar19 & 0xf) << 0x10;
            *puVar8 = 3;
            iVar5 = (*(code *)PTR_pp_post_00011134)(9,puVar8);
            uVar14 = 0xa37;
            if (iVar5 != 1) goto LAB_000114fa;
          }
          (*(code *)PTR__heap_caps_free_00011138)(puVar8,PTR_s_wdev_c_00011064,uVar14);
        }
      }
LAB_000114fa:
      memw();
      memw();
      *0x3ff20c70 = *0x3ff20c70 | 2;
    }
    goto LAB_0001173d;
  }
  if ((uStack_6c & 0x104) == 4) {
    memw();
    iVar5 = *0x3ff21100;
    memw();
    uVar23 = *0x3ff20038 & 0xff;
    if (0x3d < (uVar23 - 0x42 & 0xff)) {
      puVar24 = *(uint **)(*(int *)(PTR_wDevCtrl_0001101c + 4) + 4);
      uVar19 = *puVar24 >> 0x10 & 0xfff;
      if ((*puVar24 & 0xc000) != 0) {
        uVar19 = puVar24[1] >> 8 & 0xffff;
      }
      if (((uVar19 <= *(uint *)0x0) && (*(uint *)0x0 <= uVar19)) &&
         (uVar19 = (*(code *)PTR_heap_caps_get_dram_free_size_0001113c)(), 0x7ff < uVar19)) {
        uVar30 = puVar24[1];
        uVar19 = *puVar24 & 0xc000;
        if ((uVar19 == 0) ||
           ((((uVar30 & 0x80) == 0 && ((uVar30 & 0x7f) < 8)) && ((uVar30 & 0x40000000) == 0)))) {
          if (((uVar30 >> 0x1b & 1) != 1) && (uVar23 == 0x41)) {
            iVar5 = *(int *)(*(int *)(PTR_wDevCtrl_0001101c + 4) + 4);
            uVar23 = *(byte *)(iVar5 + 0xc) & 0xf;
            if ((*(byte *)(iVar5 + 0xc) & 0xf) == 0) {
              uVar12 = 1;
              if (((*(byte *)(iVar5 + 0xc) & 0xf0) != 0x80) &&
                 (uVar12 = 1, (*(byte *)(iVar5 + 0xc) & 0xf0) != 0x40)) {
                uVar12 = 1;
              }
            }
            else if ((*(byte *)(iVar5 + 0xc) & 0xf) == 4) {
              uVar23 = 1;
              uVar12 = 2;
            }
            else {
              uVar12 = 0x14;
              uVar23 = 2;
              if ((*(byte *)(iVar5 + 0xc) & 0xf) == 8) {
                uVar12 = 4;
              }
            }
            if ((uVar12 & *(uint *)0x0) != 0) {
              uVar30 = uVar30 >> 8 & 0xffff;
              if (uVar19 == 0) {
                uVar30 = *puVar24 >> 0x10 & 0xfff;
              }
              uVar19 = *(uint *)0x0;
              if (uVar30 < *(uint *)0x0) {
                uVar19 = uVar30;
              }
              iVar5 = uVar19 + 0xc;
              puVar4 = (uint *)(*(code *)PTR__heap_caps_malloc_00011140)
                                         (uVar19 + 0x14,4,PTR_s_wdev_c_00011064,0x994);
              uVar19 = *(uint *)0x0;
              if (uVar19 < (uint)((int)puVar24 + iVar5)) {
                (*(code *)PTR_memcpy_00011144)
                          (uVar19,*(undefined4 *)0x0,((int)puVar24 + iVar5) - uVar19);
              }
              if (puVar4 != (uint *)0x0) {
                uVar19 = (*(code *)PTR_memcpy_00011148)(puVar4 + 2,puVar24,iVar5);
                puVar4[1] = uVar19;
                *puVar4 = uVar23;
                iVar5 = (*(code *)PTR_pp_post_0001114c)(9,puVar4);
                puVar10 = PTR_s_wdev_c_00011064;
                uVar14 = 0x9a5;
                if (iVar5 == 1) goto LAB_00011735;
              }
            }
          }
        }
        else if (((*(uint *)0x0 & 8) != 0) &&
                (puVar4 = (uint *)(*(code *)PTR__heap_caps_malloc_00011150)
                                            (0x14,4,PTR_s_wdev_c_00011064,0x9b1),
                puVar4 != (uint *)0x0)) {
          puVar26 = PTR_s_wdev_c_00011064;
          uVar23 = (*(code *)PTR_memcpy_00011154)(puVar4 + 2,puVar24,0xc);
          memw();
          puVar10 = PTR_s_wdev_c_00011064;
          uVar14 = 0x9bc;
          if (((999 < (uint)(*0x3ff210fc - iVar5)) &&
              (puVar10 = puVar26, uVar14 = 0x9c3, (puVar4[2] & 0xc000) != 0)) &&
             ((((uVar19 = puVar4[3], (uVar19 & 0x80) != 0 || (7 < (uVar19 & 0x7f))) ||
               ((uVar19 & 0x40000000) != 0)) && ((uVar19 & 0x7f) < 0x20)))) {
            puVar4[1] = uVar23;
            *puVar4 = 3;
            uVar23 = (*(code *)PTR_chm_get_current_channel_00011158)();
            puVar4[4] = puVar4[4] & 0xfff0ffff | (uVar23 & 0xf) << 0x10;
            iVar5 = (*(code *)PTR_pp_post_0001115c)(9,puVar4);
            puVar10 = puVar26;
            uVar14 = 0x9cf;
            if (iVar5 != 1) goto LAB_0001173d;
          }
LAB_00011735:
          (*(code *)PTR__heap_caps_free_00011160)(puVar4,puVar10,uVar14);
        }
      }
    }
  }
LAB_0001173d:
  if ((uStack_6c & 0x100) != 0) {
    if (*PTR_wDevCtrl_0001101c == '\0') {
      memw();
      iVar15 = *0x3ff210fc;
      memw();
      puVar4 = (uint *)*0x3ff20014;
      iVar5 = *(int *)PTR_WdevTimOffSet_000110c8;
      puVar24 = *(uint **)(PTR_wDevCtrl_0001101c + 4);
      do {
        puVar27 = (uint *)puVar24[1];
        uVar23 = (*(code *)PTR_chm_get_current_channel_00011194)();
        memw();
        memw();
        *puVar24 = *puVar24 & 0x7fffffff;
        (*(code *)PTR_wDev_Clear_hwrxdescbit_00011198)(puVar24);
        memw();
        memw();
        *puVar24 = *puVar24 & 0xe0ffffff;
        uVar3 = (*(code *)PTR_phy_get_bb_freqoffset_0001119c)();
        uVar19 = puVar24[1];
        if ((puVar27[1] & 0x8000000) == 0) {
          cVar1 = (char)puVar27[2];
          bVar20 = *(byte *)(uVar19 + 0xc);
          uVar30 = (uint)bVar20;
          if ((cVar1 == '\0' || cVar1 == '2') || (cVar1 == -0xb)) {
            uVar12 = *puVar27;
            if ((uVar12 & 0x30000000) == 0) {
              if ((uVar12 & 0xc0000000) == 0) {
                if ((uVar30 != 0xd0) ||
                   (uVar9 = 0, uVar31 = uVar9, PTR_g_ic_000110f0[0x160] == '\0')) {
                  uVar9 = (uint)(PTR_g_ic_000110f0[0x141] != '\x01');
                  uVar31 = 0;
                }
              }
              else {
                uVar9 = uVar30 & 0xf;
                if ((bVar20 & 0xf) != 0) {
                  iVar6 = uVar9 - 8;
                  goto LAB_00011f9b;
                }
                if (uVar30 == 0x80) {
                  if (puVar4 != puVar24) {
                    uVar9 = 1;
                  }
LAB_00011fdb:
                  uVar31 = 1;
                }
                else {
                  if (uVar30 < 0x81) {
                    if (uVar30 == 0x40) {
                      if (*(int *)(PTR_g_ic_000110f0 + 0xc) == 0) goto LAB_00011f58;
                      goto LAB_00011fdb;
                    }
                  }
                  else if ((uVar30 == 0xd0) || (uVar30 == 0xe0)) {
                    uVar9 = 0;
                    uVar31 = 1;
                    goto LAB_0001201c;
                  }
                  uVar9 = 1;
                  uVar31 = uVar9;
                }
              }
            }
            else {
              uVar13 = uVar30 & 0xf;
              if (uVar13 == 4) {
                iVar6 = (uVar30 & 0xf0) - 0xa0;
LAB_00011f9b:
                uVar9 = (uint)(iVar6 != 0);
                uVar31 = 0;
              }
              else {
                uVar31 = 0;
                uVar9 = 0;
                if (uVar13 != 8) {
                  if ((bVar20 & 0xf) == 0) {
                    if ((uVar30 & 0xf0) == 0x40) {
                      uVar9 = uVar13;
                      uVar31 = 1;
                      if (*(int *)(PTR_g_ic_000110f0 + 0xc) == 0) {
LAB_00011f58:
                        uVar9 = (uint)(*(int *)PTR_wifi_sta_rx_probe_req_000110f4 == 0);
                        uVar31 = 1;
                      }
                    }
                    else {
                      if ((uVar30 & 0xf0) == 0x80) {
                        if ((uVar12 & 0x50000000) == 0x50000000) {
                          *puVar27 = uVar12 & 0x7fffffff;
                          iVar6 = (int)puVar4 - (int)puVar24;
                        }
                        else {
                          iVar6 = (uVar12 & 0xa0000000) + 0x60000000;
                        }
                        if (iVar6 != 0) {
                          uVar13 = 1;
                        }
                      }
                      uVar9 = uVar13;
                      uVar31 = 1;
                    }
                  }
                  else {
                    uVar9 = 1;
                  }
                }
              }
            }
LAB_0001201c:
            uVar12 = (*(code *)PTR_wDev_hwbuf_cnt_000111bc)();
            puVar32 = puVar24;
            if ((uVar12 < 5) && (uVar31 == 0)) {
              if ((uVar30 & 0xf) == 8) {
                iVar6 = *(int *)(*(int *)(PTR_wDevCtrl_0001101c + 4) + 4);
                uVar30 = 0x18;
                bVar20 = *(byte *)(iVar6 + 0xd) & 3;
                if (bVar20 == 3) {
                  uVar30 = 0x1e;
                }
                if ((*(byte *)(iVar6 + 0xc) & 0x8c) == 0x88) {
                  uVar30 = uVar30 + 2;
                }
                uVar12 = *puVar27 >> 0x10 & 0xfff;
                if ((*puVar27 & 0xc000) != 0) {
                  uVar12 = puVar27[1] >> 8 & 0xffff;
                }
                if ((bVar20 == 2) && (uVar30 <= uVar12)) {
                  iVar7 = iVar6 + uVar30 + 0xc;
                  iVar11 = iVar7;
                  if ((*(byte *)(iVar6 + 0xd) & 0x40) != 0) {
                    iVar11 = iVar7 + 4;
                    if ((*(byte *)(iVar7 + 3) >> 5 & 1) != 0) {
                      iVar11 = iVar7 + 8;
                    }
                  }
                  if ((uint)*(ushort *)(iVar11 + 6) == (0xffff8e88 & 0xffff)) goto LAB_000120b0;
                }
              }
              goto LAB_00012435;
            }
          }
          else {
LAB_00012435:
            uVar9 = 1;
            puVar32 = puVar24;
          }
LAB_000120b0:
          if (((*(byte *)(uVar19 + 0xd) & 3) == 2) &&
             (iVar6 = (*(code *)PTR_memcmp_000111c0)(0x0,uVar19 + 0x1c,6), iVar6 == 0)) {
            uVar9 = 1;
          }
          if ((*puVar27 & 0xc000) == 0) {
            uVar12 = (*puVar27 >> 0x10 & 0xfff) + 0xb;
            uVar30 = 0xfffffffc;
          }
          else {
            uVar30 = (puVar27[1] >> 8 & 0xffff) + 0xb;
            uVar12 = 0xfffffffc;
          }
          uVar31 = uVar12 & uVar30;
          if ((*(byte *)(uVar19 + 0xd) >> 6 & 1) != 0) {
            uVar31 = (uVar12 & uVar30) - 8;
          }
          puVar24 = puVar32;
          uVar19 = uVar31;
          while (*(uint *)(PTR_g_wifi_menuconfig_000110c4 + 8) < uVar19) {
            memw();
            uVar19 = uVar19 - *(uint *)(PTR_g_wifi_menuconfig_000110c4 + 8);
            if ((*puVar24 >> 0x1e & 1) == 1) {
              uVar9 = 1;
              break;
            }
            puVar24 = puVar24 + 3;
            if (*(uint **)0x0 + (uint)(byte)PTR_g_wifi_menuconfig_000110c4[2] * 3 <=
                puVar24) {
              puVar24 = *(uint **)0x0;
            }
          }
          memw();
          uVar19 = 1;
          if ((*puVar24 >> 0x1e & 1) == 0) {
            uVar9 = 1;
            puVar8 = (undefined4 *)0x0;
          }
          else {
            puVar8 = (undefined4 *)0x0;
            if (uVar9 == 0) {
              puVar8 = (undefined4 *)(*(code *)PTR_esf_rx_buf_alloc_000111c4)(7);
            }
          }
          uVar30 = 0;
          if (puVar8 == (undefined4 *)0x0) {
            uVar30 = uVar19;
          }
          if (uVar9 < uVar30) {
            uVar9 = 1;
          }
          else if (uVar9 == 0) {
            memw();
            memw();
            memw();
            *puVar32 = *puVar32 & 0xe0ffffff | ((*puVar32 >> 0x18 & 0x1f) + 1 & 0x1f) << 0x18;
          }
          iVar6 = 1;
          puVar24 = puVar32;
          while (*(uint *)(PTR_g_wifi_menuconfig_000110c4 + 8) < uVar31) {
            uVar31 = uVar31 - *(uint *)(PTR_g_wifi_menuconfig_000110c4 + 8);
            memw();
            if ((*puVar32 & 0x40000000) != 0) break;
            puVar32 = puVar32 + 3;
            if (*(uint **)0x0 + (uint)(byte)PTR_g_wifi_menuconfig_000110c4[2] * 3 <=
                puVar32) {
              puVar32 = *(uint **)0x0;
            }
            memw();
            iVar6 = iVar6 + 1;
            memw();
            *puVar32 = *puVar32 & 0x7fffffff;
            (*(code *)PTR_wDev_Clear_hwrxdescbit_000111c8)(puVar32);
            if (uVar9 == 0) {
              memw();
              memw();
              memw();
              *puVar32 = *puVar32 & 0xe0ffffff | ((*puVar32 >> 0x18 & 0x1f) + 1 & 0x1f) << 0x18;
            }
          }
          puVar28 = (undefined4 *)0x0;
          if (uVar9 == 0) {
            puVar27[2] = puVar27[2] & 0xfff0ffff | (uVar23 & 0xf) << 0x10;
            puVar27 = (uint *)puVar24[1];
            iVar11 = puVar8[10];
            *(int *)(iVar11 + 4) = iVar15 + iVar5;
            puVar8[3] = puVar27 + 3;
            puVar8[4] = puVar27;
            *puVar8 = puVar24;
            *(short *)(puVar8 + 2) = (short)iVar6;
            *(char *)(iVar11 + 3) = (char)uVar23;
            uVar23 = 0xc000;
            uVar30 = *puVar27;
            *(undefined2 *)(puVar8 + 7) = uVar3;
            uVar19 = uVar30 >> 0x10 & 0xfff;
            if ((uVar30 & uVar23) != 0) {
              uVar19 = puVar27[1] >> 8 & 0xffff;
            }
            uVar19 = (int)(puVar27 + 3) + uVar19;
            uVar23 = *(uint *)0x0;
            if (uVar23 < uVar19) {
              (*(code *)PTR_memcpy_000111cc)(uVar23,*(undefined4 *)0x0,uVar19 - uVar23)
              ;
            }
            (*(code *)PTR_lmacRxDone_000111d0)(puVar8);
            puVar28 = (undefined4 *)0x0;
          }
        }
        else {
          iVar11 = 0xc;
          iVar6 = *(int *)(*(int *)(PTR_wDevCtrl_0001101c + 0x20) + 4);
          uStack_60 = *(int *)(PTR_g_wifi_menuconfig_000110c4 + 8) - 0xc;
          if ((*(byte *)(uVar19 + 0xd) >> 6 & 1) == 0) {
            iVar11 = 4;
          }
          iStack_5c = 0;
          local_70 = puVar24;
          while( true ) {
            memw();
            puVar32 = (uint *)(iStack_5c * 4 + iVar6);
            puVar10 = PTR_wDevCtrl_0001101c;
            if ((int)(**(uint **)(PTR_wDevCtrl_0001101c + 0x20) >> 0xe & 0x3ff) <= iStack_5c) break;
            uVar30 = (uint)(byte)*puVar32;
            puVar29 = local_70;
            uVar19 = uStack_60;
            if ((uVar30 == 0) && (*PTR_g_wifi_menuconfig_000110c4 != '\0')) {
              iVar7 = (*(code *)PTR__heap_caps_malloc_000111a0)(0xc,4,PTR_s_wdev_c_00011064,0x26f);
              uVar12 = 1;
              puVar8 = (undefined4 *)0x0;
              if ((iVar7 != 0) &&
                 (uVar12 = uVar30,
                 puVar8 = (undefined4 *)(*(code *)PTR_esf_rx_buf_alloc_000111a4)(7),
                 puVar8 == (undefined4 *)0x0)) {
                (*(code *)PTR__heap_caps_free_000111a8)(iVar7,PTR_s_wdev_c_00011064,0x278);
                uVar12 = 1;
              }
              uVar19 = *puVar32 >> 8 & 0xfff;
              if (uVar19 < 0x18) break;
              if ((*puVar27 & 0xc000) == 0) {
                *puVar27 = *puVar27 & 0xf000ffff | uVar19 << 0x10;
              }
              else {
                puVar27[1] = puVar27[1] & 0xff0000ff | uVar19 << 8;
              }
              puVar27[2] = puVar27[2] & 0xfff0ffff | (uVar23 & 0xf) << 0x10;
              *puVar32 = *puVar32 & 0xfff000ff |
                         ((uVar19 - iVar11 & 0xfff) + 3 & 0xffc & 0xfff) << 8;
              uVar30 = local_70[1];
              iVar22 = *(int *)(PTR_g_wifi_menuconfig_000110c4 + 8);
              if (uVar12 == 0) {
                memw();
                memw();
                memw();
                *local_70 = *local_70 & 0xe0ffffff |
                            ((*local_70 >> 0x18 & 0x1f) + 1 & 0x1f) << 0x18;
              }
              sVar17 = 1;
              uVar19 = uStack_60;
              while( true ) {
                puVar10 = 0x0;
                uVar9 = *puVar32 >> 8 & 0xfff;
                if (uVar9 <= uVar19) break;
                *puVar32 = *puVar32 & 0xfff000ff | (uVar9 - uVar19 & 0xfff) << 8;
                uVar19 = 0xe0ffffff;
                puVar29 = puVar29 + 3;
                if (*(uint **)puVar10 + (uint)(byte)PTR_g_wifi_menuconfig_000110c4[2] * 3 <= puVar29
                   ) {
                  puVar29 = *(uint **)puVar10;
                }
                memw();
                sVar17 = sVar17 + 1;
                memw();
                *puVar29 = *puVar29 & 0xe0ffffff;
                memw();
                memw();
                *puVar29 = *puVar29 & 0x7fffffff;
                (*(code *)PTR_wDev_Clear_hwrxdescbit_000111ac)(puVar29);
                if (uVar12 == 0) {
                  memw();
                  memw();
                  *puVar29 = *puVar29 & uVar19 | 0x1000000;
                }
                uVar19 = *(uint *)(PTR_g_wifi_menuconfig_000110c4 + 8);
              }
              uVar19 = uVar19 - uVar9;
              if (uVar12 == 0) {
                iVar22 = uVar30 + (iVar22 - uStack_60);
                puVar32 = (uint *)(*(code *)PTR_memcpy_000111b0)(iVar7,puVar27,0xc);
                puVar16 = (uint *)puVar8[10];
                puVar16[1] = iVar15 + iVar5;
                puVar8[4] = puVar32;
                puVar8[3] = iVar22;
                *(char *)((int)puVar16 + 3) = (char)uVar23;
                *(short *)(puVar8 + 2) = sVar17;
                *(undefined2 *)(puVar8 + 7) = uVar3;
                *puVar8 = local_70;
                *puVar16 = *puVar16 | 0x10;
                uVar30 = *puVar32 >> 0x10 & 0xfff;
                if ((*puVar32 & 0xc000) != 0) {
                  uVar30 = puVar32[1] >> 8 & 0xffff;
                }
                uVar12 = *(uint *)0x0;
                if (uVar12 < iVar22 + uVar30) {
                  (*(code *)PTR_memcpy_000111b4)
                            (uVar12,*(undefined4 *)0x0,(iVar22 + uVar30) - uVar12);
                }
                (*(code *)PTR_lmacRxDone_000111b8)(puVar8);
              }
            }
            uStack_60 = uVar19;
            local_70 = puVar29;
            iStack_5c = iStack_5c + 1;
          }
          puVar27 = *(uint **)(puVar10 + 0x20);
          memw();
          memw();
          *puVar27 = *puVar27 & 0xbfffffff;
          memw();
          memw();
          *puVar27 = *puVar27 & 0xdfffffff;
          memw();
          memw();
          memw();
          *puVar27 = *puVar27 & 0xff000fff | (*puVar27 & 0xfff) << 0xc;
          memw();
          memw();
          *puVar27 = *puVar27 | 0x80000000;
          *(uint *)(puVar10 + 0x20) = puVar27[2];
          puVar28 = (undefined4 *)0x0;
        }
        while (puVar10 = PTR_g_wifi_menuconfig_000110c4, memw(), (*puVar24 & 0x40000000) == 0) {
          memw();
          puVar8 = puVar28;
          if ((*puVar24 >> 0x18 & 0x1f) == 0) {
            memw();
            memw();
            *puVar24 = *puVar24 & 0xbfffffff;
            memw();
            memw();
            *puVar24 = *puVar24 & 0xdfffffff;
            memw();
            memw();
            memw();
            *puVar24 = *puVar24 & 0xff000fff | (*puVar24 & 0xfff) << 0xc;
            memw();
            memw();
            *puVar24 = *puVar24 | 0x80000000;
            (*(code *)PTR_wDev_Set_hwrxdescbit_000111d4)(puVar24);
          }
          if (puVar4 == puVar24) break;
          puVar24 = puVar24 + 3;
          puVar28 = puVar8;
          if ((uint *)*puVar8 + (uint)(byte)PTR_g_wifi_menuconfig_000110c4[2] * 3 <= puVar24) {
            puVar24 = (uint *)*puVar8;
          }
        }
        memw();
        if ((*puVar24 >> 0x18 & 0x1f) == 0) {
          memw();
          memw();
          *puVar24 = *puVar24 & 0xbfffffff;
          memw();
          memw();
          *puVar24 = *puVar24 & 0xdfffffff;
          memw();
          memw();
          memw();
          *puVar24 = *puVar24 & 0xff000fff | (*puVar24 & 0xfff) << 0xc;
          memw();
          memw();
          *puVar24 = *puVar24 | 0x80000000;
          (*(code *)PTR_wDev_Set_hwrxdescbit_000111d8)(puVar24);
        }
        if (puVar4 == puVar24) goto code_r0x00012382;
        puVar24 = puVar24 + 3;
        if ((uint *)*puVar28 + (uint)(byte)puVar10[2] * 3 <= puVar24) {
          puVar24 = (uint *)*puVar28;
        }
        *(uint **)(PTR_wDevCtrl_0001101c + 4) = puVar24;
      } while( true );
    }
    memw();
    puVar4 = (uint *)*0x3ff20014;
    puVar32 = (uint *)0x0;
    puVar24 = *(uint **)(PTR_wDevCtrl_0001101c + 4);
    puVar27 = (uint *)0x0;
LAB_0001175e:
    puVar29 = (uint *)puVar24[1];
    (*(code *)PTR_wDev_Clear_hwrxdescbit_00011164)(puVar24);
    memw();
    memw();
    *puVar24 = *puVar24 & 0x7fffffff;
    uVar23 = (*(code *)PTR_chm_get_current_channel_00011168)();
    puVar10 = PTR_wDevCtrl_0001101c;
    puVar29[2] = puVar29[2] & 0xfff0ffff | (uVar23 & 0xf) << 0x10;
    if (*puVar10 == '\0') {
LAB_0001183c:
      if (local_70 != (uint *)0x0) {
        if ((puVar29[1] & 0x8000000) == 0) {
          uVar23 = *puVar29 >> 0x10 & 0xfff;
          if ((*puVar29 & 0xc000) != 0) {
            uVar23 = puVar29[1] >> 8 & 0xffff;
          }
        }
        else {
          uVar23 = **(uint **)(*(int *)(puVar10 + 0x20) + 4) >> 8 & 0xfff;
        }
        if (((*(uint *)0x0 < uVar23) || (uVar23 < *(uint *)0x0)) ||
           (uVar23 = (*(code *)PTR_heap_caps_get_dram_free_size_0001116c)(), uVar23 < 0x800))
        goto LAB_0001188c;
      }
    }
    else {
      uVar23 = puVar24[1];
      uStack_68 = *(byte *)(uVar23 + 0xc) & 0xf;
      if ((*(byte *)(uVar23 + 0xc) & 0xf) == 0) {
        if ((*(byte *)(uVar23 + 0xc) & 0xf0) == 0x80) {
          uStack_64 = 0x40;
        }
        else if ((*(byte *)(uVar23 + 0xc) & 0xf0) == 0x40) {
          uStack_64 = 0x80;
        }
        else {
          uStack_64 = 0x100;
          if ((*(byte *)(uVar23 + 0xc) & 0xf0) != 0x50) {
            uStack_64 = uStack_68;
          }
        }
        local_70 = (uint *)0x1;
      }
      else if ((*(byte *)(uVar23 + 0xc) & 0xf) == 4) {
        uStack_68 = 1;
        local_70 = (uint *)0x2;
      }
      else {
        local_70 = (uint *)0x14;
        if ((*(byte *)(uVar23 + 0xc) & 0xf) == 8) {
          local_70 = (uint *)0x4;
        }
        uStack_68 = 2;
      }
      uVar23 = *(uint *)0x0;
      puVar16 = (uint *)0;
      if ((uVar23 & (uint)local_70) != 0) {
        puVar16 = local_70;
      }
      local_70 = puVar16;
      if (((uStack_68 != 0) || (uVar23 >> 6 == 0)) || ((uVar23 & uStack_64) != 0))
      goto LAB_0001183c;
LAB_0001188c:
      local_70 = (uint *)0x0;
    }
    if ((puVar29[1] & 0x8000000) == 0) {
      if (local_70 != (uint *)0x0) {
        uVar23 = *puVar29 >> 0x10 & 0xfff;
        if ((*puVar29 & 0xc000) != 0) {
          uVar23 = puVar29[1] >> 8 & 0xffff;
        }
        if (*(uint *)0x0 < uVar23) {
          uVar23 = *(uint *)0x0 & 0xffff;
        }
        uVar19 = uVar23 + 0xc & 0xffff;
        puVar27 = (uint *)(*(code *)PTR__heap_caps_malloc_0001117c)
                                    (uVar19 + 8,4,PTR_s_wdev_c_00011064,0xaf9);
        uVar23 = *(uint *)0x0;
        if (uVar23 < (int)puVar29 + uVar19) {
          (*(code *)PTR_memcpy_00011180)
                    (uVar23,*(undefined4 *)0x0,((int)puVar29 + uVar19) - uVar23);
        }
        if (puVar27 != (uint *)0x0) {
          puVar32 = puVar27 + 2;
          (*(code *)PTR_memcpy_00011184)(puVar32,puVar29,uVar19);
        }
      }
    }
    else if (local_70 != (uint *)0x0) {
      puVar16 = *(uint **)(puVar10 + 0x20);
      uVar23 = 0;
      pcVar21 = (char *)puVar16[1];
      do {
        memw();
        if ((((char *)(puVar16[1] + (*puVar16 >> 0xc & 0xfff)) <= pcVar21) ||
            (*(byte *)((int)puVar29 + 9) <= uVar23)) || (memw(), (*puVar24 & 0xfff) < 0x18))
        goto LAB_00011948;
        if (((byte)(*pcVar21 + 0x1fU) < 0x1c) || (*pcVar21 == '\0')) {
          if (uVar23 == 0) {
            puVar27 = (uint *)(*(code *)PTR__heap_caps_malloc_00011170)
                                        ((uint)*(byte *)((int)puVar29 + 9) * 2 + 0x40,4,
                                         PTR_s_wdev_c_00011064,0xad6);
            if (puVar27 == (uint *)0x0) goto LAB_00011948;
            puVar32 = puVar27 + 2;
            (*(code *)PTR_memcpy_00011174)(puVar32,puVar29,0xc);
            (*(code *)PTR_memcpy_00011178)(puVar27 + 5,puVar29 + 3,0x28);
            *(ushort *)(puVar27 + 0xf) = (ushort)((uint)*(undefined4 *)pcVar21 >> 8) & 0xfff;
          }
          else if (puVar32 != (uint *)0x0) {
            *(ushort *)((int)puVar32 + uVar23 * 2 + 0x34) =
                 (ushort)((uint)*(undefined4 *)pcVar21 >> 8) & 0xfff;
          }
          uVar23 = uVar23 + 1 & 0xff;
        }
        pcVar21 = pcVar21 + 4;
      } while( true );
    }
    goto LAB_00011a0a;
  }
LAB_000123b9:
  if ((uStack_6c & 0x20000000) != 0) {
    (*(code *)PTR_pp_post_000111e0)(0xc,0);
  }
  if ((uStack_6c & 0x100000) != 0) {
    (*(code *)PTR_ets_printf_000111e4)(PTR_s__s__u_00011028,0x9c,0x679);
    do {
                    /* WARNING: Do nothing block with infinite loop */
    } while( true );
  }
  piVar2 = 0x3ff00000;
  if ((uStack_6c & 0x10000000) != 0) {
    (*(code *)PTR_ets_printf_000111e8)(PTR_s__s__u_00011028,0x9c,0x67e);
    do {
                    /* WARNING: Do nothing block with infinite loop */
    } while( true );
  }
LAB_000123fd:
  do {
    memw();
    *piVar2 = 0;
    memw();
  } while (*piVar2 != 0);
  *PTR_NMIIrqIsOn_00010ff8 = *PTR_NMIIrqIsOn_00010ff8 + -1;
  if (*PTR_wDevCtrl_0001101c != '\0') {
    memw();
    *0x3ff20c24 = uStack_6c;
  }
  memw();
  *0x3ff20c18 = uVar18;
  return;
LAB_000113a1:
  memw();
  if ((*0x3ff20c1c & 4) != 0) goto LAB_0001173d;
  goto LAB_000113ac;
code_r0x00012382:
  puVar24 = puVar4 + 3;
  if ((uint *)*puVar28 + (uint)(byte)puVar10[2] * 3 <= puVar4 + 3) {
    puVar24 = (uint *)*puVar28;
  }
  *(uint **)(PTR_wDevCtrl_0001101c + 4) = puVar24;
  (*(code *)PTR_wDev_Check_And_Move_hwbuf_000111dc)();
  goto LAB_000123b9;
LAB_00011948:
  puVar10 = PTR_wDevCtrl_0001101c;
  puVar29 = *(uint **)(PTR_wDevCtrl_0001101c + 0x20);
  memw();
  memw();
  *puVar29 = *puVar29 & 0xbfffffff;
  memw();
  memw();
  *puVar29 = *puVar29 & 0xdfffffff;
  memw();
  memw();
  memw();
  *puVar29 = *puVar29 & 0xff000fff | (*puVar29 & 0xfff) << 0xc;
  memw();
  memw();
  *puVar29 = *puVar29 | 0x80000000;
  *(uint *)(puVar10 + 0x20) = puVar29[2];
LAB_00011a0a:
  if ((local_70 != (uint *)0x0) && (puVar27 != (uint *)0x0)) {
    puVar27[1] = (uint)puVar32;
    *puVar27 = uStack_68;
    iVar5 = (*(code *)PTR_pp_post_00011188)(9,puVar27);
    if (iVar5 == 1) {
      (*(code *)PTR__heap_caps_free_0001118c)(puVar27,PTR_s_wdev_c_00011064,0xb0b);
    }
  }
  puVar10 = PTR_g_wifi_menuconfig_000110c4;
  uVar30 = 0xff000fff;
  uVar19 = 0xdfffffff;
  uVar23 = 0xbfffffff;
  puVar16 = *(uint **)0x0;
  puVar29 = puVar24;
  while (memw(), (*puVar29 & 0x40000000) == 0) {
    memw();
    if ((*puVar29 >> 0x18 & 0x1f) == 0) {
      memw();
      memw();
      *puVar29 = *puVar29 & uVar23;
      memw();
      memw();
      *puVar29 = *puVar29 & uVar19;
      memw();
      memw();
      memw();
      *puVar29 = *puVar29 & uVar30 | (*puVar29 & 0xfff) << 0xc;
    }
    if (puVar4 == puVar29) break;
    puVar29 = puVar29 + 3;
    if (puVar16 + (uint)(byte)puVar10[2] * 3 <= puVar29) {
      puVar29 = puVar16;
    }
  }
  uVar23 = 0x80000000;
  memw();
  memw();
  *puVar24 = *puVar24 | 0x80000000;
  (*(code *)PTR_wDev_Set_hwrxdescbit_00011190)(puVar24);
  memw();
  memw();
  *puVar29 = *puVar29 & 0xbfffffff;
  memw();
  memw();
  *puVar29 = *puVar29 & 0xdfffffff;
  memw();
  memw();
  memw();
  *puVar29 = *puVar29 & 0xff000fff | (*puVar29 & 0xfff) << 0xc;
  puVar10 = PTR_wDevCtrl_0001101c;
  memw();
  memw();
  *puVar29 = *puVar29 | uVar23;
  if (puVar4 == puVar29) goto LAB_00011b26;
  puVar24 = puVar29 + 3;
  if (puVar16 + (uint)(byte)PTR_g_wifi_menuconfig_000110c4[2] * 3 <= puVar29 + 3) {
    puVar24 = puVar16;
  }
  *(uint **)(puVar10 + 4) = puVar24;
  goto LAB_0001175e;
LAB_00011b26:
  puVar24 = puVar4 + 3;
  if (puVar16 + (uint)(byte)PTR_g_wifi_menuconfig_000110c4[2] * 3 <= puVar4 + 3) {
    puVar24 = puVar16;
  }
  *(uint **)(puVar10 + 4) = puVar24;
  goto LAB_000123b9;
}

