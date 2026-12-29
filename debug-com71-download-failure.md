# Debug Session: com71-download-failure
- **Status**: [OPEN]
- **progress_status**: collecting
- **Issue**: Download failure on COM71; exact sftool failure output not yet provided.
- **Evidence Source**: sftool read-only probe and Windows serial-device enumeration
- **Evidence Directory**: C:\Users\YBL\AppData\Local\Temp\trae-debug\sifli-sdk\com71-download-failure
- **Log File**: C:\Users\YBL\AppData\Local\Temp\trae-debug\sifli-sdk\com71-download-failure\trae-debug-log-com71-download-failure.ndjson

## Reproduction Steps
1. Verify COM71 enumeration and whether another process owns it.
2. Attempt a read-only flash probe through the same sftool/chip/port parameters.

## Hypotheses & Verification
| ID | Hypothesis | Likelihood | Evidence |
|----|------------|------------|----------|
| A | COM71 is missing, disabled, or owned by another app | Medium | COM71 enumerates as CH343, status OK; short open succeeds; no sftool process seen |
| B | Chip is not in BootROM download mode or reset timing misses the ROM window | High | Pending read-only connection probe |
| C | sftool chip/memory arguments or board-specific download script mismatch | Medium | Script uses SF32LB57/NOR and generated file addresses; pending runtime probe |
| D | Transfer reaches chip but fails during flash access or image write | Medium | No write attempted yet; pending read-only connection probe |

## Log Evidence
- COM71 enumerates as USB-Enhanced-SERIAL CH343, VID_1A86 PID_55D3, status OK.
- A 1-second serial open succeeded; no bytes were waiting.
- No separate process command line referencing COM71 or sftool was visible.
- Generated download script selects SF32LB57 and NOR; the board's current artifacts exist.

## Verification Conclusion
0.2.5、0.2.7 读取 MPI2 16 字节均在握手后收到 unexpected CRC line: psr: 0x21000000。0.2.5 无 SF32LB57 nor_type1 stub，最后一次设备操作可能使 CPU 停机，需复位。未擦写 Flash。原始写入错误尚待比对。

## Final Evidence Gate
- **Evidence Sources**: Windows device enumeration, serial open, sftool output 8a87a68618022cd08c23315b47ba5d2e:25-72, 0.2.7 对照输出
- **progress_status**: analyzed
- **Hypothesis Conclusions**: A REJECTED; B REJECTED (本次握手); C INCONCLUSIVE; D CONFIRMED (读取协议异常，实际写入未测)
