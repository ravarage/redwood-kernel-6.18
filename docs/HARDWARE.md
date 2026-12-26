# Xiaomi POCO X5 Pro 5G / Redmi Note 12 Pro Speed ("redwood"): hardware map

This document describes the board as the Linux 6.18 port drives it: every part, how it is connected (bus,
address, pins), what powers it (rail and voltage), and which driver runs it. Facts come from three sources:

1. the device tree the 6.18 kernel booted (`live-dump/fdt.dts`, decompiled from `/sys/firmware/fdt`);
2. a read-only dump of the running phone (`live-dump/`: debugfs `gpio`, `pinmux-pins`, `regulator_summary`,
   `clk_summary`, sysfs buses and drivers), taken on kernel #110;
3. the stock Xiaomi device tree (`redwood-sm7325*.dtsi` in the 5.4 kernel) and the stock vendor partition, for
   names the 6.18 tree does not carry (for example which camera sits in which slot).

The full per-pin, per-rail and per-bus tables are generated (`generated/PINOUT.md`, `generated/POWER.md`,
`generated/BUSES.md`, `generated/DEVICES.md`) by `tools/gen_hw.py`; this page explains them. Rerun
`tools/dump.sh` on a rooted phone and `tools/gen_hw.py` to refresh them.

Conventions: GPIO numbers are SoC TLMM pins unless they say PMIC or LPI. SoC pads switch at **1.8 V**. "Active low"
means the line is asserted when it reads 0. Voltages are what the rail is set to (range in brackets when the
driver may move it).

## 1. Block diagram

```mermaid
flowchart LR
  subgraph SoC["Snapdragon 778G - SM7325 'yupik' (sc7280 family)"]
    CPU["CPU 4x A55 1.8 GHz + 3x A78 2.4 GHz + 1x A78 2.4 GHz"]
    GPU["Adreno 642L (KGSL)"]
    MDSS["MDSS / DPU + DSI0"]
    CAMSS["Spectra ISP: CSIPHY0-4, CCI0/1, IFE/IPE/BPS/ICP"]
    VIDC["Iris video codec"]
    QUP0["QUP wrapper 0 (geniqup@9c0000)"]
    QUP1["QUP wrapper 1 (geniqup@ac0000)"]
    LPASS["LPASS: ADSP, Bolero macros, LPI pins"]
    CDSP["CDSP (compute DSP)"]
    MPSS["Modem (MPSS)"]
    WPSS["WPSS (Wi-Fi CPU)"]
    UFS["UFS host (2 lanes) + QMP PHY"]
    USB["DWC3 USB 2.0 (Type-C via PMIC)"]
    IPA["IPA (modem data path)"]
    SPMI["SPMI arbiter"]
  end
  SPMI --- PMK8350["PMK8350 (sid 0): PON, RTC, ADC, XO therm"]
  SPMI --- PM7325["PM7325 (sid 1): SMPS/LDOs, volume key GPIO"]
  SPMI --- PM8350C["PM8350C (sid 2): LDOs, BOB, flash LED, RGB"]
  SPMI --- PM8350B["PM8350B (sid 3): charger, Type-C, fuel gauge (via ADSP), BCL"]
  QUP0 -- "I2C 0x08 (GPIO4/5)" --- PM8008["PM8008 camera PMIC (7 LDOs)"]
  QUP0 -- "I2C 0x34/0x35 (GPIO12/13)" --- AMP["2x Awinic AW882xx speaker amps"]
  QUP0 -- "I2C 0x28 (GPIO16/17)" --- NFC["NXP SN1xx NFC"]
  QUP0 -- "UART (GPIO22/23)" --- DBG["Debug UART (test pads)"]
  QUP0 -- "UART 4-wire (GPIO28-31)" --- BTUART["WCN6750 Bluetooth HCI"]
  QUP1 -- "I2C 0x5A (GPIO36/37)" --- HAP["Awinic haptic driver (LRA)"]
  QUP1 -- "SPI CS0 5 MHz (GPIO52-55)" --- TP["Goodix GT9916 touch (or FocalTech FT3680)"]
  QUP1 -- "SPI CS0 19.2 MHz (GPIO60-63)" --- IR["IR LED (SPI-driven)"]
  CAMSS -- "CCI0 M1 + CSIPHY1" --- CW["Wide: Samsung S5KHM2SD 108 MP + VCM + EEPROM"]
  CAMSS -- "CCI0 M0 + CSIPHY0" --- CF["Front: OmniVision OV16A1Q 16 MP + EEPROM"]
  CAMSS -- "CCI1 M0 + CSIPHY2" --- CM["Macro: OmniVision OV02B10 2 MP + EEPROM"]
  CAMSS -- "CCI1 M1 + CSIPHY3" --- CU["Ultra-wide: Samsung S5K4H7 8 MP + EEPROM"]
  MDSS -- "DSI0 4-lane, DSC, video mode" --- PANEL["6.67 in AMOLED 1080x2400, 120 Hz"]
  LPASS -- "SoundWire" --- WCD["WCD938x codec (mics, headset)"]
  LPASS -- "TDM/MI2S (GPIO97-100)" --- AMP
  WPSS --- WCN["WCN6750 Wi-Fi 6 / BT 5.2 combo"]
  UFS --- FLASH["UFS flash"]
  SoC -- "SPI (TZ-owned)" --- FP["Goodix side fingerprint"]
```

## 2. SoC, memory, storage

| Item | Value | Evidence |
|---|---|---|
| SoC | Qualcomm SM7325 (Snapdragon 778G), codename yupik, sc7280 family | DT root `qcom,yupik-idp` |
| CPU | 4x Cortex-A55 up to 1.8048 GHz (policy0), 3x Cortex-A78 up to 2.4 GHz (policy4), 1x A78 up to 2.4 GHz (policy7) | `live-dump/cpufreq.txt` |
| RAM | 8 GB LPDDR4X (7.04 GiB visible to Linux) | `live-dump/meminfo.txt` |
| Storage | UFS (2 lanes; DT compatible `jedec,ufs-2.0`), 256 GB on this unit (LU0 = 236 GiB user data, LU1-5 boot/persist LUNs) | `/proc/partitions`, `ufshc@1d84000` |
| Remote processors | modem (MPSS), adsp, wpss (Wi-Fi), cdsp | `live-dump/remoteproc.txt` |
| Thermal | 58 thermal zones (tsens, PMIC ADC, modem/ADSP QMI sensors) | `live-dump/thermal.txt` |

## 3. Power tree

The battery (single cell, 5000 mAh) feeds `vph_pwr` (3.7 V nominal). Everything else is a buck (SMPS) or LDO on
one of four SPMI PMICs, plus the PM8008 camera PMIC on I2C and two GPIO-switched load switches. Rails are
requested from the RPMh resource manager (`rsc@18200000`), which also votes for the modem, ADSP and other
subsystems, so a rail can be on although Linux does not use it.

Main rails used by board parts (full list with ranges in `generated/POWER.md`):

| Rail | Voltage | Feeds |
|---|---|---|
| vph_pwr | 3.7 V | all PMIC inputs, BOB |
| vreg_bob (PM8350C BOB) | 3.008-3.960 V | PM8008 inputs, codec mic bias, camera `cam_bob` (3.2 V), LDO groups |
| vreg_s1b_1p856 | 1.84-2.04 V | Wi-Fi XO 1.8 V, BT RFA1, PM8008 L5/L6 input, LDO L1C/L12C input |
| vreg_s7b_0p952 | 0.535-1.12 V | WCN6750 CX/MX, BT AON/DIG/RFA |
| vreg_s8b_bt | 1.256-1.5 V | Wi-Fi 1.3 V RFA, BT RFA2, PM8008 L1/L2 input, ultra-wide DVDD switch input |
| vreg_s1c_bt | 2.18-2.21 V | BT IPA 2.2 V |
| vreg_l2c_1p8 | 1.8 V | touch VDDIO |
| ts_avdd (load switch on GPIO107) | about 3.0 V (fixed, from the board) | touch AVDD |
| vreg_l3c_3p3 | 3.304 V | fingerprint sensor |
| vreg_l12c_1p8 | 1.8 V | display VDDIO |
| vreg_l13c_3p0 | 3.0 V | display VCI (vdd) |
| vreg_l16b_1p232 | 1.232-1.256 V | display DVDD |
| vreg_l6b_1p2 | 1.2 V | DSI controller and CSI PHY 1.2 V |
| vreg_l10c_0p88 | 0.72-1.05 V | USB HS PHY PLL, DSI PHY, CSI PHY 0.9 V |
| vreg_l1c_1p8 / vreg_l2b_3p072 | 1.8 V / 2.7-3.544 V | USB HS PHY 1.8 V / 3.3 V |
| vreg_l17b_1p8 | 1.7-1.9 V | WCD938x buck |
| vreg_l18b_1p8 | 1.8-2.0 V | WCD938x RX/TX + pads, NFC 1.8 V |
| vreg_l9c_cam | 2.7-3.544 V | wide camera autofocus (VCM) |
| vreg_l11c_bt / vreg_l19b_bt | 2.8-3.544 / 1.8-2.0 V | BT ASD / BT IO |
| pm8008i_l1..l7 | see camera table | camera sensors |
| camera_wide_vana_ldo (GPIO106) | 2.8 V | wide camera analog |
| camera_ultra_dvdd_ldo (GPIO108) | 1.2 V | ultra-wide camera digital |

The live state of every rail (on/off, voltage, current requests, per consumer) is the regulator tree at the end of
`generated/POWER.md`.

## 4. Parts, connections and drivers

Driver column: the 6.18 driver that binds (from sysfs), and where its source is in this repository
(`kernel/` = in-tree, `modules/<tree>` = out-of-tree module). "Embedded" means the module is linked into the kernel
Image and loaded in place of the ROM's copy (see `kernel/kernel/module/main.c`).

### Display

| | |
|---|---|
| Panel | 6.67 in AMOLED, 1080x2400, DSC, video mode, 60/120 Hz. Two panel sources: `m20_36_02_0a` (default) and `m20_42_0d_0b` (selected by the bootloader through `msm_drm.dsi_display0=`) |
| Link | DSI0, 4 data lanes, DSI PHY v4.1 (`ae94400`), controller v2.5 (`ae94000`) |
| Pins | GPIO44 panel reset (out, 8 mA in "panel_active"), GPIO80 TE (tearing effect, in) |
| Rails | VDDIO 1.8 V (L12C), VCI 3.0 V (L13C), DVDD 1.232 V (L16B), DSI 1.2 V (L6B), PHY 0.9 V (L10C) |
| Driver | `msm_drm` (Qualcomm SDE/DPU, display-drivers 12.13), embedded: `kernel/kernel/module/redwood_msm_drm.ko`, source `modules/display-12.13` |
| Backlight | AMOLED, brightness by DCS commands (no PWM pin), 0-4095 |

### Touch

| | |
|---|---|
| Chip | Goodix GT9916 (Berlin-D) or FocalTech FT3680, depending on the unit (same connector; the driver that probes wins) |
| Bus | SPI on QUP SE13 (`spi@a94000`), CS0, 5 MHz, mode 0. Pins: GPIO52 MISO, GPIO53 MOSI, GPIO54 SCLK, GPIO55 CS |
| Pins | GPIO81 interrupt (in, pull-up, falling edge), GPIO105 reset (out, active low), GPIO107 AVDD enable (load switch), GPIO68 + GPIO96 panel-ID inputs (`xiaomi,panel-id-gpios`, read by the FTS driver) |
| Rails | AVDD about 3.0 V (GPIO107 switch), VDDIO 1.8 V (L2C) |
| Driver | Goodix: mainline `goodix_berlin_core` + `goodix_berlin_spi` with redwood changes (charger mode command 0xAF, power cycle on resume, top-edge ghost filter); embedded. FocalTech: `focaltech_touch` (`modules/touch-6.18`), embedded |
| Notes | The chip reports ghost contacts on its top row when a charger is plugged in; #110 holds back contacts that start in the top 60 px until they move down 60 px (see `kernel/drivers/input/touchscreen/goodix_berlin_core.c`). |

### Fingerprint (side key)

| | |
|---|---|
| Chip | Goodix capacitive side-mounted sensor |
| Bus | SPI owned by TrustZone (the sensor data never reaches Linux). GPIO48-51 are TZ-reserved |
| Pins | GPIO34 interrupt (in, pull-down), GPIO43 reset (out) |
| Rails | 3.3 V (L3C) |
| Driver | `goodix_fp` (`modules/fingerprint-6.18`), plus `xiaomi-fp` platform glue; the Goodix HAL talks to the TA in TrustZone |

### Cameras

| Slot (cell) | Sensor | Module | CCI bus / master | CSIPHY | MCLK pin | Reset pin | Rails |
|---|---|---|---|---|---|---|---|
| 0 | Samsung S5KHM2SD 108 MP (wide, VCM autofocus) | Sunny | CCI0 / M1 (GPIO71 SDA, GPIO72 SCL) | 1 | GPIO65 (MCLK1) | GPIO21 | VIO 1.8 V (PM8008 L5), VDIG 1.0-1.2 V (PM8008 L1), VANA 2.8 V (GPIO106 switch), VAF 2.8 V (L9C) |
| 1 | OmniVision OV16A1Q 16 MP (front) | AAC | CCI0 / M0 (GPIO69 SDA, GPIO70 SCL) | 0 | GPIO64 (MCLK0) | GPIO20 | VIO 1.8 V (PM8008 L5), VDIG 1.2 V (PM8008 L2), VANA 2.7-3.0 V (PM8008 L3) |
| 2 | OmniVision OV02B10 2 MP (macro) | AAC | CCI1 / M0 (GPIO73 SDA, GPIO74 SCL) | 2 | GPIO66 (MCLK2) | GPIO77 | VDIG 1.8 V (PM8008 L6), VANA 2.7-3.0 V (PM8008 L7) |
| 3 | Samsung S5K4H7 8 MP (ultra-wide) | Sunny | CCI1 / M1 (GPIO75 SDA, GPIO76 SCL) | 3 | GPIO67 (MCLK3) | GPIO78 | VIO 1.8 V (PM8008 L5), VDIG 1.2 V (GPIO108 switch), VANA 2.7-2.9 V (PM8008 L4) |

All sensors also use `cam_bob` 3.2 V and the camera clock domain (`cam_cc_titan_top_gdsc`). Each module has an
EEPROM on the same CCI master (calibration data). Flash/torch: PM8350C flash LED (`leds-qti-flash`, hardware strobe
on PM8350C GPIO2). Driver: Qualcomm camera-kernel (`modules/camera-6.18`), embedded `redwood_camera.ko`; PM8008
regulators: `qcom-pm8008-regulator` (in-tree). PM8008 itself: I2C 0x08 on `i2c@984000`, interrupt GPIO25,
reset = PM8350C GPIO4 (active low), enable = PM8350C GPIO3.

### Audio

| | |
|---|---|
| Codec | Qualcomm WCD938x on SoundWire (headset, microphones, earpiece path) + Bolero digital macros in LPASS |
| Speaker amps | 2x Awinic AW882xx (stereo), I2C `i2c@98c000` at 0x34 and 0x35 (GPIO12 SDA, GPIO13 SCL). IRQ: GPIO45 (0x34), GPIO102 (0x35), pull-up |
| Amp audio data | Primary TDM/MI2S: GPIO97 SCK, GPIO98 DATA0, GPIO99 DATA1, GPIO100 WS (8 mA) |
| Other pins | GPIO83 codec reset/enable (`msm_cdc_pinctrl@83`, output-high 16 mA when active); LPI pins 0-14 for SoundWire and DMIC (owned by the ADSP, see `generated/PINOUT.md`) |
| Rails | WCD938x buck 1.8 V (L17B), RX/TX + pads 1.8 V (L18B), mic bias from BOB |
| Driver | audio-kernel port (`modules/audio-6.18`): `platform_dlkm`, `q6_dlkm`, `bolero_cdc`, `wcd938x`, `aw882xx`, machine driver `lahaina-yupikidp-snd-card`; ADSP firmware does the mixing |

### Haptics

| | |
|---|---|
| Chip | Awinic AW8692x high-voltage LRA driver (`awinic,haptic_hv`) |
| Bus | I2C `i2c@a84000` at 0x5A (GPIO36 SDA, GPIO37 SCL, 400 kHz) |
| Pins | GPIO18 interrupt (in, pull-up), GPIO35 reset (out, high = run) |
| Driver | `haptic_hv` (`kernel/drivers/input/misc/awinic-hv`, from Awinic) |

### NFC

| | |
|---|---|
| Chip | NXP SN1xx (`qcom,sn-nci`) with eSE |
| Bus | I2C `i2c@990000` at 0x28 (GPIO16 SDA, GPIO17 SCL). The eSE SPI is TZ-owned (GPIO56-59 reserved) |
| Pins | GPIO41 interrupt `qcom,sn-irq` (in, pull-down), GPIO38 enable `qcom,sn-ven` (out), GPIO40 firmware-download `qcom,sn-firm` (out), GPIO39 clock request `qcom,sn-clkreq` (in) |
| Rails | 1.8 V (L18B); antenna power from the NFC chip itself (VBAT) |
| Driver | `qcom,sn-nci` NFC I2C driver (in-tree port) |

### IR blaster

| | |
|---|---|
| Chip | IR LED driven by SPI bit patterns |
| Bus | SPI `spi@a9c000` (QUP SE15), CS0, 19.2 MHz (GPIO60 MISO, GPIO61 MOSI = LED data, GPIO62 SCLK, GPIO63 CS) |
| Driver | `ir-spi` (`ir-spi-led`) |

### Wi-Fi and Bluetooth

| | |
|---|---|
| Chip | Qualcomm WCN6750 (Wi-Fi 6 2x2 + BT 5.2), the Wi-Fi MAC runs on the WPSS remote processor |
| Wi-Fi link | AHB/shared memory with WPSS (`wifi@17a10040`), firmware via remoteproc `wpss` |
| BT link | UART 4-wire on QUP SE7 (`serial@99c000`): GPIO28 CTS, GPIO29 RTS, GPIO30 TX, GPIO31 RX |
| Pins | GPIO84 WLAN reset/enable, GPIO85 BT reset/enable (out, default low), GPIO86 BT SW_CTRL (in) |
| Rails | 0.952 V CX/MX (S7B), 1.3 V RFA (S8B), 1.8 V XO/RFA1 (S1B), 2.2 V IPA (S1C), BT IO 1.8 V (L19B), BT ASD (L11C) |
| Driver | Wi-Fi: mainline `ath11k` + `ath11k_ahb` with redwood fixes (PNO, wake race, live-firmware stop); BT: `btpower` (`modules/bt-6.18`, embedded) + `hci_uart`/`btqca` |

### Modem, mobile data, GNSS

| | |
|---|---|
| Modem | Integrated X53 5G modem on MPSS (remoteproc `modem`), QMI over QRTR/GLINK |
| Data path | IPA hardware offload (`ipa-qti`, embedded `redwood_ipam.ko`, `modules/data-6.18`) + rmnet (`rmnet_ipa3`, `datarmnet`, `rmnet_shs`, `rmnet_offload`) |
| SIM | 2 nano-SIM slots, handled by the modem (no Linux pins) |
| GNSS | inside the modem; Linux only carries QMI location messages |

### Charging, battery, USB

| | |
|---|---|
| Charger | PM8350B charger + external charge pump (TI BQ2597x class on stock), controlled by the ADSP charger firmware; Linux talks to it over PMIC GLINK (`qcom_pmic_glink`, `qcom_battmgr`) |
| Fast charge | 67 W Xiaomi PPS (Mi Turbo Charge): the adapter is authenticated by `batterysecret` (userspace); the redwood `qcom_battmgr` (`kernel/drivers/power/supply/qcom_battmgr.c`, embedded in the Image) implements the Xiaomi ABI and a supervisor with limits (battery 42/45 C, connector 50 C, 12 V, 6.2 A, 69 W, 3600 s) |
| Battery | 5000 mAh single cell, fuel gauge read through the ADSP |
| USB | Type-C (CC handled by PM8350B), USB 2.0 HS only: DWC3 (`a600000.usb`, `dwc3-qcom`) + Synopsys 7 nm femto PHY (`88e3000`), PHY rails 0.88/1.8/3.07 V |
| BCL | battery current limiting (`bcl_pmic5`, `kernel/drivers/thermal/qcom/redwood-bcl`) |

### Buttons, LEDs, misc

| | |
|---|---|
| Power key | PMK8350 PON (`pm8941-pwrkey`) |
| Volume up | PM7325 GPIO6 (in, pull-up 30 uA, active low, `gpio-keys`) |
| Volume down | PMK8350 PON RESIN |
| Notification/flash LED | PM8350C flash LED module (torch/flash only; no RGB notification LED) |
| RTC | PMK8350 RTC (`rtc-pm8xxx`) |
| Debug UART | QUP SE5 (`serial@994000`), GPIO22 TX, GPIO23 RX, 1.8 V, 115200 8N1 (board test pads) |
| Sensors | accelerometer, gyro, magnetometer, light/proximity (stk3a5x), etc. sit on the sensor island (SSC) I2C/I3C lines (eGPIO 144-174), driven by ADSP firmware; Linux only sees them through FastRPC/QMI (`frpc-adsprpc`) |

### Storage

| | |
|---|---|
| UFS | `ufshc@1d84000` (`ufshcd-qcom`) + QMP UFS PHY (`1d87000`), 2 lanes per direction. Reset pad = UFS_RESET (pin 175, active low) |
| PHY rails | vdda-phy / vdda-pll (see live tree) |

## 5. Pins that are not used by Linux

`generated/PINOUT.md` lists 68 SoC GPIOs with no device-tree user and no pinmux owner ("free"). Some of them are
still wired on the PCB (for example to test pads, parts that are only fitted on other variants, or signals the
bootloader uses before Linux runs), so "free" means only that Linux leaves them alone. Do not drive them as
outputs without checking the board.

Pins Linux must never touch:

| Pins | Owner | Why |
|---|---|---|
| GPIO32-33, 48-51, 56-59 | TrustZone (`gpio-reserved-ranges`) | secure peripherals (fingerprint SPI, NFC eSE SPI, ...). Accessing their registers from Linux causes a security violation and a reset |
| GPIO144-174 | low-power island (eGPIO) | sensor hub (SSC) and audio island buses, switched by the ADSP |
| LPI 0-14 | ADSP | SoundWire and DMIC lines |

## 6. What the 6.18 port changed in how the hardware is driven

| Area | Stock 5.4 (Vajra / Xiaomi) | 6.18 port |
|---|---|---|
| Wi-Fi | qcacld-3.0 + cnss2 | mainline ath11k (WCN6750 AHB) + redwood fixes |
| Touch (Goodix) | Xiaomi goodix_core.ko | mainline goodix_berlin + redwood charger mode, power cycle, ghost filter |
| GPU | kgsl 5.4 | KGSL from graphics-kernel 16.0, embedded |
| Display | SDE 5.4 techpack | display-drivers 12.13 ported to 6.18, embedded |
| Charger | Xiaomi qti_battery_charger | `qcom_battmgr` with Xiaomi ABI + fast-charge supervisor |
| Camera, audio, video, IPA, FastRPC | 5.4 techpacks | 6.12/6.18 Qualcomm techpacks ported to 6.18 (see `modules/SOURCES.txt`) |
