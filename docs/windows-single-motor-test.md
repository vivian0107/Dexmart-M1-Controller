# Windows 單顆 M1／伺服馬達測試

目的：先驗證 Windows → ST-LINK USB → NUCLEO-G474RE → CAN → 單顆 M1／馬達。
使用者確認驅動器預設 CAN ID **1**、CAN baud **1 Mbps**。這個階段只接一顆 M1，不需要將另一顆改成 ID 2，也不需要先啟動 C2、AGX 或電池百分比流程。
尚未連接或操作實體馬達；編譯／模擬通過不能當作實車已轉動。

## 接線及程式

- Windows USB 接 NUCLEO 的 ST-LINK，裝置管理員應出現 ST-LINK Virtual COM Port。
- STM32 PB9 = CAN TX、PB8 = CAN RX，經外接 CAN 收發器接到 M1 的 CANH/CANL；核對收發器邏輯電壓、共地、CAN 終端電阻。
- M1 另接適合的馬達電源；NUCLEO 的 USB 不會供應伺服馬達電力。馬達及編碼器須已與 M1 配對／設定。
- 馬達固定、卸載或輪子架空，測試時可立即切斷馬達電源；使能即可能產生保持扭矩。
- 此測試不使用 A0 電池量測，不要把 48/54 V 接到 NUCLEO 的 A0、3V3、5V 或 VIN。

建置並用 STM32CubeProgrammer 燒錄 **運動版**（非只讀診斷版）：

```powershell
cd D:\stm32\M1CN016RE_Controller
powershell -ExecutionPolicy Bypass -File tools/build_diagnostics.ps1 -Motion -BuildDirectory build/motion
# 燒錄檔案：build/motion/m1_motion.hex
python -m pip install pyserial
python -m serial.tools.list_ports
```

新版本 boot 訊息為 `M1M1 BOOT firmware=m1-motion-2 passive=1 bench=1`。COM7 是下列範例的佔位埠，須改成實際偵測到的埠；UART 是 115200，不是 CAN 的 1 Mbps。
不可同時讓其他串列工具或診斷 monitor 開啟此 COM 埠。

## 1. 先讀狀態，不使能也不轉動

```powershell
python tools/m1_bench.py --port COM7
```

工具只對 ID 1 做 `INSPECT`，列出 RAM Control Mode、error register、statusword、mode display、實際速度、60A9、6096:1/2 與加減速設定。
成功會印 `PASS: STM32 read numeric CANopen objects from the selected M1.`，代表 USB／CAN／SDO 路徑確實有回覆。
若出現 `unsupported`，先確認板上是新版運動韌體；若逾時，先查電源、CAN 接線／收發器、終端、ID 與 1 Mbps。

## 2. 零速使能，再確認停止／失能

```powershell
python tools/m1_bench.py --port COM7 --enable
```

讀回狀態合格後才進行 CiA402 使能：Control Mode 必須是 5（CiA402 CAN），驅動器無 fault、disabled 且速度為零。
工具沿用讀回的正值加減速設定，先寫零目標，再設定 PV mode = 3，走 Shutdown → Switch On → Enable Operation，確認狀態回授後失能。
沒有自動清 fault、改 EEPROM、改 CAN ID 或改 Factor Group。零速測試不需要假設 raw = rpm；成功只表示驅動器回報已使能，不代表已看到馬達轉動。

## 3. 確認速度單位後，低速短轉

60FF 的單位由驅動器設定決定，手冊未保證是 rpm。需要從實機／原廠確認 `raw = motor_rpm × N/D`，不可將模擬測試的 1/1 當成實機值。

```powershell
# 將下列佔位文字換成已確認的 N 或 N/D；沒有比例時，工具會拒絕轉動。
python tools/m1_bench.py --port COM7 --run --confirmed-units-per-rpm "實機確認的N/D" --rpm 10 --seconds 1
```

只控制一顆驅動器，不送 node 2 的指令，也不使用 UGV 差速換算。
韌體限制為 ±10 motor rpm；ARM 完成後最多 2 秒便要求停止及失能，重複 RPM 命令不會延長期限，零速使能也會自動結束。實際停止時間依驅動器減速設定與回授判定。
host 允許最長 1.5 秒的非零命令，預設 1 秒。非零命令若 500 ms 沒更新，會故障鎖住並盡力停止。
工具要求看到非零實際速度回授，結束後確認零速及 disabled。只有目標 SDO ACK 不算馬達已動；仍需現場目視軸／輪子確實轉動。

CAN 斷線或 MCU 完全掛住時，軟體無法保證停止指令送達，須保留獨立斷能手段。

## 回報判讀

依序記錄「通訊 PASS」「零速使能 PASS」「非零回授與目視轉動」「零速／失能 PASS」。任一失敗先保留輸出，不要一直重試啟動。
單顆測試通過之後，再處理左右節點配置與 C2 → codebase → STM32 的完整 UGV 整合。
