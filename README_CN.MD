<div align="center" markdown="1">
  <img src=".github/LilyGo_logo.png" alt="LilyGo logo" width="100"/>
</div>

<h1 align="center">T-BatV2</h1>

## **[English](README.MD) | 中文**

## 概述

- T-BatV2 是一个带两节21700电池仓,带USB PD,带BMS,太阳能MPPT自动追踪,BOOST 5V升压输出,5A充电,带电量计的多功能电源管理芯片,本仓库提供T-BatV2的简易使用示例和相关硬件说明

## 1️⃣ 示例预览

```text
examples
└─AXP517Power                         # AXP517 充电、ADC、MPPT 和中断测试
  └─AXP517Power.ino
```

## 2️⃣ 快速开始

随附构建配置以 ESP32-S3 为主控，示例接线如下请按连接 T-BatV2 的实际主控接线修改：

| 功能            | GPIO |
| --------------- | ---- |
| AXP517 SDA      | 40   |
| AXP517 SCL      | 41   |
| AXP517 PMIC IRQ | 42   |

如果硬件版本使用了其他引脚，请修改
`examples/AXP517Power/AXP517Power.ino` 开头的
`TBATV2_PMIC_SDA`、`TBATV2_PMIC_SCL` 和 `TBATV2_PMIC_IRQ`，也可以通过
PlatformIO 的 build flags 覆盖`PMIC_IRQ` 为低电平有效，必须连接到 AXP517
的中断输出

程序启动时会完成以下配置：

1. 首次配置 PMIC 时，将输入 VINDPM 设置为 `4700 mV`这是输入电压调节
   阈值：VBUS 降到此值时，AXP517 会减小负载和充电电流；它不会将外部
   输入电压钳位到 4.7 V,如果不设定此值,可能USB-C适配器断开之后充电指示灯仍然会亮,VBUS ADC数值仍然会有电压
2. 将单节锂电池充电电压设置为 `4200 mV`
3. 将快充电流设置为 `1024 mA`
4. 打开 MPPT 软件使能
5. 打开电池电压/电流、VBUS 电压/电流、VSYS 电压和芯片温度 ADC 通道
6. 打开 PWRON 短按、长按、边沿中断，以及 VBUS、电池和充电器状态/故障中断

#### PlatformIO

1. 安装 [Visual Studio Code](https://code.visualstudio.com/) 和 [Python](https://www.python.org/)
2. 在 Visual Studio Code 扩展中安装 `PlatformIO IDE`
3. 扩展安装完成后重启 Visual Studio Code
4. 选择 `File` -> `Open Folder`，打开 `T-BatV2` 目录
5. 默认环境使用兼容 ESP32-S3 DevKitC-1 的目标：

```ini
board = esp32-s3-devkitc-1
```

6. 点击状态栏中的对勾进行编译
7. 使用 USB 连接开发板，然后点击上传箭头
8. 打开串口监视器，波特率设置为 `115200`

命令行编译：

```bash
pio run -e t_batv2
```

#### Arduino IDE

1. 安装 [Arduino IDE](https://www.arduino.cc/en/software)
2. 安装 ESP32 Arduino 开发板包
3. 打开 `examples/AXP517Power/AXP517Power.ino`
4. 在开发板选项中选择与目标硬件匹配的 ESP32-S3 型号
5. Flash/PSRAM 设置按开发板实际型号选择默认 `Serial` 使用 UART0；若通过
   主控原生 USB 查看日志，请启用 `USB CDC On Boot`（PlatformIO 可在
   `build_flags` 中添加 `-DARDUINO_USB_CDC_ON_BOOT=1`）
6. 连接开发板并点击 Upload

启动后预期输出：

```text
=== T-BatV2 AXP517 power example ===
AXP517 I2C probe: OK
Input voltage limit: 4700 mV
MPPT: enabled
Charge voltage: 4200 mV
Charge current: 1024 mA
Waiting for PWRON button and PMIC events...
```

串口每两秒输出一次 AXP517 状态和 ADC 数据按下 T-BatV2 电源键时会输出
`[IRQ] PWRON short press` 或 `[IRQ] PWRON long press` 等消息

## 3️⃣ 注意事项

1. AXP517 的 I2C 地址为 `0x34`
2. 本示例的充电参数适用于满电电压为 4.2 V 的锂电池
3. 将输入 VINDPM 设置为 `4700 mV`这是输入电压调节
   阈值：VBUS 降到此值时，AXP517 会减小负载和充电电流；它不会将外部
   输入电压钳位到 4.7 V,如果不设定此值,可能USB-C适配器断开之后充电指示灯仍然会亮,VBUS ADC数值仍然会有电压
4. AXP517 ADC 电压单位为 mV，电流单位为 mA，芯片温度单位为摄氏度
5. 示例默认关闭电池 TS 保护，避免悬空 TS 引脚阻止充电如果接入并正确配置
   了 NTC，请在 `configurePmic()` 中重新打开 TS 保护
6. 如果 I2C 探测失败，请检查供电、三个 PMIC 引脚和 I2C 上拉电阻

### 示例使用的寄存器

| 地址           | 名称          | 用途                             |
| -------------- | ------------- | -------------------------------- |
| `0x00`–`0x01`  | BMU 状态      | VBUS、电池、VINDPM 和充电状态    |
| `0x16`         | 输入电压限制  | VINDPM 阈值                      |
| `0x19`         | 模块使能 1    | Buck 和充电器使能                |
| `0x22`         | MPPT 配置     | MPPT 软件使能/状态               |
| `0x62`, `0x64` | 充电器配置    | 快充电流和充电电压               |
| `0x40`–`0x4B`  | 中断使能/状态 | 按键和 PMIC 事件                 |
| `0x90`–`0x9D`  | ADC           | 电池、VBUS、VSYS、电流和芯片温度 |

- 更多的寄存器信息请查看[手册](./datasheet/AXP517_Datasheet_V1.0_en.pdf)

## `4` 接口说明

| 丝印名称    | 接口类型     | 功能                 |
| ----------- | ------------ | -------------------- |
| SOL IN      | 螺栓座子     | 太阳能面板电压输入端 |
| SOL IN      | PH 2.0mm座子 | 太阳能面板电压输入端 |
| VMID        | 螺栓座子     | 升压输出接口         |
| VSYS        | 螺栓座子     | 系统路径电压         |
| BAT         | 螺栓座子     | 外部电池接口,无BMS   |
| 21700电池仓 | 电池座       | 21700 电池座,带BMS   |
| 通讯接口    | SH1.0mm 6Pin | 通讯接口             |
| 通讯接口    | 2.54mm 6Pin  | 通讯接口             |

* 21700 电池座是并联接入在AXP517中,可以单节电池或者双节电池接入使用,使用双节电池时建议使用同品牌,同型号电池
* 两节电池座接口各自带各自的BMS管理芯片,均有过充过放保护
* **BAT 螺栓座子** 不带BMS管理芯片,当使用外部电池接入在 **BAT 螺栓座子** 时,请将21700电池座电池取下,或者使用和外界电池相同品牌型号的电池

### DIP Switch

| 丝印名称 | ON                           |
| -------- | ---------------------------- |
| MPPT     | ON开启MPPT 或者 OFF GPIO功能 |
| SOL/USB  | USBC/太阳能二选一输入        |

* 太阳能输入与USB只能二选一输入
* 启用MPPT功能必须将DIP Switch波动到MPPT放下,软件上MPPT使能才能开启MPPT太阳能自动追踪功能
* 当MPPT功能开启时,GPIO功能不可用
