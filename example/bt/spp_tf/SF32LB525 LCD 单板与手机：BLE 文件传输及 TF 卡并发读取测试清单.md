# SF32LB525 LCD 单板与手机：BLE 文件传输及 TF 卡并发读取测试清单

**适用范围：** 一块 SF32LB525 LCD N16R8、手机 nRF Connect、板载 TF 卡。工程 `example/bt/spp_tf`，无需黄山派。记录日期：2026-12-17。

## 硬件接口与 IO 对照

目标板：`sf32lb52-lcd_n16r8_hcpu`。下表均为 MCU 管脚名，方向以 MCU 为准，不是排针序号。板载 TF 卡槽已接线，无需外接 SPI 模块。

| 用途 | MCU IO | 复用功能 | 方向及对端 |
| --- | --- | --- | --- |
| TF 发送 | PA24 | SPI1\_DIO（MOSI） | 输出 → 卡 CMD / DI |
| TF 接收 | PA25 | SPI1\_DI（MISO） | 输入 ← 卡 DAT0 / DO |
| TF 时钟 | PA28 | SPI1\_CLK | 输出 → 卡 CLK |
| TF 片选 | PA29 | SPI1\_CS | 输出 → 卡 DAT3 / CS，低有效 |
| 控制台收命令 | PA18 | USART1\_RXD | 输入 ← USB 转串口 TX |
| 控制台发日志 | PA19 | USART1\_TXD | 输出 → USB 转串口 RX |

**TF 卡：** 走 SPI1，收发均配置 DMA，不使用 SDIO。驱动 `SPI MSD`，总线 `spi1`，块设备 `sd0`，通过 DFS / Elm FatFs 挂载在 `/`。插卡检测脚配置为 `-1`，未配置独立检测 GPIO。

**调试：** 电脑通过板载 USB 转串口连接 `uart1`，本次为 COM13、1000000 波特。串口只用于控制和日志，不承载手机文件数据。

**手机：** 使用芯片内置 BLE 无线接口，无需外接蓝牙模块或另占 UART 引脚。LCD 作 Peripheral / GATT Server，手机作 Central / GATT Client。板到手机用 Notify，手机到板用 Write Without Response；完整 UUID 见第 1 节。

**核对依据：** `customer/boards/sf32lb52-lcd_base/bsp_pinmux.c` 第 160–161、183–186 行；本工程 LCD 构建目录的 `rtconfig.h`；`src/ble_test.c`、`src/btsd.inc`。

**常用操作：** 手机订阅后，在 LCD 串口执行 `lefile seq /send.txt 60`，持续 60 秒重新读取文件并带序号发送。用 `lefile status` 查看进度，`lefile stop` 提前结束。需要逐字节保留原文时，把 `seq` 换成 `loop`。

## 1. 上电与手机连接

- [ ] 断电插入 FAT32 测试卡，根目录放入非空 `send.txt`。示例为 `IAMSIFLI007`，11 字节，不含 BOM 和换行。需要反向接收时另建 `receive.txt`，程序只追加、不清空。并发测试另留至少 8 MiB 空间。
- [ ] LCD 运行含 `lefile` 指令的固件。串口参考 COM13，波特率 1000000。执行 `btsd info` 确认 `TF=1`，再执行 `ls /`、`cat /send.txt` 核对文件名和原文。卡在板上时使用 `/send.txt`，不使用电脑盘符。
- [ ] LCD 输入 `lecard adv`。手机扫描并连接 `BTSDLE`，展开服务 `44534654-5d20-56bd-8448-95a215387101`，在特征 `44534654-5d20-56bd-8448-95a215387102` 右侧点三个向下箭头开启 Notify。已订阅则不用重新广播。
- [ ] LCD 输入 `lecard info`，确认 `ready=1 central=0`、`busy=0,0`，记录 `mtu` 和 `disc`。手机保持前台并打开通知日志。下文命令除特别注明外都在 LCD 串口执行。

## 2. 三种发送模式

每次只启动一种文件任务。上一项 `active=0` 后再开始下一项。`lefile interval 100` 设置每轮后的等待时间为 100 ms，需在空闲时设置；允许 20～10000 ms。循环参数是秒，范围 1～86400。实际轮数还受文件读写和蓝牙排队影响。

| 用例 | 命令 | 手机与板端检查 |
| --- | --- | --- |
| □ A 原文单发 | `lefile send /send.txt` | 手机 Value 应为 `IAMSIFLI007`，或 `49 41 4D 53 49 46 4C 49 30 30 37`。示例在 MTU 23 下为 1 包，板端 `rounds=1 tx=11 packets=1 errors=0`。 |
| □ B 原文循环 | `lefile loop /send.txt 60` | 每轮重新打开、读取并关闭文件。原文相同，Value 可能看似不变，查看通知日志时间和 `rounds` 是否增长。 |
| □ C 带序号循环 | `lefile seq /send.txt 60` | 手机依次显示 `0001:IAMSIFLI007`、`0002:IAMSIFLI007` 等。序号按文件轮次增加，四位循环；不改卡上原文。 |

MTU 23 时每条通知最多携带 20 字节，示例加前缀后为 16 字节。大文件会分包，Value 通常只显示末包。要确认全量接收，需保存手机通知日志并逐包或重组比对，不能只看板端 `TX OK`。小时级复测命令：`lefile seq /send.txt 3600`，不是已完成的实测记录。

## 3. 核心验收：传输期间独立读取 8 MiB

循环读小文件验证的是“从卡读取后发给手机”。要证明蓝牙传输和大文件读取在时间上重叠，再做下面这组测试。

1. LCD 每次上电后先执行 `btsd verify 8`。等待 `errors=0`、`TF OK bytes=16777216`。这是另一个测试文件的 8 MiB 写入加 8 MiB 回读，不会把 `send.txt` 扩大到 8 MiB。
2. 单独执行 `btsd read 8` 记录基线。随后执行 `lefile interval 100`、`lefile seq /send.txt 60`。
3. 手机开始收到递增序号后，趁循环仍在运行，输入 `btsd read 8`。保存 `during_read`、`errors` 和 `TF OK` 三行；每轮结束后可重复读取。
4. 执行 `lefile status` 和 `lecard info`。等待自然结束或用 `lefile stop`，确认 `active=0`。如需单独停止大文件读卡，使用 `btsd stop`。

**通过条件：** 每轮 `during_read BLEtx>0`、`TF OK bytes=8388608`、`errors=0`，手机在读卡期间收到新通知，且无意外断连。`BLEtx=0` 说明未证明并发，需重测。记录 `retries` 和 `max_ticks`；重试不等于丢包。`hz=1000` 时 1 tick 为 1 ms。

## 4. 可选：手机发送，LCD 追加保存

- [ ] 确认 `receive.txt` 已存在，记下原大小。保持 Notify 开启，执行 `lefile recv /receive.txt`，等 `LEFILE READY`。
- [ ] 手机上点 `7102` 特征的向上箭头，选择 Write Without Response，发文本 `Hello` 或十六进制 `48 65 6C 6C 6F`，二选一。
- [ ] 执行 `lefile stop`，等 `active=0`。确认 `rx=5 written=5 drop=0 errors=0`，执行 `cat /receive.txt` 检查末尾新增 `Hello`。文件任务不能同时收发；未停止前不要拔卡。

## 5. 本次实测记录与未验证项

| 项目 | 已有证据 | 判定 |
| --- | --- | --- |
| 生成数据 1 KiB | 手机末包 `3C FE C0 85` 一致 | 末包到达，不代表全量校验 |
| 生成数据 2 KiB + 读卡 | `BLEtx=2048`，8 MiB 读取 5160 ms，1587 KiB/s，最大 5 ms，错误 0；手机末包 `6F 41 23 35 77 4B 0B 4B` 一致 | 并发读卡通过，未逐包核对 |
| 真实文件原文单发 | `IAMSIFLI007`，板端 11 字节、1 包、3 ticks、重试 0、错误 0 | 板端通过，手机原文待确认 |
| 原文循环、序号循环并发读卡、反向追加 | 已有操作指令，尚无完整实测记录 | 待测 |

**异常处理：** 早期 32 KiB 发送曾在 1720 字节后出现 `no buff for sibles write value`，后续重试提交 0 字节。重新建立会话后短包成功，不能据此认定根因已解决。若复现，保存两端日志，停止任务、断开、重新广播并订阅，先单发再逐步增加负载。`TF=0` 时先查卡和文件系统，不要自动格式化。

## 6. 复测记录（每轮复制）

日期 / 执行人：\_\_\_\_\_\_\_\_　固件版本：\_\_\_\_\_\_\_\_　手机型号：\_\_\_\_\_\_\_\_　卡型号：\_\_\_\_\_\_\_\_

用例：\_\_\_\_　时长：\_\_\_\_ s　间隔：\_\_\_\_ ms　MTU：\_\_\_\_　轮次：\_\_\_\_　手机首末序号：\_\_\_\_\_\_\_\_

读卡期间 BLEtx：\_\_\_\_ B　读卡量：\_\_\_\_ MiB　最大耗时：\_\_\_\_ ticks　错误：\_\_\_\_　断连增量：\_\_\_\_

结论：□ 通过　□ 失败　□ 需重测　　日志位置与备注：\_\_\_\_\_\_\_\_\_\_\_\_\_\_\_\_

另见：[双开发板 BLE / SPP 并发读卡复测清单](https://www.workbuddy.cn/space/d/G9Un5X7DMZGVp1PezLaOD0)。
