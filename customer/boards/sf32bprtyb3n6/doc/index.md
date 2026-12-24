# SF32BPRTYB3N6

The `sf32bprtyb3n6_hcpu` target uses the `sf32bprt-lcd_base` BSP for a
57G LCD N16R16 mainboard fitted with an SF32BPRTYB3N6 (QFN80) in place of
the original SoC. Connect the CO5300 QSPI LCD (390 × 450) and FT6146 touch
controller using the SF32LB58 adapter ribbon.

## Memory

- MPI1 provides 4 MiB of in-package OPI PSRAM.
- MPI2 provides 1 MiB of in-package NOR flash. The HCPU application
  partition starts at `0x12020000` and holds 500 KiB.
- MPI3 is disabled in the default `board.conf`. For boards fitted with the
  optional PY25Q128HA, `board_n16.conf` enables 16 MiB of external NOR at
  `0x14000000` through `0x14FFFFFF`.

Both configurations boot from MPI2 and use the same partition table.
The BSP assigns no partitions to the external NOR and does not format it.

### Optional PY25Q128HA wiring

MPI3 uses PA12 for CS, PA16 for CLK and PA15, PA13, PA14 and PA17 for
D0, D1, D2 and D3, respectively. The expected JEDEC ID bytes are `85 20 18`.
In RT-Thread, `rt_flash_read_id(0x14000000)` should return `0x182085`.

## SF32LB58 adapter wiring

| Signal | Pin |
|---|---|
| QSPI D0, D1, D2, D3 | PA39, PA38, PA37, PA32 |
| CLK, CS, TE | PA33, PA31, PA30 |
| Backlight PWM, STANDBY | PA45, PA53 |
| LCD_RST, TP_RST | AW9523 P1_7, P1_6 |
| Touch IRQ | PA20 |
| I2C1 SCL, SDA (FT6146 and AW9523) | PA22, PA23 |

## Build and flash

From the SDK root in PowerShell, select one project below. Replace `COMx`
with the UART1 port (TX on PA19, RX on PA18). Close the terminal before reflashing.
Use exactly one `scons` command for the fitted hardware. Both configurations
use `build_sf32bprtyb3n6_hcpu`, so rebuild before flashing whenever you switch.

```powershell
. .\export.ps1
$project = 'example/get-started/hello_world/no-os/project'
# $project = 'example/rt_driver/project'  # Uncomment for display and touch
Push-Location $project
# No external NOR (default)
scons --board=sf32bprtyb3n6_hcpu -j8
# With PY25Q128HA, replace the preceding command with this one
# scons --board=sf32bprtyb3n6_hcpu --bconf=board_n16.conf -j8
sdk.py flash -d build_sf32bprtyb3n6_hcpu -p COMx
Pop-Location
python -m serial.tools.miniterm COMx 1000000
```

With the terminal open at 1,000,000 baud (8N1), reset the board.

- **No-OS Hello World** prints `Hello world!` once on UART1.
- **`rt_driver`** disables CO5300 VSYNC for this board. Check that the display
  cycles through color bars, a gray gradient, red, green, blue, white and black,
  each for about three seconds. Tap the screen and check UART1 for `Touch down`
  and `Touch up` coordinates.
