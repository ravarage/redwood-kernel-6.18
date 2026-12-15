# Power rails (generated)

All rails defined in the booted device tree, with their allowed voltage range and the devices that draw from
them. Live voltages and the live consumer tree follow (debugfs `regulator/regulator_summary`).

| Rail | DT node | Min V | Max V | Consumers in DT |
|---|---|---|---|---|
| cam_cc_bps_gdsc | `soc/regulator-cam-cc-bps-gdsc` | - | - | soc/qcom,bps `bps-vdd` |
| cam_cc_ife_0_gdsc | `soc/regulator-cam-cc-ife-0-gdsc` | - | - | soc/qcom,csid0 `ife0`<br>soc/qcom,vfe0 `ife0` |
| cam_cc_ife_1_gdsc | `soc/regulator-cam-cc-ife-1-gdsc` | - | - | soc/qcom,csid1 `ife1`<br>soc/qcom,vfe1 `ife1` |
| cam_cc_ife_2_gdsc | `soc/regulator-cam-cc-ife-2-gdsc` | - | - | soc/qcom,csid2 `ife2`<br>soc/qcom,vfe2 `ife2` |
| cam_cc_ipe_0_gdsc | `soc/regulator-cam-cc-ipe-0-gdsc` | - | - | soc/qcom,ipe0 `ipe0-vdd` |
| cam_cc_titan_top_gdsc | `soc/regulator-cam-cc-titan-top-gdsc` | - | - | soc/qcom,csiphy0 `gdscr`<br>soc/qcom,csiphy1 `gdscr`<br>soc/qcom,csiphy2 `gdscr`<br>soc/qcom,csiphy3 `gdscr`<br>soc/qcom,csiphy4 `gdscr`<br>soc/qcom,cci0 `gdscr`<br>qcom,cci0/qcom,eeprom0 `cam_clk`<br>qcom,cci0/qcom,cam-sensor0 `cam_clk`<br>qcom,cci0/qcom,eeprom1 `cam_clk`<br>qcom,cci0/qcom,cam-sensor1 `cam_clk`<br>soc/qcom,cci1 `gdscr`<br>qcom,cci1/qcom,eeprom2 `cam_clk`<br>qcom,cci1/qcom,cam-sensor2 `cam_clk`<br>qcom,cci1/qcom,eeprom3 `cam_clk`<br>qcom,cci1/qcom,cam-sensor3 `cam_clk`<br>soc/qcom,cpas-cdm0 `camss`<br>soc/qcom,csid0 `camss`<br>soc/qcom,vfe0 `camss`<br>soc/qcom,csid1 `camss`<br>soc/qcom,vfe1 `camss`<br>soc/qcom,csid2 `camss`<br>soc/qcom,vfe2 `camss`<br>soc/qcom,csid-lite0 `camss`<br>soc/qcom,vfe-lite0 `camss`<br>soc/qcom,csid-lite1 `camss`<br>soc/qcom,vfe-lite1 `camss`<br>soc/qcom,a5 `camss-vdd`<br>soc/qcom,jpegenc `camss-vdd`<br>soc/qcom,jpegdma `camss-vdd`<br>soc/qcom,lrme `camss-vdd`<br>soc/qcom,cam-cpas `camss-vdd` |
| camera_ultra_dvdd_ldo | `abl-overlay-sink/gpio-regulator@1` | 1.200 | 1.200 | - |
| camera_ultra_dvdd_ldo | `/regulator-cam-ultra-dvdd` | 1.200 | 1.200 | qcom,cci1/qcom,eeprom3 `cam_vdig`<br>qcom,cci1/qcom,cam-sensor3 `cam_vdig` |
| camera_wide_vana_ldo | `abl-overlay-sink/gpio-regulator@0` | 2.800 | 2.800 | - |
| camera_wide_vana_ldo | `/regulator-cam-wide-vana` | 2.800 | 2.800 | qcom,cci0/qcom,eeprom0 `cam_vana`<br>qcom,cci0/qcom,cam-sensor0 `cam_vana` |
| gpu_cx_gdsc | `soc/regulator-gpu-cx-gdsc` | - | - | soc/qcom,kgsl-iommu@3da0000 `vddcx`<br>soc/qcom,gmu@3d69000 `vddcx` |
| gpu_gx_gdsc | `soc/regulator-gpu-gx-gdsc` | - | - | soc/qcom,gmu@3d69000 `vdd` |
| lcdb_bst | `qcom,lcdb@fd00/bst` | 4.700 | 6.400 | - |
| lcdb_ldo | `qcom,lcdb@fd00/ldo` | 4.400 | 6.000 | - |
| lcdb_ncp | `qcom,lcdb@fd00/ncp` | 4.400 | 6.000 | - |
| pm8008i-chip-en | `pm8008-chip@900/qcom,pm8008-chip-en` | - | - | - |
| pm8008i_l1 | `regulators/ldo1` | 1.000 | 1.200 | qcom,cci0/qcom,eeprom0 `cam_vdig`<br>qcom,cci0/qcom,cam-sensor0 `cam_vdig` |
| pm8008i_l1 | `qcom,pm8008i-regulator/regulator@4000` | 1.000 | 1.200 | - |
| pm8008i_l2 | `regulators/ldo2` | 1.200 | 1.200 | qcom,cci0/qcom,eeprom1 `cam_vdig`<br>qcom,cci0/qcom,cam-sensor1 `cam_vdig` |
| pm8008i_l2 | `qcom,pm8008i-regulator/regulator@4100` | 1.200 | 1.200 | - |
| pm8008i_l3 | `regulators/ldo3` | 2.704 | 3.000 | qcom,cci0/qcom,eeprom1 `cam_vana`<br>qcom,cci0/qcom,cam-sensor1 `cam_vana` |
| pm8008i_l3 | `qcom,pm8008i-regulator/regulator@4200` | 2.700 | 3.000 | - |
| pm8008i_l4 | `regulators/ldo4` | 2.704 | 2.896 | qcom,cci1/qcom,eeprom3 `cam_vana`<br>qcom,cci1/qcom,cam-sensor3 `cam_vana` |
| pm8008i_l4 | `qcom,pm8008i-regulator/regulator@4300` | 2.700 | 2.900 | - |
| pm8008i_l5 | `regulators/ldo5` | 1.704 | 1.896 | qcom,cci0/qcom,actuator0 `cam_vio`<br>qcom,cci0/qcom,eeprom0 `cam_vio`<br>qcom,cci0/qcom,cam-sensor0 `cam_vio`<br>qcom,cci0/qcom,eeprom1 `cam_vio`<br>qcom,cci0/qcom,cam-sensor1 `cam_vio`<br>qcom,cci1/qcom,eeprom3 `cam_vio`<br>qcom,cci1/qcom,cam-sensor3 `cam_vio` |
| pm8008i_l5 | `qcom,pm8008i-regulator/regulator@4400` | 1.700 | 1.900 | - |
| pm8008i_l6 | `regulators/ldo6` | 1.800 | 1.800 | qcom,cci1/qcom,eeprom2 `cam_vdig`<br>qcom,cci1/qcom,cam-sensor2 `cam_vdig` |
| pm8008i_l6 | `qcom,pm8008i-regulator/regulator@4500` | 1.800 | 1.800 | - |
| pm8008i_l7 | `regulators/ldo7` | 2.704 | 3.000 | qcom,cci1/qcom,eeprom2 `cam_vana`<br>qcom,cci1/qcom,cam-sensor2 `cam_vana` |
| pm8008i_l7 | `qcom,pm8008i-regulator/regulator@4600` | 2.700 | 3.000 | - |
| pm8008j-chip-en | `pm8008-chip@900/qcom,pm8008-chip-en` | - | - | - |
| pm8008j_l1 | `qcom,pm8008j-regulator/regulator@4000` | 0.950 | 1.150 | - |
| pm8008j_l2 | `qcom,pm8008j-regulator/regulator@4100` | 0.950 | 1.250 | - |
| pm8008j_l3 | `qcom,pm8008j-regulator/regulator@4200` | 1.460 | 1.800 | - |
| pm8008j_l4 | `qcom,pm8008j-regulator/regulator@4300` | 1.504 | 1.600 | - |
| pm8008j_l5 | `qcom,pm8008j-regulator/regulator@4400` | 2.700 | 2.900 | - |
| pm8008j_l6 | `qcom,pm8008j-regulator/regulator@4500` | 2.800 | 2.800 | - |
| pm8008j_l7 | `qcom,pm8008j-regulator/regulator@4600` | 3.000 | 3.544 | - |
| ts_avdd | `/ts-avdd-regulator` | - | - | spi@a94000/touchscreen@0 `avdd` |
| video_cc_mvs0_gdsc | `soc/regulator-video-mvs0-gdsc` | - | - | soc/qcom,vidc@aa00000 `vcodec` |
| video_cc_mvsc_gdsc | `soc/regulator-video-mvsc-gdsc` | - | - | soc/qcom,vidc@aa00000 `iris-ctl` |
| vph_pwr | `/vph-pwr-regulator` | 3.700 | 3.700 | rsc@18200000/regulators-0 `vdd-s1`<br>rsc@18200000/regulators-0 `vdd-s7`<br>rsc@18200000/regulators-0 `vdd-s8`<br>rsc@18200000/regulators-1 `vdd-bob`<br>rsc@18200000/regulators-1 `vdd-s1` |
| vreg_bob | `regulators-1/bob` | 3.008 | 3.960 | i2c@984000/pmic@8 `vdd-l3-l4`<br>i2c@984000/pmic@8 `vdd-l7`<br>rsc@18200000/regulators-0 `vdd-l2-l7`<br>rsc@18200000/regulators-0 `vdd-l11-l17-l18-l19`<br>rsc@18200000/regulators-1 `vdd-l6-l9-l11`<br>bolero-cdc/wcd938x-codec `cdc-vdd-mic-bias`<br>qcom,cci0/qcom,eeprom0 `cam_bob`<br>qcom,cci0/qcom,cam-sensor0 `cam_bob`<br>qcom,cci0/qcom,eeprom1 `cam_bob`<br>qcom,cci0/qcom,cam-sensor1 `cam_bob`<br>qcom,cci1/qcom,eeprom2 `cam_bob`<br>qcom,cci1/qcom,cam-sensor2 `cam_bob`<br>qcom,cci1/qcom,eeprom3 `cam_bob`<br>qcom,cci1/qcom,cam-sensor3 `cam_bob`<br>/regulator-cam-wide-vana `vin` |
| vreg_l10c_0p88 | `regulators-1/ldo10` | 0.720 | 1.050 | soc/phy@88e3000 `vdda-pll`<br>soc/qcom,mdss_dsi_phy0@ae94900 `vdda-0p9`<br>soc/qcom,csiphy0 `csi-vdd-0p9`<br>soc/qcom,csiphy1 `csi-vdd-0p9`<br>soc/qcom,csiphy2 `csi-vdd-0p9`<br>soc/qcom,csiphy3 `csi-vdd-0p9`<br>soc/qcom,csiphy4 `csi-vdd-0p9` |
| vreg_l11c_bt | `regulators-1/ldo11` | 2.800 | 3.544 | soc/bt-wcn6750 `qcom,bt-vdd-asd` |
| vreg_l12c_1p8 | `regulators-1/ldo12` | 1.800 | 1.800 | soc/qcom,dsi-display-primary `vddio` |
| vreg_l13c_3p0 | `regulators-1/ldo13` | 3.000 | 3.000 | soc/qcom,dsi-display-primary `vdd` |
| vreg_l16b_1p232 | `regulators-0/ldo16` | 1.232 | 1.256 | soc/qcom,dsi-display-primary `dvdd` |
| vreg_l17b_1p8 | `regulators-0/ldo17` | 1.700 | 1.900 | bolero-cdc/wcd938x-codec `cdc-vdd-buck` |
| vreg_l18b_1p8 | `regulators-0/ldo18` | 1.800 | 2.000 | i2c@990000/nq@28 `qcom,sn-vdd-1p8`<br>bolero-cdc/wcd938x-codec `cdc-vdd-rxtx`<br>bolero-cdc/wcd938x-codec `cdc-vddpx` |
| vreg_l19b_bt | `regulators-0/ldo19` | 1.800 | 2.000 | soc/bt-wcn6750 `qcom,bt-vdd-io` |
| vreg_l1c_1p8 | `regulators-1/ldo1` | 1.800 | 1.980 | soc/phy@88e3000 `vdda18` |
| vreg_l2b_3p072 | `regulators-0/ldo2` | 2.700 | 3.544 | soc/phy@88e3000 `vdda33` |
| vreg_l2c_1p8 | `regulators-1/ldo2` | 1.800 | 1.800 | spi@a94000/touchscreen@0 `vddio`<br>spi@a94000/touchscreen@0 `iovdd` |
| vreg_l3c_3p3 | `regulators-1/ldo3` | 3.304 | 3.304 | soc/fingerprint_goodix `l3c_vdd` |
| vreg_l6b_1p2 | `regulators-0/ldo6` | 1.200 | 1.200 | soc/qcom,mdss_dsi_ctrl0@ae94000 `vdda-1p2`<br>soc/qcom,csiphy0 `csi-vdd-1p2`<br>soc/qcom,csiphy1 `csi-vdd-1p2`<br>soc/qcom,csiphy2 `csi-vdd-1p2`<br>soc/qcom,csiphy3 `csi-vdd-1p2`<br>soc/qcom,csiphy4 `csi-vdd-1p2` |
| vreg_l9c_cam | `regulators-1/ldo9` | 2.700 | 3.544 | qcom,cci0/qcom,actuator0 `cam_vaf`<br>qcom,cci0/qcom,cam-sensor0 `cam_vaf` |
| vreg_s1b_1p856 | `regulators-0/smps1` | 1.840 | 2.040 | i2c@984000/pmic@8 `vdd-l5`<br>i2c@984000/pmic@8 `vdd-l6`<br>soc/wifi@17a10040 `vdd-1.8-xo`<br>rsc@18200000/regulators-1 `vdd-l1-l12`<br>soc/bt-wcn6750 `qcom,bt-vdd-rfa1` |
| vreg_s1c_bt | `regulators-1/smps1` | 2.180 | 2.210 | soc/bt-wcn6750 `qcom,bt-vdd-ipa-2p2` |
| vreg_s7b_0p952 | `regulators-0/smps7` | 0.535 | 1.120 | soc/wifi@17a10040 `vdd-cx-mx`<br>rsc@18200000/regulators-1 `vdd-l10`<br>soc/bt-wcn6750 `qcom,bt-vdd-aon`<br>soc/bt-wcn6750 `qcom,bt-vdd-dig`<br>soc/bt-wcn6750 `qcom,bt-vdd-rfacmn`<br>soc/bt-wcn6750 `qcom,bt-vdd-rfa-0p8` |
| vreg_s8b_bt | `regulators-0/smps8` | 1.256 | 1.500 | i2c@984000/pmic@8 `vdd-l1-l2`<br>soc/wifi@17a10040 `vdd-1.3-rfa`<br>soc/bt-wcn6750 `qcom,bt-vdd-rfa2`<br>/regulator-cam-ultra-dvdd `vin` |

## Live regulator tree

```
 regulator                      use open bypass  opmode voltage current     min     max
---------------------------------------------------------------------------------------
 regulator-dummy                  6    9      0 unknown     0mV     0mA     0mV     0mV 
    ae94400.qcom,mdss_dsi_phy0-gdsc   0                                 0mA     0mV     0mV
    spi15.0-irda_regulator        0                                 0mA     0mV     0mV
    1d87000.phy-vdda-pll          0                                18mA*    0mV     0mV
    1d87000.phy-vdda-phy          0                                97mA*    0mV     0mV
    vreg_l6b_1p2                  1    6      0  normal  1200mV     0mA  1200mV  1200mV 
       ae94000.qcom,mdss_dsi_ctrl0-vdda-1p2   0                                 0mA     0mV  1200mV
       ace8000.qcom,csiphy4-csi-vdd-1p2   0                                 0mA     0mV     0mV
       ace6000.qcom,csiphy3-csi-vdd-1p2   0                                 0mA     0mV     0mV
       ace4000.qcom,csiphy2-csi-vdd-1p2   0                                 0mA     0mV     0mV
       ace2000.qcom,csiphy1-csi-vdd-1p2   0                                 0mA     0mV     0mV
       ace0000.qcom,csiphy0-csi-vdd-1p2   0                                 0mA     0mV     0mV
    vreg_l16b_1p232               1    1      0  normal  1232mV     0mA  1232mV  1256mV 
       soc:qcom,dsi-display-primary-dvdd   0                                 0mA* 1232mV  1232mV
    vreg_l2c_1p8                  1    1      0  normal  1800mV     0mA  1800mV  1800mV 
       spi13.0-vddio              1                                 0mA     0mV     0mV
    vreg_l13c_3p0                 1    1      0  normal  3000mV     0mA  3000mV  3000mV 
       soc:qcom,dsi-display-primary-vdd   0                                 0mA     0mV  3000mV
    vreg_l3c_3p3                  1    1      0  normal  3304mV     0mA  3304mV  3304mV 
       soc:fingerprint_goodix-l3c_vdd   1                               200mA     0mV     0mV
 vph_pwr                          6    5      0 unknown  3700mV     0mA  3700mV  3700mV 
    vreg_s1b_1p856                3    5      0 unknown  1904mV     0mA  1840mV  2040mV 
       soc:bt-wcn6750-qcom,bt-vdd-rfa1   1                                 0mA  1840mV  2040mV
       vreg_l1c_1p8               1    1      0  normal  1800mV     0mA  1800mV  1976mV 
          88e3000.phy-vdda18      1                                 0mA     0mV     0mV
       vreg_l12c_1p8              1    1      0  normal  1800mV     0mA  1800mV  1800mV 
          soc:qcom,dsi-display-primary-vddio   0                                 0mA*    0mV  1800mV
       pm8008i_l5                 0    7      0 unknown  1704mV     0mA  1704mV  1896mV 
          ac4b000.qcom,cci1:qcom,eeprom3-cam_vio   0                                 0mA  1704mV  1800mV
          ac4a000.qcom,cci0:qcom,eeprom1-cam_vio   0                                 0mA  1704mV  1800mV
          ac4a000.qcom,cci0:qcom,eeprom0-cam_vio   0                                 0mA  1704mV  1800mV
          ac4b000.qcom,cci1:qcom,cam-sensor3-cam_vio   0                                 0mA  1704mV  1800mV
          ac4a000.qcom,cci0:qcom,cam-sensor1-cam_vio   0                                 0mA  1704mV  1800mV
          ac4a000.qcom,cci0:qcom,cam-sensor0-cam_vio   0                                 0mA  1704mV  1800mV
          ac4a000.qcom,cci0:qcom,actuator0-cam_vio   0                                 0mA     0mV     0mV
       pm8008i_l6                 0    2      0 unknown  1800mV     0mA  1800mV  1800mV 
          ac4b000.qcom,cci1:qcom,eeprom2-cam_vdig   0                                 0mA     0mV  1800mV
          ac4b000.qcom,cci1:qcom,cam-sensor2-cam_vdig   0                                 0mA     0mV  1800mV
    vreg_s7b_0p952                5    5      0 unknown   536mV     0mA   536mV  1120mV 
       soc:bt-wcn6750-qcom,bt-vdd-rfa-0p8   1                                 0mA   536mV  1120mV
       soc:bt-wcn6750-qcom,bt-vdd-dig   1                                 0mA   536mV  1120mV
       soc:bt-wcn6750-qcom,bt-vdd-rfacmn   1                                 0mA   536mV  1120mV
       soc:bt-wcn6750-qcom,bt-vdd-aon   1                                 0mA   536mV  1120mV
       vreg_l10c_0p88             1    7      0    idle   720mV     0mA   720mV  1048mV 
          ae94400.qcom,mdss_dsi_phy0-vdda-0p9   0                                 0mA   720mV   880mV
          ace8000.qcom,csiphy4-csi-vdd-0p9   0                                 0mA     0mV     0mV
          ace6000.qcom,csiphy3-csi-vdd-0p9   0                                 0mA     0mV     0mV
          ace4000.qcom,csiphy2-csi-vdd-0p9   0                                 0mA     0mV     0mV
          ace2000.qcom,csiphy1-csi-vdd-0p9   0                                 0mA     0mV     0mV
          ace0000.qcom,csiphy0-csi-vdd-0p9   0                                 0mA     0mV     0mV
          88e3000.phy-vdda-pll    1                                 0mA     0mV     0mV
    vreg_s8b_bt                   1    4      0 unknown  1256mV     0mA  1256mV  1496mV 
       soc:bt-wcn6750-qcom,bt-vdd-rfa2   1                                 0mA  1256mV  1496mV
       camera_ultra_dvdd_ldo      0    2      0 unknown  1200mV     0mA  1200mV  1200mV 
          ac4b000.qcom,cci1:qcom,eeprom3-cam_vdig   0                                 0mA     0mV     0mV
          ac4b000.qcom,cci1:qcom,cam-sensor3-cam_vdig   0                                 0mA     0mV  1200mV
       pm8008i_l1                 0    2      0 unknown  1000mV     0mA  1000mV  1200mV 
          ac4a000.qcom,cci0:qcom,eeprom0-cam_vdig   0                                 0mA     0mV     0mV
          ac4a000.qcom,cci0:qcom,cam-sensor0-cam_vdig   0                                 0mA  1000mV  1000mV
       pm8008i_l2                 0    2      0 unknown  1200mV     0mA  1200mV  1200mV 
          ac4a000.qcom,cci0:qcom,eeprom1-cam_vdig   0                                 0mA     0mV     0mV
          ac4a000.qcom,cci0:qcom,cam-sensor1-cam_vdig   0                                 0mA     0mV  1200mV
    vreg_bob                      5   23      0  normal  3320mV     0mA  3032mV  3960mV 
       ac4b000.qcom,cci1:qcom,eeprom3-cam_bob   0                                 0mA     0mV     0mV
       ac4b000.qcom,cci1:qcom,eeprom2-cam_bob   0                                 0mA     0mV     0mV
       ac4a000.qcom,cci0:qcom,eeprom1-cam_bob   0                                 0mA     0mV     0mV
       ac4a000.qcom,cci0:qcom,eeprom0-cam_bob   0                                 0mA     0mV     0mV
       ac4b000.qcom,cci1:qcom,cam-sensor3-cam_bob   0                                 0mA     0mV     0mV
       ac4b000.qcom,cci1:qcom,cam-sensor3-cam_bob   0                                 0mA     0mV     0mV
       ac4b000.qcom,cci1:qcom,cam-sensor2-cam_bob   0                                 0mA     0mV     0mV
       ac4b000.qcom,cci1:qcom,cam-sensor2-cam_bob   0                                 0mA     0mV     0mV
       ac4a000.qcom,cci0:qcom,cam-sensor1-cam_bob   0                                 0mA     0mV     0mV
       ac4a000.qcom,cci0:qcom,cam-sensor1-cam_bob   0                                 0mA     0mV     0mV
       ac4a000.qcom,cci0:qcom,cam-sensor0-cam_bob   0                                 0mA     0mV     0mV
       ac4a000.qcom,cci0:qcom,cam-sensor0-cam_bob   0                                 0mA     0mV     0mV
       wcd938x-codec-cdc-vdd-mic-bias   1                                30mA  3296mV  3320mV
       vreg_l2b_3p072             1    1      0  normal  2704mV     0mA  2704mV  3544mV 
          88e3000.phy-vdda33      1                                 0mA     0mV     0mV
       vreg_l17b_1p8              0    1      0  normal  1800mV     0mA  1704mV  1896mV 
          wcd938x-codec-cdc-vdd-buck   0                               600mA* 1800mV  1800mV
       vreg_l18b_1p8              3    3      0  normal  1800mV     0mA  1800mV  2000mV 
          wcd938x-codec-cdc-vddpx   1                                30mA  1800mV  1800mV
          wcd938x-codec-cdc-vdd-rxtx   1                                30mA  1800mV  1800mV
          4-0028-qcom,sn-vdd-1p8   1                                 0mA     0mV     0mV
       vreg_l19b_bt               1    1      0 unknown  1800mV     0mA  1800mV  2000mV 
          soc:bt-wcn6750-qcom,bt-vdd-io   1                                 0mA  1800mV  2000mV
       camera_wide_vana_ldo       0    2      0 unknown  2800mV     0mA  2800mV  2800mV 
          ac4a000.qcom,cci0:qcom,eeprom0-cam_vana   0                                 0mA     0mV     0mV
          ac4a000.qcom,cci0:qcom,cam-sensor0-cam_vana   0                                 0mA     0mV  2800mV
       vreg_l11c_bt               1    1      0 unknown  2800mV     0mA  2800mV  3544mV 
          soc:bt-wcn6750-qcom,bt-vdd-asd   1                                 0mA  2800mV  3544mV
       vreg_l9c_cam               0    2      0  normal  2704mV     0mA  2704mV  3544mV 
          ac4a000.qcom,cci0:qcom,cam-sensor0-cam_vaf   0                                 0mA     0mV     0mV
          ac4a000.qcom,cci0:qcom,actuator0-cam_vaf   0                                 0mA     0mV     0mV
       pm8008i_l3                 0    2      0 unknown  2704mV     0mA  2704mV  3000mV 
          ac4a000.qcom,cci0:qcom,eeprom1-cam_vana   0                                 0mA     0mV     0mV
          ac4a000.qcom,cci0:qcom,cam-sensor1-cam_vana   0                                 0mA  2704mV  2800mV
       pm8008i_l4                 0    2      0 unknown  2704mV     0mA  2704mV  2896mV 
          ac4b000.qcom,cci1:qcom,eeprom3-cam_vana   0                                 0mA     0mV     0mV
          ac4b000.qcom,cci1:qcom,cam-sensor3-cam_vana   0                                 0mA  2704mV  2800mV
       pm8008i_l7                 0    2      0 unknown  2704mV     0mA  2704mV  3000mV 
          ac4b000.qcom,cci1:qcom,eeprom2-cam_vana   0                                 0mA     0mV     0mV
          ac4b000.qcom,cci1:qcom,cam-sensor2-cam_vana   0                                 0mA  2704mV  2800mV
    vreg_s1c_bt                   1    1      0 unknown  2192mV     0mA  2192mV  2208mV 
       soc:bt-wcn6750-qcom,bt-vdd-ipa-2p2   1                                 0mA  2192mV  2208mV
 refgen                           1    5      0 unknown     0mV     0mA     0mV     0mV 
    ace8000.qcom,csiphy4-refgen   0                                 0mA     0mV     0mV
    ace6000.qcom,csiphy3-refgen   0                                 0mA     0mV     0mV
    ace4000.qcom,csiphy2-refgen   0                                 0mA     0mV     0mV
    ace2000.qcom,csiphy1-refgen   0                                 0mA     0mV     0mV
    ace0000.qcom,csiphy0-refgen   0                                 0mA     0mV     0mV
 ts_avdd                          1    1      0 unknown     0mV     0mA     0mV     0mV 
    spi13.0-avdd                  1                                 0mA     0mV     0mV
 gpu_cx_gdsc                      0    2      0 unknown     0mV     0mA     0mV     0mV 
    3d6a000.qcom,gmu-vddcx        0                                 0mA     0mV     0mV
    3da0000.qcom,kgsl-iommu-vddcx   0                                 0mA     0mV     0mV
 gpu_gx_gdsc                      0    1      0 unknown     0mV     0mA     0mV     0mV 
    3d6a000.qcom,gmu-vdd          0                                 0mA     0mV     0mV
 video_cc_mvsc_gdsc               0    1      0 unknown     0mV     0mA     0mV     0mV 
    aa00000.qcom,vidc-iris-ctl    0                                 0mA     0mV     0mV
 video_cc_mvs0_gdsc               0    1      0 unknown     0mV     0mA     0mV     0mV 
    aa00000.qcom,vidc-vcodec      0                                 0mA     0mV     0mV
 cam_cc_titan_top_gdsc            0   31      0 unknown     0mV     0mA     0mV     0mV 
    ac6b000.qcom,lrme-camss-vdd   0                                 0mA     0mV     0mV
    ac52000.qcom,jpegdma-camss-vdd   0                                 0mA     0mV     0mV
    ac4e000.qcom,jpegenc-camss-vdd   0                                 0mA     0mV     0mV
    ac00000.qcom,a5-camss-vdd     0                                 0mA     0mV     0mV
    ac4b000.qcom,cci1:qcom,eeprom3-cam_clk   0                                 0mA     0mV     0mV
    ac4b000.qcom,cci1:qcom,eeprom2-cam_clk   0                                 0mA     0mV     0mV
    ac4a000.qcom,cci0:qcom,eeprom1-cam_clk   0                                 0mA     0mV     0mV
    ac4a000.qcom,cci0:qcom,eeprom0-cam_clk   0                                 0mA     0mV     0mV
    ac4b000.qcom,cci1:qcom,cam-sensor3-cam_clk   0                                 0mA     0mV     0mV
    ac4b000.qcom,cci1:qcom,cam-sensor2-cam_clk   0                                 0mA     0mV     0mV
    ac4a000.qcom,cci0:qcom,cam-sensor1-cam_clk   0                                 0mA     0mV     0mV
    ac4a000.qcom,cci0:qcom,cam-sensor0-cam_clk   0                                 0mA     0mV     0mV
    ace8000.qcom,csiphy4-gdscr    0                                 0mA     0mV     0mV
    ace6000.qcom,csiphy3-gdscr    0                                 0mA     0mV     0mV
    ace4000.qcom,csiphy2-gdscr    0                                 0mA     0mV     0mV
    ace2000.qcom,csiphy1-gdscr    0                                 0mA     0mV     0mV
    ace0000.qcom,csiphy0-gdscr    0                                 0mA     0mV     0mV
    ac4b000.qcom,cci1-gdscr       0                                 0mA     0mV     0mV
    ac4a000.qcom,cci0-gdscr       0                                 0mA     0mV     0mV
    accb000.qcom,vfe-lite1-camss   0                                 0mA     0mV     0mV
    acc4000.qcom,vfe-lite0-camss   0                                 0mA     0mV     0mV
    acbd000.qcom,vfe2-camss       0                                 0mA     0mV     0mV
    acb6000.qcom,vfe1-camss       0                                 0mA     0mV     0mV
    acaf000.qcom,vfe0-camss       0                                 0mA     0mV     0mV
    accf000.qcom,csid-lite1-camss   0                                 0mA     0mV     0mV
    acc8000.qcom,csid-lite0-camss   0                                 0mA     0mV     0mV
    acc1000.qcom,csid2-camss      0                                 0mA     0mV     0mV
    acba000.qcom,csid1-camss      0                                 0mA     0mV     0mV
    acb3000.qcom,csid0-camss      0                                 0mA     0mV     0mV
    ac48000.qcom,cpas-cdm0-camss   0                                 0mA     0mV     0mV
    ac40000.qcom,cam-cpas-camss-vdd   0                                 0mA     0mV     0mV
 cam_cc_bps_gdsc                  0    1      0 unknown     0mV     0mA     0mV     0mV 
    ac6f000.qcom,bps-bps-vdd      0                                 0mA     0mV     0mV
 cam_cc_ife_0_gdsc                0    2      0 unknown     0mV     0mA     0mV     0mV 
    acaf000.qcom,vfe0-ife0        0                                 0mA     0mV     0mV
    acb3000.qcom,csid0-ife0       0                                 0mA     0mV     0mV
 cam_cc_ife_1_gdsc                0    2      0 unknown     0mV     0mA     0mV     0mV 
    acb6000.qcom,vfe1-ife1        0                                 0mA     0mV     0mV
    acba000.qcom,csid1-ife1       0                                 0mA     0mV     0mV
 cam_cc_ife_2_gdsc                0    2      0 unknown     0mV     0mA     0mV     0mV 
    acbd000.qcom,vfe2-ife2        0                                 0mA     0mV     0mV
    acc1000.qcom,csid2-ife2       0                                 0mA     0mV     0mV
 cam_cc_ipe_0_gdsc                0    1      0 unknown     0mV     0mA     0mV     0mV 
    ac87000.qcom,ipe0-ipe0-vdd    0                                 0mA     0mV     0mV
```
