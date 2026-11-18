# PDM示例

源码路径：example/multimedia/audio/4pdm

## 支持的平台
<!-- 支持哪些板子和芯片平台 -->
* sf32lb56-lcd_a128r12n1

## 概述
<!-- 例程简介 -->
本例程演示4mic或2mic PDM录音，支持 raw 原始数据与安凯 3A 算法两种模式：
+ 通过PDM录音，raw 模式输出 mic 原始数据，2 声道时每颗 mic 单独存一个 wav 文件。
+ anyka 模式运行安凯算法，输出单声道处理结果。
+ 读取录音数据并播放。


## 例程的使用

### 硬件需求
运行该例程前，需要准备：
+ 一块本例程支持的开发板（[支持的平台](quick_start)）。
+ PDM
+ 喇叭。

### menuconfig配置

1. 使能PDM（这里双麦使用PDM1, 四麦使用PDM1和PDM2）

2. 使能AUDIO CODEC 和 AUDIO PROC

3. 使能AUDIO

4. 使能AUDIO MANAGER


```{tip}
配置3、4是为了播放录音文件，本例程中，录音播放使用Audio manager接口。
```  

### 硬件连接\PIN CONFIG
看下PDM用的哪个口，如果board中bsp_pinmux.c没配置，需要配置下pin function为PDM
* 更详细的引脚定义请参考
[sf32lb52-nano](https://wiki.sifli.com/board/sf32lb52x/SF32LB52-DevKit-Nano.html)
[sf32lb52-lcd](https://wiki.sifli.com/board/sf32lb52x/SF32LB52-DevKit-LCD.html)
[sf32lb56-lcd](https://wiki.sifli.com/board/sf32lb56x/SF32LB56-DevKit-LCD.html)
[sf32lb58-lcd](https://wiki.sifli.com/board/sf32lb58x/SF32LB58-DevKit-LCD.html)

以`f32lb56-lcd_a128r12n1`为例，管脚配置如下：
```C
    /* PIN CONFIG */
    HAL_PIN_Set(PAD_PA69, PDM1_CLK, PIN_NOPULL, 1);
    HAL_PIN_Set(PAD_PA64, PDM1_DATA, PIN_PULLDOWN, 1);
    HAL_PIN_Set(PAD_PA73, PDM2_CLK, PIN_NOPULL, 1);
    HAL_PIN_Set(PAD_PA71, PDM2_DATA, PIN_PULLDOWN, 1);
````

### 编译和烧录
切换到例程project目录，运行scons命令执行编译：
```c
> scons --board=sf32lb56-lcd_a128r12n1 -j32
```
切换到例程`project/build_xx`目录，运行`uart_download.bat`，按提示选择端口即可进行下载：
```c
$ ./uart_download.bat

     Uart Download

please input the serial port num:5
```
关于编译、下载的详细步骤，请参考[快速上手](quick_start)的相关介绍。

## 例程的预期结果

本例程通过 FINSH 命令操作录音和播放。raw 模式不经过任何算法，输出 mic 原始数据，适合 MIC 单体测试；anyka 模式会运行 3A 算法，输出单声道。

1. 开始录音：`pdm open <PDM接口> <通道数> <raw|anyka> [ssl] [增益]`

| 命令 | 说明 | 输出文件 |
|------|------|----------|
| `pdm open pdm1 1 raw` | PDM1 单声道（只取左通道），不经过算法 | `/pdm_dump.wav` |
| `pdm open pdm1 2 raw` | PDM1 双声道（两颗 mic），不经过算法 | `/pdm1_1.wav`、`/pdm1_2.wav` |
| `pdm open pdm2 1 raw` | PDM2 单声道（只取左通道），不经过算法 | `/pdm_dump.wav` |
| `pdm open pdm2 2 raw` | PDM2 双声道（两颗 mic），不经过算法 | `/pdm2_1.wav`、`/pdm2_2.wav` |
| `pdm open pdm1 1 anyka` | PDM1 单声道 + 安凯算法，输出单声道 | `/pdm_dump.wav`、`/anyka_output.wav` |
| `pdm open pdm1 2 anyka` | PDM1 双声道 + 安凯算法，输出单声道 | `/pdm_dump.wav`、`/anyka_output.wav` |
| `pdm open pdm1 2 anyka ssl 48` | 双声道 + 声源定位(ssl)，麦增益 48（最大 90） | `/pdm_dump.wav`、`/anyka_output.wav` |
| `pdm open pdm2 1 anyka` / `pdm open pdm2 2 anyka` | PDM2 单/双声道 + 安凯算法 | `/pdm_dump.wav`、`/anyka_output.wav` |
| `pdm open pdm12 4 anyka` | PDM1/PDM2 各双声道，安凯处理 4mic | `/pdm_dump.wav`、`/anyka_output.wav` |
| `pdm open pdm12 4 anyka ssl 48` | 同上，带声源定位，麦增益 48 | `/pdm_dump.wav`、`/anyka_output.wav` |

> ⚠️ `pdm open pdm12 4 raw` 目前不可用：raw 模式不会分配 `mixed_4_channel`，4 通道回调写空指针会触发 hard fault（MemManage DACCVIOL）。需要 4 颗数据时请改用两次 2 声道录音，见下文“MIC 单体测试”。

2. 结束录音：`pdm close`  
录音数据在 `pdm close` 时才写入文件系统。

3. 播放录音：`pdm play [文件]`  
不带参数时默认播放 `/anyka_output.wav`（需先完成过一次 anyka 模式录音）；带参数时播放指定文件，例如：

```text
pdm play /pdm1_1.wav
pdm play /pdm_dump.wav
```

播放使用 mp3ctrl 解码，支持 wav、mp3 等常见格式；文件需位于根目录且已存在。

## MIC 单体测试

目的：不运行任何算法、不接喇叭，直接判断每一颗 mic 是否正常（灵敏度、底噪、是否虚焊/断路/短路）。

### 覆盖 4 颗 mic 的录音方式

| 命令 | 覆盖的 mic | 输出文件 |
|------|-----------|----------|
| `pdm open pdm1 2 raw` | PDM1 上的两颗 | `/pdm1_1.wav`、`/pdm1_2.wav` |
| `pdm open pdm2 2 raw` | PDM2 上的两颗 | `/pdm2_1.wav`、`/pdm2_2.wav` |

操作流程：

```text
pdm open pdm1 2 raw
（保持 5~10 秒）pdm close      -> 得到 pdm1_1.wav / pdm1_2.wav
pdm open pdm2 2 raw
（保持 5~10 秒）pdm close      -> 得到 pdm2_1.wav / pdm2_2.wav
```

每个文件就是一颗 mic 的 16kHz / 16bit / 单声道数据，可直接用 Audacity 等工具打开。

### 单颗 mic 的单独入口

`pdm open pdm1 1 raw` 和 `pdm open pdm2 1 raw` 只录**左通道**（每条 PDM 数据线只取左时隙）。右通道无法单独选中，只能录 2 声道后看第二个文件。

### 测试步骤

1. 安静环境，固定一个声源（喇叭播放 1kHz 正弦或粉噪），与各 mic 的距离保持一致；
2. 保持默认增益（56，即 28dB），测试过程中不要修改，否则通道间无法横向比较；
3. 按上面的流程录 5~10 秒，`pdm close` 后把文件拷出；
4. 确认通道与物理位置：录音过程中逐颗轻刮或贴近说话，看哪个文件在该时间段幅度明显变化。

### 判据

| 现象 | 结论 |
|------|------|
| 某通道 RMS 明显低于其它通道（>20dB）或接近 0 | 该 mic 未工作（虚焊、断路、供电异常） |
| 安静时底噪明显高于其它通道 | mic 本体或外围电路异常 |
| 波形持续贴 ±32767 | 增益过大或 mic 短路 |
| 同一声源下两通道互相关为负 | 该 mic 极性接反 |
| 四个通道波形正常且幅度接近 | mic 全部正常 |

### 注意事项

- 每个声道最多约 49 秒（`data_raw` 3MB 一分为二），超出后新数据被丢弃；
- 数据在 `pdm close` 时才写盘，重新 `pdm open` 会覆盖同名文件，测试前先拷出；
- raw 模式不做 AGC/NS，数据反映 mic 真实状态；
- 可用 `pdm play /pdm1_1.wav` 直接试听单颗 mic 的录音；
- 1 声道单文件路径的 wav 头里 `data` 长度比实际多 44 字节，解析时以实际文件长度为准；2 声道拆分出的 `pdmX_1/2.wav` 文件头是准确的。

## 异常诊断

## 参考文档

## 更新记录
|版本 |日期   |发布说明 |
|:---|:---|:---|
|0.0.1 |04/2026 |初始版本 |
|0.0.2 |11/2026 |2 声道 raw 录音自动拆分两个 wav；补充 MIC 单体测试说明；标注 `pdm12 4 raw` 已知问题 |
| | | |
| | | |
