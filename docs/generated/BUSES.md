# Buses and the devices on them (generated)

Serial engines (QUP: I2C/SPI/UART), CCI camera I2C, SPMI PMICs, SLIMbus/SoundWire. Pins come from the
engine's default pinctrl state. Addresses are 7-bit I2C addresses or SPI chip selects.

## i2c@984000 (qcom,geni-i2c)

- Pins: GPIO4, GPIO5

| Addr/CS | Device | Compatible | Status | Max SPI Hz |
|---|---|---|---|---|
| 0x8 | pmic@8 | qcom,pm8008 | okay | - |

## i2c@98c000 (qcom,geni-i2c)

- Pins: GPIO12, GPIO13

| Addr/CS | Device | Compatible | Status | Max SPI Hz |
|---|---|---|---|---|
| 0x35 | aw882xx_smartpa@35 | awinic,aw882xx_smartpa | ok | - |
| 0x34 | aw882xx_smartpa@34 | awinic,aw882xx_smartpa | ok | - |

## i2c@990000 (qcom,geni-i2c)

- Pins: GPIO16, GPIO17

| Addr/CS | Device | Compatible | Status | Max SPI Hz |
|---|---|---|---|---|
| 0x28 | nq@28 | qcom,sn-nci | okay | - |

## serial@994000 (qcom,geni-debug-uart)

- Pins: GPIO22, GPIO23

## serial@99c000 (qcom,geni-uart)

- Pins: GPIO28, GPIO29, GPIO30, GPIO31

## i2c@a84000 (qcom,geni-i2c)

- Pins: GPIO36, GPIO37; bus clock 400000 Hz

| Addr/CS | Device | Compatible | Status | Max SPI Hz |
|---|---|---|---|---|
| 0x5a | haptic_hv@5a | awinic,haptic_hv | okay | - |

## spi@a94000 (qcom,geni-spi)

- Pins: GPIO52, GPIO53, GPIO54, GPIO55

| Addr/CS | Device | Compatible | Status | Max SPI Hz |
|---|---|---|---|---|
| 0x0 | touchscreen@0 | goodix,gt9916, focaltech,3680-spi | okay | 5000000 |

## spi@a9c000 (qcom,geni-spi)

- Pins: GPIO60, GPIO61, GPIO62, GPIO63

| Addr/CS | Device | Compatible | Status | Max SPI Hz |
|---|---|---|---|---|
| 0x0 | ir-spi@0 | ir-spi-led | okay | 19200000 |

