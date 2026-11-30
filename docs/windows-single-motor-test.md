# Windows 單顆 M1／伺服馬達測試

目的：先驗證 Windows → ST-LINK USB → NUCLEO-G474RE → CAN → 單顆 M1／馬達。
出廠預設 CAN ID **1**；2026-11-27 使用者提供的 A_HMI 畫面已確認這顆 M1 的 **09-19 數值與 Ram 都是 2**、09-22 = 4（**1 Mbps**）。以下命令因此明確指定 `--node 2`；工具預設值仍是 1，須依實機填寫。
這個階段只接一顆 M1，不需要啟動 C2、AGX 或電池百分比流程。
2026-11-30 舊 M1 已完成 STM32 CAN 正反向 10 rpm 短轉、速度／位置回授與停轉失能。換上另一台 M1 時須重新讀回單位及馬達匹配設定；新增的較高速度測試尚未經實機驗證。

## 從 A_HMI 試轉切換到 STM32 CAN

1. 在 A_HMI 先送 `JG / Data = 0`，確認實際速度為零，再關閉 STO 供電。保持馬達固定卸載／輪子架空；設定參數時保留驅動器通訊所需的電源。
2. 用原廠設定軟體將 **01-11 改成 5（CiA402 CAN）**，按 `Ok`、主視窗的 `C / Configure`。寫入完成後關閉 M1 電源，再進行 CAN 接線與 STM32 燒錄；完成後依原廠要求重新上電，先保持 STO 未供電。保留已確認的馬達／編碼器參數。
3. **09-19 保持 2、09-22 保持 4**。01-12 = 4 是先前 Speed / Multi-Drive Lite 的速度來源；運動韌體以 RAM 01-11 = 5 的讀回值作為使能條件。
4. 本次截圖的 **09-32 是「STA LED 顯示選擇」**，不是通用 CANopen 文件另一版本的「RS485/CAN 選擇」；不要把文件中不同韌體版本的同號參數照抄到這台 M1。
5. A_HMI 的 UART / RS232 Multi-Drive Lite 直連曾使用 **SubID 17**（英文 A_HMI 手冊第 21 頁）；這不會把 CAN node 改成 17。STM32 此次仍用 CAN node **2**。

原廠已提供 STO1/STO2 外部 5～30 V 供電要求；使用者目前以 25 V 解除 STO。STO 與主電源必須保留可立即切斷的獨立手段，A_HMI 或此測試工具的停止命令不取代硬體斷能。STO 並非機械剎車。

## 接線及程式

- Windows USB 接 NUCLEO 的 ST-LINK，裝置管理員應出現 ST-LINK Virtual COM Port。
- STM32 PB9 = CAN TX、PB8 = CAN RX，經外接 CAN 收發器接到 M1 的 CANH/CANL；核對收發器邏輯電壓、共地、CAN 終端電阻。
- M1 另接適合的馬達電源；NUCLEO 的 USB 不會供應伺服馬達電力。馬達及編碼器須已與 M1 配對／設定。
- 馬達固定、卸載或輪子架空，測試時可立即切斷馬達電源；使能即可能產生保持扭矩。
- 此測試不使用 A0 電池量測，不要把 48/54 V 接到 NUCLEO 的 A0、3V3、5V 或 VIN。

NUCLEO-G474RE 的 MCU 雖有 FDCAN，板上仍需要外接 **CAN 收發器**；USB-to-UART 線與 MCP2515 SPI 控制器不能直接代替它。先確認模組型號，再依其 VCC、VIO、EN/STB 腳規格供電，不可猜測供電電壓。

| 來源 | 目的 |
| --- | --- |
| NUCLEO PB9 / FDCAN1_TX | 收發器 TXD / D |
| NUCLEO PB8 / FDCAN1_RX | 收發器 RXD / R |
| 收發器 CANH | M1 CN6 pin 25 / CANH |
| 收發器 CANL | M1 CN6 pin 23 / CANL |
| NUCLEO 與非隔離收發器信號 GND | M1 CN6 pin 21 / GND |

隔離收發器依其隔離側接線規格處理 GND。不得把 PB8/PB9 直接接 CANH/CANL。CAN 總線兩端各需 120 Ω 終端；在全部斷電、核對既有終端後，兩端並聯的 CANH-CANL 電阻約為 60 Ω，避免重複加裝。

目前專案已由 CubeMX 改成原生 STM32CubeIDE 工程。重新產生工程後，先套用來源與依賴設定：

```powershell
cd D:\stm32\M1CN016RE_Controller
python tools/configure_cubeide.py
# 回到 CubeIDE：重新開啟工程，選 Debug，Project → Clean，再 Build Project。
# 燒錄檔案：Debug/M1CN016RE_Controller.hex
python -m pip install pyserial
python -m serial.tools.list_ports
```

CubeIDE 的 **Debug / Release 是運動版**，**Diagnostics 是只讀版**；請使用 Debug，不要把 Diagnostics 當成試轉韌體。
STM32CubeProgrammer 選 **ST-LINK / SWD → Connect → 開啟上述 HEX → Download / Verify → Reset / Run**；也可從 CubeIDE 將 Debug 的 ELF 下載到板上。
燒錄後板子上電仍為被動狀態，不會自行啟動馬達。若停在 debugger 的 main 中斷點，須 Resume 才開始接受串列命令。
CubeMX 再生會改寫 `.cproject`；再次執行上述設定工具。工具恢復的是 Git 中既有的 ADC 依賴，不修改馬達參數，也不會燒錄或啟動馬達。

新版本 boot 訊息包含 `firmware=m1-motion-11`、`quad=1` 與 `bench_max_rpm=4000`，單顆 bench 仍相容。COM7 是下列範例的佔位埠，須改成 **NUCLEO 的 ST-LINK Virtual COM Port**；不是原廠 USB-to-UART 的埠。2026-11-30 單顆實測使用 COM3，重新插接後仍應確認實際埠號。UART 是 115200，不是 CAN 的 1 Mbps。
不可同時讓其他串列工具或診斷 monitor 開啟此 COM 埠。

## 1. 先讀狀態，不使能也不轉動

```powershell
python tools/m1_bench.py --port COM7 --node 2 --raw
```

確認接線後恢復 M1 電源；只讀測試不要求啟用 STO。工具只對指定的 ID 2 做 `INSPECT`，列出 RAM Control Mode、error register、statusword、mode display、實際速度、60A9、6096:1/2 與加減速設定。
成功會印 `PASS: STM32 read numeric CANopen objects from the selected M1.`，代表 USB／CAN／SDO 路徑確實有回覆。
若出現 `unsupported`，先確認板上是新版運動韌體；若逾時，先查電源、CAN 接線／收發器、終端、ID 與 1 Mbps。

## 2. 零速使能，再確認停止／失能

```powershell
python tools/m1_bench.py --port COM7 --node 2 --enable --raw
```

只有在馬達固定卸載、可立即獨立斷能且只讀通訊測試通過後，才恢復兩路 STO 供電並執行這一步。
讀回狀態合格後才進行 CiA402 使能：Control Mode 必須是 5（CiA402 CAN），驅動器無 fault、disabled 且速度為零。若回報仍是 enabled 或其他狀態，先保留輸出檢查，不要強行跳過條件。
工具沿用讀回的正值加減速設定，先寫零目標，再設定 PV mode = 3，走 Shutdown → Switch On → Enable Operation，確認狀態回授後失能。
沒有自動清 fault、改 EEPROM、改 CAN ID 或改 Factor Group。零速測試不需要假設 raw = rpm；成功只表示驅動器回報已使能，不代表已看到馬達轉動。

## 3. 確認速度單位後，低速短轉

2026-11-30 實機 node 2 已通過 `--enable`：Control Mode 5、PV mode 3、零速使能與失能均有回覆。這只證明零速控制通過，尚未驗證非零轉速。`6096 = 1/1` 也不等於 `1 raw = 1 rpm`。

新增的只讀 Factor Group 查詢需要 `m1-motion-3` 或更新韌體：

```powershell
python tools/m1_bench.py --port COM3 --node 2 --units --raw
```

先讀取原有的 11 個狀態／設定，再查詢 `60A8:0`、`608F:1/2`、`6090:1/2`、`6091:1/2`、`6092:1/2`。全程只發出 SDO read，不使能、不寫 EEPROM。若物件回覆 SDO abort，會以 `READ_ERROR` 及原始錯誤碼列出，繼續查詢其他物件；逾時仍會使查詢失敗。清單完成不代表已確認轉速換算，程式不會自動填入 `--confirmed-units-per-rpm`。

2026-11-30 已將此韌體燒入實機並通過 Flash verify，再以 COM3、CAN node 2 完成上述只讀查詢。讀值：`60A8 = 0xFD010000`、`60A9 = 0xFD010300`、`608F = 10000/1`、`6090 = 0/0`、`6091 = 1/1`、`6092 = 10000/1`、`6096 = 1/1`。查詢期間未發出使能或非零速度指令。

重新核對原廠 CANopen v8 手冊 p.110–113、137：`6092` 是每輸出軸一圈的使用者位置單位；目前軸比 `6091 = 1/1`，`60A8/60A9` 分別定義 mm 與 mm/s，`6096` 不額外縮放。因此依這些設定推導，馬達每圈對應 10000 使用者位置單位，初始速度比例為 `10000 / 60 = 500/3 raw per motor rpm`。這裡的 10000 是 M1 內部座標縮放，不是車輪實際周長。`6090 = 0/0` 本身不能代入速度解析度公式，也不能單憑它判定必須等待原廠才能測試；手冊 p.111 另說明沒有獨立速度感測器時，速度從位置微分取得，但沒有定義 `0/0` 的特殊語意。

這個 `500/3` 是依目前設定與手冊推導的初始測試比例，尚未用實際軸轉量驗證。馬達固定卸載／輪子架空，且可以立即切斷 STO 或主電源時，先測正向 1 motor rpm、1 秒：

```powershell
python tools/m1_bench.py --port COM3 --node 2 --run --confirmed-units-per-rpm 500/3 --rpm 1 --seconds 1 --raw
```

量化後寫入目標為 `166 raw`，依此比例約為 `0.996 motor rpm`；1 秒恆速約轉 6 度（不計加減速與通訊時間）。此命令會產生實際轉動，結束後確認零速並失能。先觀察是否緩慢轉動並確實停止；若速度明顯不符即中止。原始速度回授非零只能證明驅動器回報運動，正式車速比例仍需以實際馬達軸轉量或獨立轉速計驗證。

### 速度寫入有 ACK，但馬達沒有動

2026-11-30 上述實機測試回報有 Servo ON/OFF 聲音，但 `lv = 0` 全程未改變，最後 `FAIL: target accepted, but no nonzero actual-velocity feedback observed`。這是未通過轉動驗證，不能因寫入 ACK 就認定馬達已動，也不能據此認定低速比例已驗證。

`m1-motion-4` 起，每次 bench `RPM` 寫入後依序讀回 `60FF` 目標、`606B` 內部速度需求與 `606C` 實際速度，透過 `READ` 及 Python `RUN target_raw=... demand_raw=... actual_raw=...` 顯示。目標讀回必須等於該次寫入值，才會回覆 `targets_written`；不符時回報 `target_readback_mismatch`。缺少這些回覆的舊韌體會被新版 Python 拒絕作為完整的短轉測試結果。

若實際速度全程為零，Python 會先執行 `DISARM` 並確認零速／失能，再回報測試失敗；其他執行錯誤也會嘗試取得同樣的停止證據。若清理無法確認，會明確輸出 `Cleanup unconfirmed` 並送出最後一次 ESTOP。先保留原本的低速值取得這些證據，不以增加轉速猜測原因。

下一輪實測確認 `target_raw = 166`、`demand_raw = 0`、`actual_raw = 0`，並已完成失能確認。新增的 `--limits` 可在失能時只讀查詢控制字、速度上限、停止選項及相關 RAM 參數，遇到不支援的物件會保留 SDO abort。

```powershell
python tools/m1_bench.py --port COM3 --node 2 --limits --raw
```

2026-11-30 實機只讀結果：`607F = 600000`、`6080 = 600000`、`6081 = 500000`，沒有讀到零速度上限；`605A = 2`、`605D = 1`、`1017 = 0`；`6086` 不支援 (`0x06020000`)。原廠 `M01VDU1_V0400_Note_CH.mdi2` 把 02-02 的 85 rpm 下限說明為類比／脈波輸入範圍，未證明它適用於 CiA402 PV，故未修改它。

`m1-motion-6` 補上 CANopen 網路狀態切換：ARM 先確認指定節點失能、靜止並寫入零目標，再逐一送出指定 node 的 NMT Start (`CAN ID 0, DLC 2, data 01 <node>`)，接著執行 CiA402 使能。DISARM／ESTOP 確認停轉及失能後，再送指定 node 的 NMT Pre-operational (`80 <node>`)。STOP 仍維持 ready，不切回 Pre-operational。啟動與只讀查詢不會送 NMT；拒絕廣播、重置或任意 CAN 訊框。NMT 本身沒有 SDO ACK，日誌 `NMT ... status=sent` 只代表已交給 CAN 傳送端，不等於已收到 Operational 心跳；此實機 `1017 = 0` 不會定期發送心跳。

手冊 p.32–34 區分 NMT 網路狀態與 CiA402 狀態；SDO 在 Pre-operational 仍可回覆。先前程式只完成 CiA402 使能，沒有送 NMT Start，這是本次補足的流程。尚不能把它宣稱為零速度需求的已證實根因，需用同一低速命令的實機 demand／actual 回覆及現場轉動結果驗證。

本版已完成六項自動測試、CubeIDE Debug 原生建置（0 errors / 0 warnings）、ST-LINK 下載與 verify。實機 COM3/node 2 的 `--enable` 也已通過：日誌包含指定 node 2 的 NMT Start、零速 Operation Enabled、確認失能及 NMT Pre-operational；非零速度仍待現場測試。

### NMT 後仍為零：先排除最低速量化邊界

加入 NMT 的現場測試仍是 `target_raw = 166`、`demand_raw = 0`、`actual_raw = 0`，故尚未證實 NMT 是原因。`m1-motion-7` 增加失能時的單一 expedited SDO 只讀查詢，可重複指定物件，供現場核對設定；不開放任意寫入或運動訊框：

```powershell
python tools/m1_bench.py --port COM3 --node 2 --read-object 0x1401:1:4 --read-object 0x1601:1:4 --raw
```

2026-11-30 直接查詢實機得到：`1400:1 = 0x202`、`1401:1 = 0x302`，兩者 transmission type 均為 `0xFE`；`1600 = [60400010, 60600008, 607A0020]`、`1601 = [60FF0020, 60810020]`；RAM 09-26、09-28 均為 0。這確認目前的 CAN PDO 格式及非同步觸發與手冊一致，不等於已證實必須透過 PDO 才能運動；本次尚未更改速度傳輸方式。

原廠 `M01VDU1_V0400_Note_CH.ddi2` 將內部目標、當前目標與實際轉速監看定義為整數 RPM。先前 `1 rpm` 經主機向零量化成 `166 raw`，依推導比例只相當於 `0.996 rpm`；若 M1 內部再次轉成整數 RPM，可能變成 0。監看格式不能證明韌體採何種取整算法，這是待驗證的量化假設。先以 `3 rpm = 500 raw` 的整數邊界測試，其他參數保持相同：

```powershell
python tools/m1_bench.py --port COM3 --node 2 --run --confirmed-units-per-rpm 500/3 --rpm 3 --seconds 1 --raw
```

需保持馬達固定卸載／輪子架空與可立即切斷 STO 的測試條件。依比例預期約 18 度馬達軸轉量，不含加減速；仍要以 demand／actual、確認失能及現場目視結果判定，不預先宣稱已通過。

### HELLO 清理舊狀態逾時

後續 `--rpm 10` 的現場紀錄停在 `HELLO`，沒有 INSPECT、ARM 或 RPM，不能用它判斷 10 rpm 是否會轉。該次 M1 回報 `6041 = 832 (0x0340)`、速度 0；`0x0340 & 0x006F = 0x0040` 已是 Switch On Disabled，但 PV bit 12 沒置位。舊停止流程一律等 bit 12，導致 HELLO 清理逾時。

`m1-motion-8` 修正停止流程：statusword 可由 PV bit 12 或 Switch On Disabled 狀態通過第一階段；之後仍必須新讀取 `606C = 0`，DISARM／HELLO 仍需最終 disabled 狀態與完整新回授，才回覆完成。新增測試先重現舊版本逾時，再驗證修正；另確認「已失能但仍回報非零速度」不得完成清理。這項修正解決啟動前的清理阻塞，不代表非零速度已驗證。

修正版六項測試全過，CubeIDE Debug 建置 0 errors / 0 warnings，ST-LINK 下載及 verify 成功。實機初始確實讀到 `0x0340`／速度 0，其後零速使能與確認失能通過；另在已失能狀態觸發串列格式錯誤，驗證設定仍存在且狀態為 fault 時，新 session HELLO 能完成停止清理與 INSPECT，回讀仍失能、速度 0。此故障恢復檢查未送 ARM 或非零目標。10 rpm 的非零速度測試仍待重跑。

### 已通過正向短轉，並增加編碼器轉角報告

2026-11-30 使用者以 `--rpm 10 --seconds 1` 重跑後，回報目視有轉動；日誌目標為 `1666 raw`，內部 demand 為 `1500 raw`，實際回授由 0、1166 上升至 1500，最後 DISARM 確認實際速度 0 與 disabled。這證實目前 Windows → STM32 → CAN → node 2 的單顆馬達正向短轉、停轉與失能可用。依設定推導的 `500/3` 比例，1500 約為 9 motor rpm；這支持低速量化的假設，尚不能單憑一次測試確定所有轉速的取整算法。尚未驗證實機反向或 C2 整車控制。

此舊日誌沒有開始、結束的位置，不能精確還原該次轉角。新增 `--measure-angle` 可在下一次短轉前後讀取 `6064`，從 `6091` 齒輪比及 `6092` 進給常數推導每馬達軸一圈的位置單位，停止／失能確認完成後輸出淨轉角：

```powershell
python tools/m1_bench.py --port COM3 --node 2 --run --confirmed-units-per-rpm 500/3 --rpm 10 --seconds 1 --measure-angle
```

回覆格式為 `ANGLE position_delta=... motor_deg=... source=6064`。本實機 `6091 = 1/1`、`6092 = 10000/1`，因此 `motor_deg = 位置差 × 360 / 10000`；外部 10:1 減速後的輪子角度為該角度除以 10。這是依 M1 回報的位置及設定換算的角度，包含使能／停止過程中的淨位移，不是固定轉角命令，也不是獨立光學量測。正負號表示編碼器方向；計算處理 32 位元計數器跨界，單次淨位移須小於半個計數範圍。量測失敗會明確回報錯誤，不能拿速度乘 1 秒冒充實測角度。

此功能只修改 Windows Python 工具，沿用已燒錄的 `m1-motion-8` 的只讀查詢，不需重新燒錄。新增正／反向角度與計數器跨界測試，全六項測試通過；實機只讀檢查也確認每圈位置單位為 10000，靜止時起訖位置差為 0。新的動態轉角量測仍待現場執行。

### 最新實機驗證結果與剩餘項目

後續使用者已完成正／反向 `--rpm +/-10 --seconds 1 --measure-angle`，並回報兩方向皆目視轉動。正向位置差 `1819`，馬達軸角度 `65.484°`；反向位置差 `-1949`，角度 `-70.164°`。兩方向 demand 為 `+/-1500 raw`，實際速度有非零同向回覆，最後均確認速度 0 及失能。依現有設定換算約為 +/-9 motor rpm；外部 10:1 減速後的輸出角度約 +6.5484°／-7.0164°。此為編碼器及設定換算，未作獨立轉速計或刻度盤校準。固定時間速度控制不保證正反轉角完全相同。

Python 的 `RUN` 現在直接顯示馬達軸轉速，例如 `RUN actual_rpm=9.000 target_raw=1666 demand_raw=1500 actual_raw=1500`。`actual_rpm = actual_raw / --confirmed-units-per-rpm`，採實際速度回授而非目標值；正負號保留方向。1500 raw 在 `500/3` 比例下為 9 rpm，反向 -1500 raw 為 -9 rpm。這是依使用者確認比例換算的馬達軸速度，外部 10:1 減速後的輪速再除以 10。此更新只修改 Python 顯示，沿用原本測試命令即可，不需重新燒錄 STM32。

目前單顆 CAN node 2 的 Windows → STM32 → M1 實機控制、速度／位置回授、正反轉及停止失能已通過。距離 C2 控制整車仍有：

- 雙輪實際 node ID 與正向符號配置、同時運轉及差速方向驗證；目前只確認一顆 node 2。
- codebase 的 M1 整合位於 `feature/m1_controller_vivian_20261125`；目前工作目錄是 `integration/person_following-rtk-speaker`。M1 YAML 的左右節點、方向、速度比例與 profile 等仍為未確認佔位值，`commissioning_verified=false`，尚未完成部署及 C2 Remote Control 實機鏈路驗證。
- 低速量化／追蹤精度核對；1 rpm 測試為零，10 rpm 命令的主要回授約9 rpm，不能直接把要求值當實際速度。
- USB／CAN 斷線、STM32 重啟、STO 與實際停車行為驗證；一般主迴圈 watchdog 不能保證 MCU 完全掛住或 CAN 已斷時仍可把停車指令送達。
- 電池 R1/R2、實測電壓校正及 SOC 來源尚未完成。現有 unknown-battery/readiness 策略仍可能阻擋 C2 啟動；bench 通過不代表這項整車條件已解決。

60FF 的單位由驅動器設定決定，手冊未保證是 rpm。需要從實機／原廠確認 `raw = motor_rpm × N/D`，不可將模擬測試的 1/1 當成實機值。

```powershell
# 將下列佔位文字換成已確認的 N 或 N/D；沒有比例時，工具會拒絕轉動。
python tools/m1_bench.py --port COM7 --node 2 --run --confirmed-units-per-rpm "實機確認的N/D" --rpm 10 --seconds 1
# 上一輪已確認停止與失能後，反向另跑一次：將 --rpm 10 改成 --rpm -10。
```

只控制指定的那一顆驅動器，不要求另一個 node 回覆，也不使用 UGV 差速換算。此處每次 run 使用單一方向，先確認該輪已停止及失能，再另外測反方向。
韌體限制為 ±10 motor rpm；ARM 完成後最多 2 秒便要求停止及失能，重複 RPM 命令不會延長期限，零速使能也會自動結束。實際停止時間依驅動器減速設定與回授判定。
host 允許最長 1.5 秒的非零命令，預設 1 秒。非零命令若 500 ms 沒更新，會故障鎖住並盡力停止。
工具要求看到非零實際速度回授，結束後確認零速及 disabled。只有目標 SDO ACK 不算馬達已動；仍需現場目視軸／輪子確實轉動。

CAN 斷線或 MCU 完全掛住時，軟體無法保證停止指令送達，須保留獨立斷能手段。

## 回報判讀

依序記錄「通訊 PASS」「零速使能 PASS」「非零回授與目視轉動」「零速／失能 PASS」。任一失敗先保留輸出，不要一直重試啟動。
單顆測試通過之後，再處理左右節點配置與 C2 → codebase → STM32 的完整 UGV 整合。


## 固定空載馬達：提高單顆測試速度

`m1-motion-10` 將可指定的單顆測試上限提高到使用者確認的 4000 motor rpm；預設仍是 10 motor rpm。Python 與 STM32 都必須更新。此模式用於已固定、沒有車輪或負載的單顆馬達；先完成新 M1 的單位核對及 10 rpm 正反轉、停止確認，再從 30、60、100 motor rpm 逐步提高，每次確認停止後才進行下一次。較高轉速尚未經實機驗證。

```powershell
python tools/m1_bench.py --port COM3 --node 2 --run --confirmed-units-per-rpm 500/3 --bench-max-rpm 30 --rpm 30 --seconds 1 --measure-angle
```

上例比例只適用於已核對為原先 `500/3` 的控制器。30 rpm 為馬達軸每秒半圈；100 rpm 為每秒約 1.67 圈。反轉時使用負的 `--rpm`，`--bench-max-rpm` 保持正值。下一階段須同時調整上限及目標，例如 `--bench-max-rpm 60 --rpm 60`。不變更加減速設定、正式雙輪 CONFIG、主機失聯 watchdog、確認零速／失能流程或馬達參數。

額外的 `BENCH_LIMIT <10..4000>` 只在 BENCH_CONFIG 完成、已提供速度比例且尚未 ARM 的 OFF 狀態可用。兩端均檢查指定上限，STM32 硬上限 4000 rpm；新 session／重新 BENCH_CONFIG 不沿用較高上限。舊韌體會拒絕不支援的命令或上限，Python 不會繞過拒絕去使能。單次 Python 仍至多 1.5 秒，STM32 自 ARM 起 2 秒的獨立期限不延長，500 ms 非零命令 watchdog 保留。較高轉速的實際停車時間仍需現場驗證；CAN 中斷時軟體不能保證把停止指令送進 M1，測試時仍須能立即切斷 STO 或主電源。

這只提高測試程式允許的目標，不寫入 M1 的最大速度限制或變更加減速。實際轉速可能因原有速度限制、加速斜坡及短轉期限而低於目標，應看 `actual_rpm` 回授；不能將命令成功視為已達 4000 rpm。正式雙輪 CONFIG 原有最高 4000 rpm 檢查不變，實車設定也不會因本次修改自行提高。
