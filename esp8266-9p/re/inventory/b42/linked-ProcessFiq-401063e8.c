
void wDev_ProcessFiq(void)

{
  char cVar1;
  int *piVar2;
  undefined2 uVar3;
  uint *puVar4;
  size_t sVar5;
  int32_t iVar6;
  int iVar7;
  void *ptr;
  undefined4 *puVar8;
  uint uVar9;
  int iVar10;
  int iVar11;
  uint uVar12;
  uint uVar13;
  int iVar14;
  uint *puVar15;
  short sVar16;
  uint uVar17;
  uint uVar18;
  byte bVar19;
  char *pcVar20;
  int iVar21;
  uint uVar22;
  uint *puVar23;
  byte *pbVar24;
  char *pcVar25;
  uint *puVar26;
  undefined *puVar27;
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
  
  puVar23 = 0x3ff20c20;
  pbVar24 = PTR_NMIIrqIsOn_40106338;
  *PTR_NMIIrqIsOn_40106338 = *PTR_NMIIrqIsOn_40106338 + '\x01';
  memw();
  uVar17 = *0x3ff20c18;
  memw();
  uStack_6c = *puVar23;
  memw();
  uVar22 = *0x3ff20c84;
  memw();
  *0x3ff20c18 = 0;
  if ((uStack_6c & 0x8000000) != 0) {
    if (*(code **)0x3ffea5fc != (code *)0x0) {
      (**(code **)0x3ffea5fc)();
    }
    piVar2 = 0x3ff00000;
    bVar19 = *pbVar24;
    if (1 < bVar19) {
      do {
        memw();
        *piVar2 = 0;
        memw();
      } while (*piVar2 != 0);
      *pbVar24 = bVar19 - 1;
      uVar17 = 0x8000000;
      memw();
      *0x3ff20c24 = 0x8000000;
      memw();
      *0x3ff20c18 = uVar17;
      return;
    }
    memw();
    *0x3ff20c24 = 0x8000000;
    uStack_6c = uStack_6c & 0xf7ffffff;
  }
  if (*pbVar24 == 1) {
    memw();
    *0x3ff20c18 = 0x8000000;
  }
  piVar2 = 0x3ff00000;
  if (uStack_6c == 0) goto LAB_40107581;
  if (((uStack_6c & 0x4000000) != 0) && (*(code **)(0x3ffea5fc + 4) != (code *)0x0)) {
    (**(code **)(0x3ffea5fc + 4))();
  }
  if (*PTR_wDevCtrl_401000cc == '\0') {
    memw();
    *0x3ff20c24 = uStack_6c;
  }
  if (((uStack_6c & 0xf0000) != 0) && ((uStack_6c & 0x80000) != 0)) {
    uVar18 = uVar22 >> 8 & 0xf;
    if ((7 < uVar18) && (uVar18 != 10)) {
      ets_printf(PTR_s__s__u_40106358,0x402683d9,0x5d0);
      do {
                    /* WARNING: Do nothing block with infinite loop */
      } while( true );
    }
    uVar30 = uVar22 >> 0x1c;
    memw();
    uVar12 = 0x7f;
    if ((*0x3ff20e04 & 0x1000000) != 0) {
      uVar12 = *0x3ff20e04 >> 0x10 & 0xff;
    }
    lmac_set_status(uVar18,uVar30);
    if (uVar30 == 2) {
      lmacProcessCtsTimeout(uVar18);
    }
    else if (uVar30 < 3) {
      if (uVar30 == 0) {
        lmacProcessTxSuccess(uVar18,uVar12);
      }
      else {
        if (uVar30 != 1) {
LAB_40106551:
          ets_printf(PTR_s__s__u_40106358,0x402683d9,0x5f3);
          do {
                    /* WARNING: Do nothing block with infinite loop */
          } while( true );
        }
        lmacProcessTxRtsError(uVar22 >> 0x10 & 0xff,uVar18);
      }
    }
    else if (uVar30 == 4) {
      lmacProcessTxError(uVar22 >> 0x10 & 0xff,uVar18);
    }
    else {
      if (uVar30 != 5) goto LAB_40106551;
      lmacProcessAckTimeout(uVar18);
    }
  }
  puVar23 = 0x3ff20c1c;
  if ((uStack_6c & 0xc) == 8) {
    memw();
    iVar10 = *0x3ff210fc;
LAB_40106590:
    memw();
    if ((uint)(*0x3ff20c00 - iVar10) < 0x1e) goto LAB_40106585;
    memw();
    if ((((*0x3ff20c1c & 4) == 0) || (memw(), 0x1d < (uint)(*0x3ff21100 - iVar10))) &&
       (memw(), 7 < (*0x3ff201d4 >> 8 & 0xff))) {
      memw();
      memw();
      *0x3ff20c70 = *0x3ff20c70 & 0xfffffffd;
      do {
        memw();
      } while ((*puVar23 & 4) == 0);
      memw();
      *0x3ff20c24 = 4;
      memw();
      if ((0x3d < (*0x3ff20038 - 0x42 & 0xff)) && ((*(uint *)0x3ffe8204 & 8) != 0)) {
        puVar23 = *(uint **)(*(int *)(PTR_wDevCtrl_401000cc + 4) + 4);
        uVar22 = *puVar23 >> 0x10 & 0xfff;
        if ((*puVar23 & 0xc000) != 0) {
          uVar22 = puVar23[1] >> 8 & 0xffff;
        }
        if (((uVar22 <= *(uint *)0x3ffe81f8) && (*(uint *)0x3ffea5f8 <= uVar22)) &&
           ((sVar5 = heap_caps_get_dram_free_size(), 0x7ff < sVar5 &&
            (puVar8 = _heap_caps_malloc(0x14,4,PTR_s_wdev_c_40106210,0xa19),
            puVar8 != (undefined4 *)0x0)))) {
          puVar28 = puVar8 + 2;
          (*(code *)PTR_memcpy_401000f0)(puVar28,puVar23,0xc);
          memw();
          sVar5 = 0xa24;
          if ((((iVar10 == *0x3ff210fc) && (sVar5 = 0xa2c, (puVar8[2] & 0xc000) != 0)
               ) && ((uVar22 = puVar8[3], (uVar22 & 0x80) != 0 || (7 < (uVar22 & 0x7f))))) &&
             ((uVar22 & 0x7f) < 0x20)) {
            uVar18 = chm_get_current_channel();
            uVar22 = 0xfff0ffff;
            puVar8[1] = puVar28;
            puVar8[4] = puVar8[4] & uVar22 | (uVar18 & 0xf) << 0x10;
            *puVar8 = 3;
            iVar6 = pp_post(9,(uint32_t)puVar8);
            sVar5 = 0xa37;
            if (iVar6 != 1) goto LAB_401066ce;
          }
          _heap_caps_free(puVar8,PTR_s_wdev_c_40106210,sVar5);
        }
      }
LAB_401066ce:
      memw();
      memw();
      *0x3ff20c70 = *0x3ff20c70 | 2;
    }
    goto LAB_401068ff;
  }
  if ((uStack_6c & 0x104) == 4) {
    memw();
    iVar10 = *0x3ff21100;
    memw();
    uVar22 = *0x3ff20038 & 0xff;
    if (0x3d < (uVar22 - 0x42 & 0xff)) {
      puVar23 = *(uint **)(*(int *)(PTR_wDevCtrl_401000cc + 4) + 4);
      uVar18 = *puVar23 >> 0x10 & 0xfff;
      if ((*puVar23 & 0xc000) != 0) {
        uVar18 = puVar23[1] >> 8 & 0xffff;
      }
      if (((uVar18 <= *(uint *)0x3ffe81f8) && (*(uint *)0x3ffea5f8 <= uVar18)) &&
         (sVar5 = heap_caps_get_dram_free_size(), 0x7ff < sVar5)) {
        uVar30 = puVar23[1];
        uVar18 = *puVar23 & 0xc000;
        if ((uVar18 == 0) ||
           ((((uVar30 & 0x80) == 0 && ((uVar30 & 0x7f) < 8)) && ((uVar30 & 0x40000000) == 0)))) {
          if (((uVar30 >> 0x1b & 1) != 1) && (uVar22 == 0x41)) {
            iVar10 = *(int *)(*(int *)(PTR_wDevCtrl_401000cc + 4) + 4);
            uVar22 = *(byte *)(iVar10 + 0xc) & 0xf;
            if ((*(byte *)(iVar10 + 0xc) & 0xf) == 0) {
              uVar12 = 1;
              if (((*(byte *)(iVar10 + 0xc) & 0xf0) != 0x80) &&
                 (uVar12 = 1, (*(byte *)(iVar10 + 0xc) & 0xf0) != 0x40)) {
                uVar12 = 1;
              }
            }
            else if ((*(byte *)(iVar10 + 0xc) & 0xf) == 4) {
              uVar22 = 1;
              uVar12 = 2;
            }
            else {
              uVar12 = 0x14;
              uVar22 = 2;
              if ((*(byte *)(iVar10 + 0xc) & 0xf) == 8) {
                uVar12 = 4;
              }
            }
            if ((uVar12 & *(uint *)0x3ffe8204) != 0) {
              uVar30 = uVar30 >> 8 & 0xffff;
              if (uVar18 == 0) {
                uVar30 = *puVar23 >> 0x10 & 0xfff;
              }
              uVar18 = *(uint *)0x3ffe81fc;
              if (uVar30 < *(uint *)0x3ffe81fc) {
                uVar18 = uVar30;
              }
              iVar10 = uVar18 + 0xc;
              puVar4 = _heap_caps_malloc(uVar18 + 0x14,4,PTR_s_wdev_c_40106210,0x994);
              uVar18 = *(uint *)0x3ffea610;
              if (uVar18 < (uint)((int)puVar23 + iVar10)) {
                (*(code *)PTR_memcpy_401000f0)
                          (uVar18,*(undefined4 *)0x3ffea60c,((int)puVar23 + iVar10) - uVar18);
              }
              if (puVar4 != (uint *)0x0) {
                uVar18 = (*(code *)PTR_memcpy_401000f0)(puVar4 + 2,puVar23,iVar10);
                puVar4[1] = uVar18;
                *puVar4 = uVar22;
                iVar6 = pp_post(9,(uint32_t)puVar4);
                pcVar20 = PTR_s_wdev_c_40106210;
                sVar5 = 0x9a5;
                if (iVar6 == 1) goto LAB_401068f9;
              }
            }
          }
        }
        else if (((*(uint *)0x3ffe8204 & 8) != 0) &&
                (puVar4 = _heap_caps_malloc(0x14,4,PTR_s_wdev_c_40106210,0x9b1),
                puVar4 != (uint *)0x0)) {
          pcVar25 = PTR_s_wdev_c_40106210;
          uVar22 = (*(code *)PTR_memcpy_401000f0)(puVar4 + 2,puVar23,0xc);
          memw();
          pcVar20 = PTR_s_wdev_c_40106210;
          sVar5 = 0x9bc;
          if (((999 < (uint)(*0x3ff210fc - iVar10)) &&
              (pcVar20 = pcVar25, sVar5 = 0x9c3, (puVar4[2] & 0xc000) != 0)) &&
             ((((uVar18 = puVar4[3], (uVar18 & 0x80) != 0 || (7 < (uVar18 & 0x7f))) ||
               ((uVar18 & 0x40000000) != 0)) && ((uVar18 & 0x7f) < 0x20)))) {
            puVar4[1] = uVar22;
            *puVar4 = 3;
            uVar22 = chm_get_current_channel();
            puVar4[4] = puVar4[4] & 0xfff0ffff | (uVar22 & 0xf) << 0x10;
            iVar6 = pp_post(9,(uint32_t)puVar4);
            pcVar20 = pcVar25;
            sVar5 = 0x9cf;
            if (iVar6 != 1) goto LAB_401068ff;
          }
LAB_401068f9:
          _heap_caps_free(puVar4,pcVar20,sVar5);
        }
      }
    }
  }
LAB_401068ff:
  if ((uStack_6c & 0x100) != 0) {
    if (*PTR_wDevCtrl_401000cc == '\0') {
      memw();
      iVar14 = *0x3ff210fc;
      memw();
      puVar4 = (uint *)*0x3ff20014;
      iVar10 = *(int *)PTR_WdevTimOffSet_401002cc;
      puVar23 = *(uint **)(PTR_wDevCtrl_401000cc + 4);
      do {
        puVar26 = (uint *)puVar23[1];
        uVar22 = chm_get_current_channel();
        memw();
        memw();
        *puVar23 = *puVar23 & 0x7fffffff;
        wDev_Clear_hwrxdescbit(puVar23);
        memw();
        memw();
        *puVar23 = *puVar23 & 0xe0ffffff;
        uVar3 = phy_get_bb_freqoffset();
        uVar18 = puVar23[1];
        if ((puVar26[1] & 0x8000000) == 0) {
          cVar1 = (char)puVar26[2];
          bVar19 = *(byte *)(uVar18 + 0xc);
          uVar30 = (uint)bVar19;
          if ((cVar1 == '\0' || cVar1 == '2') || (cVar1 == -0xb)) {
            uVar12 = *puVar26;
            if ((uVar12 & 0x30000000) == 0) {
              if ((uVar12 & 0xc0000000) == 0) {
                if ((uVar30 != 0xd0) ||
                   (uVar9 = 0, uVar31 = uVar9, PTR_g_ic_40100100[0x160] == '\0')) {
                  uVar9 = (uint)(PTR_g_ic_40100100[0x141] != '\x01');
                  uVar31 = 0;
                }
              }
              else {
                uVar9 = uVar30 & 0xf;
                if ((bVar19 & 0xf) != 0) {
                  iVar7 = uVar9 - 8;
                  goto LAB_4010712f;
                }
                if (uVar30 == 0x80) {
                  if (puVar4 != puVar23) {
                    uVar9 = 1;
                  }
LAB_4010716f:
                  uVar31 = 1;
                }
                else {
                  if (uVar30 < 0x81) {
                    if (uVar30 == 0x40) {
                      if (*(int *)(PTR_g_ic_40100100 + 0xc) == 0) goto LAB_401070ec;
                      goto LAB_4010716f;
                    }
                  }
                  else if ((uVar30 == 0xd0) || (uVar30 == 0xe0)) {
                    uVar9 = 0;
                    uVar31 = 1;
                    goto LAB_401071b0;
                  }
                  uVar9 = 1;
                  uVar31 = uVar9;
                }
              }
            }
            else {
              uVar13 = uVar30 & 0xf;
              if (uVar13 == 4) {
                iVar7 = (uVar30 & 0xf0) - 0xa0;
LAB_4010712f:
                uVar9 = (uint)(iVar7 != 0);
                uVar31 = 0;
              }
              else {
                uVar31 = 0;
                uVar9 = 0;
                if (uVar13 != 8) {
                  if ((bVar19 & 0xf) == 0) {
                    if ((uVar30 & 0xf0) == 0x40) {
                      uVar9 = uVar13;
                      uVar31 = 1;
                      if (*(int *)(PTR_g_ic_40100100 + 0xc) == 0) {
LAB_401070ec:
                        uVar9 = (uint)(*(int *)PTR_wifi_sta_rx_probe_req_40100260 == 0);
                        uVar31 = 1;
                      }
                    }
                    else {
                      if ((uVar30 & 0xf0) == 0x80) {
                        if ((uVar12 & 0x50000000) == 0x50000000) {
                          *puVar26 = uVar12 & 0x7fffffff;
                          puVar27 = (undefined *)((int)puVar4 - (int)puVar23);
                        }
                        else {
                          puVar27 = PTR_uart0_401063d8 + (uVar12 & 0xa0000000);
                        }
                        if (puVar27 != (undefined *)0x0) {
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
LAB_401071b0:
            uVar12 = wDev_hwbuf_cnt();
            puVar32 = puVar23;
            if ((uVar12 < 5) && (uVar31 == 0)) {
              if ((uVar30 & 0xf) == 8) {
                iVar7 = *(int *)(*(int *)(PTR_wDevCtrl_401000cc + 4) + 4);
                uVar30 = 0x18;
                bVar19 = *(byte *)(iVar7 + 0xd) & 3;
                if (bVar19 == 3) {
                  uVar30 = 0x1e;
                }
                if ((*(byte *)(iVar7 + 0xc) & 0x8c) == 0x88) {
                  uVar30 = uVar30 + 2;
                }
                uVar12 = *puVar26 >> 0x10 & 0xfff;
                if ((*puVar26 & 0xc000) != 0) {
                  uVar12 = puVar26[1] >> 8 & 0xffff;
                }
                if ((bVar19 == 2) && (uVar30 <= uVar12)) {
                  iVar21 = iVar7 + uVar30 + 0xc;
                  iVar11 = iVar21;
                  if ((*(byte *)(iVar7 + 0xd) & 0x40) != 0) {
                    iVar11 = iVar21 + 4;
                    if ((*(byte *)(iVar21 + 3) >> 5 & 1) != 0) {
                      iVar11 = iVar21 + 8;
                    }
                  }
                  if ((uint)*(ushort *)(iVar11 + 6) == (0xffff8e88 & 0xffff)) goto LAB_40107244;
                }
              }
              goto LAB_401075b9;
            }
          }
          else {
LAB_401075b9:
            uVar9 = 1;
            puVar32 = puVar23;
          }
LAB_40107244:
          if (((*(byte *)(uVar18 + 0xd) & 3) == 2) &&
             (iVar7 = (*(code *)PTR_memcmp_40100128)(0x3ffe9d35,uVar18 + 0x1c,6), iVar7 == 0))
          {
            uVar9 = 1;
          }
          if ((*puVar26 & 0xc000) == 0) {
            uVar12 = (*puVar26 >> 0x10 & 0xfff) + 0xb;
            uVar30 = 0xfffffffc;
          }
          else {
            uVar30 = (puVar26[1] >> 8 & 0xffff) + 0xb;
            uVar12 = 0xfffffffc;
          }
          uVar31 = uVar12 & uVar30;
          if ((*(byte *)(uVar18 + 0xd) >> 6 & 1) != 0) {
            uVar31 = (uVar12 & uVar30) - 8;
          }
          puVar23 = puVar32;
          uVar18 = uVar31;
          while (*(uint *)(PTR_g_wifi_menuconfig_401000bc + 8) < uVar18) {
            memw();
            uVar18 = uVar18 - *(uint *)(PTR_g_wifi_menuconfig_401000bc + 8);
            if ((*puVar23 >> 0x1e & 1) == 1) {
              uVar9 = 1;
              break;
            }
            puVar23 = puVar23 + 3;
            if (*(uint **)0x3ffea614 + (uint)(byte)PTR_g_wifi_menuconfig_401000bc[2] * 3 <=
                puVar23) {
              puVar23 = *(uint **)0x3ffea614;
            }
          }
          memw();
          uVar18 = 1;
          if ((*puVar23 >> 0x1e & 1) == 0) {
            uVar9 = 1;
            puVar8 = (undefined4 *)0x0;
          }
          else {
            puVar8 = (undefined4 *)0x0;
            if (uVar9 == 0) {
              puVar8 = esf_rx_buf_alloc(7);
            }
          }
          uVar30 = 0;
          if (puVar8 == (undefined4 *)0x0) {
            uVar30 = uVar18;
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
          iVar7 = 1;
          puVar23 = puVar32;
          while (*(uint *)(PTR_g_wifi_menuconfig_401000bc + 8) < uVar31) {
            uVar31 = uVar31 - *(uint *)(PTR_g_wifi_menuconfig_401000bc + 8);
            memw();
            if ((*puVar32 & 0x40000000) != 0) break;
            puVar32 = puVar32 + 3;
            if (*(uint **)0x3ffea614 + (uint)(byte)PTR_g_wifi_menuconfig_401000bc[2] * 3 <=
                puVar32) {
              puVar32 = *(uint **)0x3ffea614;
            }
            memw();
            iVar7 = iVar7 + 1;
            memw();
            *puVar32 = *puVar32 & 0x7fffffff;
            wDev_Clear_hwrxdescbit(puVar32);
            if (uVar9 == 0) {
              memw();
              memw();
              memw();
              *puVar32 = *puVar32 & 0xe0ffffff | ((*puVar32 >> 0x18 & 0x1f) + 1 & 0x1f) << 0x18;
            }
          }
          puVar28 = (undefined4 *)0x3ffea614;
          if (uVar9 == 0) {
            puVar26[2] = puVar26[2] & 0xfff0ffff | (uVar22 & 0xf) << 0x10;
            puVar26 = (uint *)puVar23[1];
            iVar11 = puVar8[10];
            *(int *)(iVar11 + 4) = iVar14 + iVar10;
            puVar8[3] = puVar26 + 3;
            puVar8[4] = puVar26;
            *puVar8 = puVar23;
            *(short *)(puVar8 + 2) = (short)iVar7;
            *(char *)(iVar11 + 3) = (char)uVar22;
            uVar22 = 0xc000;
            uVar30 = *puVar26;
            *(undefined2 *)(puVar8 + 7) = uVar3;
            uVar18 = uVar30 >> 0x10 & 0xfff;
            if ((uVar30 & uVar22) != 0) {
              uVar18 = puVar26[1] >> 8 & 0xffff;
            }
            uVar18 = (int)(puVar26 + 3) + uVar18;
            uVar22 = *(uint *)0x3ffea610;
            if (uVar22 < uVar18) {
              (*(code *)PTR_memcpy_401000f0)(uVar22,*(undefined4 *)0x3ffea60c,uVar18 - uVar22)
              ;
            }
            lmacRxDone(puVar8);
            puVar28 = (undefined4 *)0x3ffea614;
          }
        }
        else {
          iVar11 = 0xc;
          iVar7 = *(int *)(*(int *)(PTR_wDevCtrl_401000cc + 0x20) + 4);
          uStack_60 = *(int *)(PTR_g_wifi_menuconfig_401000bc + 8) - 0xc;
          if ((*(byte *)(uVar18 + 0xd) >> 6 & 1) == 0) {
            iVar11 = 4;
          }
          iStack_5c = 0;
          local_70 = puVar23;
          while( true ) {
            memw();
            puVar32 = (uint *)(iStack_5c * 4 + iVar7);
            puVar27 = PTR_wDevCtrl_401000cc;
            if ((int)(**(uint **)(PTR_wDevCtrl_401000cc + 0x20) >> 0xe & 0x3ff) <= iStack_5c) break;
            uVar30 = (uint)(byte)*puVar32;
            puVar29 = local_70;
            uVar18 = uStack_60;
            if ((uVar30 == 0) && (*PTR_g_wifi_menuconfig_401000bc != '\0')) {
              ptr = _heap_caps_malloc(0xc,4,PTR_s_wdev_c_40106210,0x26f);
              uVar12 = 1;
              puVar8 = (undefined4 *)0x0;
              if ((ptr != (void *)0x0) &&
                 (uVar12 = uVar30, puVar8 = esf_rx_buf_alloc(7), puVar8 == (undefined4 *)0x0)) {
                _heap_caps_free(ptr,PTR_s_wdev_c_40106210,0x278);
                uVar12 = 1;
              }
              uVar18 = *puVar32 >> 8 & 0xfff;
              if (uVar18 < 0x18) break;
              if ((*puVar26 & 0xc000) == 0) {
                *puVar26 = *puVar26 & 0xf000ffff | uVar18 << 0x10;
              }
              else {
                puVar26[1] = puVar26[1] & 0xff0000ff | uVar18 << 8;
              }
              puVar26[2] = puVar26[2] & 0xfff0ffff | (uVar22 & 0xf) << 0x10;
              *puVar32 = *puVar32 & 0xfff000ff |
                         ((uVar18 - iVar11 & 0xfff) + 3 & 0xffc & 0xfff) << 8;
              uVar30 = local_70[1];
              iVar21 = *(int *)(PTR_g_wifi_menuconfig_401000bc + 8);
              if (uVar12 == 0) {
                memw();
                memw();
                memw();
                *local_70 = *local_70 & 0xe0ffffff |
                            ((*local_70 >> 0x18 & 0x1f) + 1 & 0x1f) << 0x18;
              }
              sVar16 = 1;
              uVar18 = uStack_60;
              while( true ) {
                puVar27 = 0x3ffea614;
                uVar9 = *puVar32 >> 8 & 0xfff;
                if (uVar9 <= uVar18) break;
                *puVar32 = *puVar32 & 0xfff000ff | (uVar9 - uVar18 & 0xfff) << 8;
                uVar18 = 0xe0ffffff;
                puVar29 = puVar29 + 3;
                if (*(uint **)puVar27 + (uint)(byte)PTR_g_wifi_menuconfig_401000bc[2] * 3 <= puVar29
                   ) {
                  puVar29 = *(uint **)puVar27;
                }
                memw();
                sVar16 = sVar16 + 1;
                memw();
                *puVar29 = *puVar29 & 0xe0ffffff;
                memw();
                memw();
                *puVar29 = *puVar29 & 0x7fffffff;
                wDev_Clear_hwrxdescbit(puVar29);
                if (uVar12 == 0) {
                  memw();
                  memw();
                  *puVar29 = *puVar29 & uVar18 | 0x1000000;
                }
                uVar18 = *(uint *)(PTR_g_wifi_menuconfig_401000bc + 8);
              }
              uVar18 = uVar18 - uVar9;
              if (uVar12 == 0) {
                iVar21 = uVar30 + (iVar21 - uStack_60);
                puVar32 = (uint *)(*(code *)PTR_memcpy_401000f0)(ptr,puVar26,0xc);
                puVar15 = (uint *)puVar8[10];
                puVar15[1] = iVar14 + iVar10;
                puVar8[4] = puVar32;
                puVar8[3] = iVar21;
                *(char *)((int)puVar15 + 3) = (char)uVar22;
                *(short *)(puVar8 + 2) = sVar16;
                *(undefined2 *)(puVar8 + 7) = uVar3;
                *puVar8 = local_70;
                *puVar15 = *puVar15 | 0x10;
                uVar30 = *puVar32 >> 0x10 & 0xfff;
                if ((*puVar32 & 0xc000) != 0) {
                  uVar30 = puVar32[1] >> 8 & 0xffff;
                }
                uVar12 = *(uint *)0x3ffea610;
                if (uVar12 < iVar21 + uVar30) {
                  (*(code *)PTR_memcpy_401000f0)
                            (uVar12,*(undefined4 *)0x3ffea60c,(iVar21 + uVar30) - uVar12);
                }
                lmacRxDone(puVar8);
              }
            }
            uStack_60 = uVar18;
            local_70 = puVar29;
            iStack_5c = iStack_5c + 1;
          }
          puVar26 = *(uint **)(puVar27 + 0x20);
          memw();
          memw();
          *puVar26 = *puVar26 & 0xbfffffff;
          memw();
          memw();
          *puVar26 = *puVar26 & 0xdfffffff;
          memw();
          memw();
          memw();
          *puVar26 = *puVar26 & 0xff000fff | (*puVar26 & 0xfff) << 0xc;
          memw();
          memw();
          *puVar26 = *puVar26 | 0x80000000;
          *(uint *)(puVar27 + 0x20) = puVar26[2];
          puVar28 = (undefined4 *)0x3ffea614;
        }
        while (puVar27 = PTR_g_wifi_menuconfig_401000bc, memw(), (*puVar23 & 0x40000000) == 0) {
          memw();
          puVar8 = puVar28;
          if ((*puVar23 >> 0x18 & 0x1f) == 0) {
            memw();
            memw();
            *puVar23 = *puVar23 & 0xbfffffff;
            memw();
            memw();
            *puVar23 = *puVar23 & 0xdfffffff;
            memw();
            memw();
            memw();
            *puVar23 = *puVar23 & 0xff000fff | (*puVar23 & 0xfff) << 0xc;
            memw();
            memw();
            *puVar23 = *puVar23 | 0x80000000;
            wDev_Set_hwrxdescbit(puVar23);
          }
          if (puVar4 == puVar23) break;
          puVar23 = puVar23 + 3;
          puVar28 = puVar8;
          if ((uint *)*puVar8 + (uint)(byte)PTR_g_wifi_menuconfig_401000bc[2] * 3 <= puVar23) {
            puVar23 = (uint *)*puVar8;
          }
        }
        memw();
        if ((*puVar23 >> 0x18 & 0x1f) == 0) {
          memw();
          memw();
          *puVar23 = *puVar23 & 0xbfffffff;
          memw();
          memw();
          *puVar23 = *puVar23 & 0xdfffffff;
          memw();
          memw();
          memw();
          *puVar23 = *puVar23 & 0xff000fff | (*puVar23 & 0xfff) << 0xc;
          memw();
          memw();
          *puVar23 = *puVar23 | 0x80000000;
          wDev_Set_hwrxdescbit(puVar23);
        }
        if (puVar4 == puVar23) goto code_r0x40107512;
        puVar23 = puVar23 + 3;
        if ((uint *)*puVar28 + (uint)(byte)puVar27[2] * 3 <= puVar23) {
          puVar23 = (uint *)*puVar28;
        }
        *(uint **)(PTR_wDevCtrl_401000cc + 4) = puVar23;
      } while( true );
    }
    memw();
    puVar4 = (uint *)*0x3ff20014;
    puVar32 = (uint *)0x0;
    puVar23 = *(uint **)(PTR_wDevCtrl_401000cc + 4);
    puVar26 = (uint *)0x0;
LAB_40106920:
    puVar29 = (uint *)puVar23[1];
    wDev_Clear_hwrxdescbit(puVar23);
    memw();
    memw();
    *puVar23 = *puVar23 & 0x7fffffff;
    uVar22 = chm_get_current_channel();
    puVar27 = PTR_wDevCtrl_401000cc;
    puVar29[2] = puVar29[2] & 0xfff0ffff | (uVar22 & 0xf) << 0x10;
    if (*puVar27 == '\0') {
LAB_401069f8:
      if (local_70 != (uint *)0x0) {
        if ((puVar29[1] & 0x8000000) == 0) {
          uVar22 = *puVar29 >> 0x10 & 0xfff;
          if ((*puVar29 & 0xc000) != 0) {
            uVar22 = puVar29[1] >> 8 & 0xffff;
          }
        }
        else {
          uVar22 = **(uint **)(*(int *)(puVar27 + 0x20) + 4) >> 8 & 0xfff;
        }
        if (((*(uint *)0x3ffe81f8 < uVar22) || (uVar22 < *(uint *)0x3ffea5f8)) ||
           (sVar5 = heap_caps_get_dram_free_size(), sVar5 < 0x800)) goto LAB_40106a48;
      }
    }
    else {
      uVar22 = puVar23[1];
      uStack_68 = *(byte *)(uVar22 + 0xc) & 0xf;
      if ((*(byte *)(uVar22 + 0xc) & 0xf) == 0) {
        if ((*(byte *)(uVar22 + 0xc) & 0xf0) == 0x80) {
          uStack_64 = 0x40;
        }
        else if ((*(byte *)(uVar22 + 0xc) & 0xf0) == 0x40) {
          uStack_64 = 0x80;
        }
        else {
          uStack_64 = 0x100;
          if ((*(byte *)(uVar22 + 0xc) & 0xf0) != 0x50) {
            uStack_64 = uStack_68;
          }
        }
        local_70 = (uint *)0x1;
      }
      else if ((*(byte *)(uVar22 + 0xc) & 0xf) == 4) {
        uStack_68 = 1;
        local_70 = (uint *)0x2;
      }
      else {
        local_70 = (uint *)0x14;
        if ((*(byte *)(uVar22 + 0xc) & 0xf) == 8) {
          local_70 = (uint *)0x4;
        }
        uStack_68 = 2;
      }
      uVar22 = *(uint *)0x3ffe8204;
      puVar15 = (uint *)0;
      if ((uVar22 & (uint)local_70) != 0) {
        puVar15 = local_70;
      }
      local_70 = puVar15;
      if (((uStack_68 != 0) || (uVar22 >> 6 == 0)) || ((uVar22 & uStack_64) != 0))
      goto LAB_401069f8;
LAB_40106a48:
      local_70 = (uint *)0x0;
    }
    if ((puVar29[1] & 0x8000000) == 0) {
      if (local_70 != (uint *)0x0) {
        uVar22 = *puVar29 >> 0x10 & 0xfff;
        if ((*puVar29 & 0xc000) != 0) {
          uVar22 = puVar29[1] >> 8 & 0xffff;
        }
        if (*(uint *)0x3ffe81fc < uVar22) {
          uVar22 = *(uint *)0x3ffe81fc & 0xffff;
        }
        uVar18 = uVar22 + 0xc & 0xffff;
        puVar26 = _heap_caps_malloc(uVar18 + 8,4,PTR_s_wdev_c_40106210,0xaf9);
        uVar22 = *(uint *)0x3ffea610;
        if (uVar22 < (int)puVar29 + uVar18) {
          (*(code *)PTR_memcpy_401000f0)
                    (uVar22,*(undefined4 *)0x3ffea60c,((int)puVar29 + uVar18) - uVar22);
        }
        if (puVar26 != (uint *)0x0) {
          puVar32 = puVar26 + 2;
          (*(code *)PTR_memcpy_401000f0)(puVar32,puVar29,uVar18);
        }
      }
    }
    else if (local_70 != (uint *)0x0) {
      puVar15 = *(uint **)(puVar27 + 0x20);
      uVar22 = 0;
      pcVar20 = (char *)puVar15[1];
      do {
        memw();
        if ((((char *)(puVar15[1] + (*puVar15 >> 0xc & 0xfff)) <= pcVar20) ||
            (*(byte *)((int)puVar29 + 9) <= uVar22)) || (memw(), (*puVar23 & 0xfff) < 0x18))
        goto LAB_40106b00;
        if (((byte)(*pcVar20 + 0x1fU) < 0x1c) || (*pcVar20 == '\0')) {
          if (uVar22 == 0) {
            puVar26 = _heap_caps_malloc((uint)*(byte *)((int)puVar29 + 9) * 2 + 0x40,4,
                                        PTR_s_wdev_c_40106210,0xad6);
            if (puVar26 == (uint *)0x0) goto LAB_40106b00;
            puVar32 = puVar26 + 2;
            (*(code *)PTR_memcpy_401000f0)(puVar32,puVar29,0xc);
            (*(code *)PTR_memcpy_401000f0)(puVar26 + 5,puVar29 + 3,0x28);
            *(ushort *)(puVar26 + 0xf) = (ushort)((uint)*(undefined4 *)pcVar20 >> 8) & 0xfff;
          }
          else if (puVar32 != (uint *)0x0) {
            *(ushort *)((int)puVar32 + uVar22 * 2 + 0x34) =
                 (ushort)((uint)*(undefined4 *)pcVar20 >> 8) & 0xfff;
          }
          uVar22 = uVar22 + 1 & 0xff;
        }
        pcVar20 = pcVar20 + 4;
      } while( true );
    }
    goto LAB_40106bc2;
  }
LAB_40107545:
  if ((uStack_6c & 0x20000000) != 0) {
    pp_post(0xc,0);
  }
  if ((uStack_6c & 0x100000) != 0) {
    ets_printf(PTR_s__s__u_40106358,0x402683d9,0x679);
    do {
                    /* WARNING: Do nothing block with infinite loop */
    } while( true );
  }
  piVar2 = 0x3ff00000;
  if ((uStack_6c & 0x10000000) != 0) {
    ets_printf(PTR_s__s__u_40106358,0x402683d9,0x67e);
    do {
                    /* WARNING: Do nothing block with infinite loop */
    } while( true );
  }
LAB_40107581:
  do {
    memw();
    *piVar2 = 0;
    memw();
  } while (*piVar2 != 0);
  *PTR_NMIIrqIsOn_40106338 = *PTR_NMIIrqIsOn_40106338 + -1;
  if (*PTR_wDevCtrl_401000cc != '\0') {
    memw();
    *0x3ff20c24 = uStack_6c;
  }
  memw();
  *0x3ff20c18 = uVar17;
  return;
LAB_40106585:
  memw();
  if ((*0x3ff20c1c & 4) != 0) goto LAB_401068ff;
  goto LAB_40106590;
code_r0x40107512:
  puVar23 = puVar4 + 3;
  if ((uint *)*puVar28 + (uint)(byte)puVar27[2] * 3 <= puVar4 + 3) {
    puVar23 = (uint *)*puVar28;
  }
  *(uint **)(PTR_wDevCtrl_401000cc + 4) = puVar23;
  wDev_Check_And_Move_hwbuf();
  goto LAB_40107545;
LAB_40106b00:
  puVar27 = PTR_wDevCtrl_401000cc;
  puVar29 = *(uint **)(PTR_wDevCtrl_401000cc + 0x20);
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
  *(uint *)(puVar27 + 0x20) = puVar29[2];
LAB_40106bc2:
  if ((local_70 != (uint *)0x0) && (puVar26 != (uint *)0x0)) {
    puVar26[1] = (uint)puVar32;
    *puVar26 = uStack_68;
    iVar6 = pp_post(9,(uint32_t)puVar26);
    if (iVar6 == 1) {
      _heap_caps_free(puVar26,PTR_s_wdev_c_40106210,0xb0b);
    }
  }
  uVar30 = 0xbfffffff;
  uVar18 = 0xdfffffff;
  uVar22 = 0xff000fff;
  puVar27 = PTR_g_wifi_menuconfig_401000bc;
  puVar15 = *(uint **)0x3ffea614;
  puVar29 = puVar23;
  while (memw(), (*puVar29 & 0x40000000) == 0) {
    memw();
    if ((*puVar29 >> 0x18 & 0x1f) == 0) {
      memw();
      memw();
      *puVar29 = *puVar29 & uVar30;
      memw();
      memw();
      *puVar29 = *puVar29 & uVar18;
      memw();
      memw();
      memw();
      *puVar29 = *puVar29 & uVar22 | (*puVar29 & 0xfff) << 0xc;
    }
    if (puVar4 == puVar29) break;
    puVar29 = puVar29 + 3;
    if (puVar15 + (uint)(byte)puVar27[2] * 3 <= puVar29) {
      puVar29 = puVar15;
    }
  }
  uVar22 = 0x80000000;
  memw();
  memw();
  *puVar23 = *puVar23 | 0x80000000;
  wDev_Set_hwrxdescbit(puVar23);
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
  puVar27 = PTR_wDevCtrl_401000cc;
  memw();
  memw();
  *puVar29 = *puVar29 | uVar22;
  if (puVar4 == puVar29) goto LAB_40106cda;
  puVar23 = puVar29 + 3;
  if (puVar15 + (uint)(byte)PTR_g_wifi_menuconfig_401000bc[2] * 3 <= puVar29 + 3) {
    puVar23 = puVar15;
  }
  *(uint **)(puVar27 + 4) = puVar23;
  goto LAB_40106920;
LAB_40106cda:
  puVar23 = puVar4 + 3;
  if (puVar15 + (uint)(byte)PTR_g_wifi_menuconfig_401000bc[2] * 3 <= puVar4 + 3) {
    puVar23 = puVar15;
  }
  *(uint **)(puVar27 + 4) = puVar23;
  goto LAB_40107545;
}

