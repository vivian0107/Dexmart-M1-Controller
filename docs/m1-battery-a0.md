# M1 電池電壓：NUCLEO-G474RE A0 分壓量測

Current acquisition update (motion-23): read VREFINT before A0 so saturation
records retain a contemporaneous measured reference. Keep the same failure,
trimming and freshness checks. See `docs/m1-motion-23.md`.

Previous acquisition update (motion-22): match the working `2nd-ugv` ADC clock
(synchronous /4), independent mode and 247.5-cycle sampling. Retain the M1
continuous/discard-first workaround and measured VREFINT conversion. See
`docs/m1-motion-22.md`. Debug compilation passed with 0 errors / 0 warnings;
physical readback is still required to accept the battery input.

Previous acquisition correction (motion-21): apply ST ES0430 section 2.7.9 using
hardware-continuous conversions, discarding the first observed result on each
channel and retaining a later conversion. CAN/UART polling remains nonblocking.
The existing rejection rules apply to retained samples; an invalid saturation
record now preserves its triggering raw A0 count. See the firmware release note
`docs/m1-motion-21.md`. This addresses a known sampling issue without declaring
physical measurement accuracy or bypassing real saturation.

2026-12-21 update: motion-21 retains the enabled A0 battery input and updates the declared maximum to 58 V with `M1_BATTERY_INPUT_CONNECTED=1`. Keep the confirmed R1=100 kOhm / R2=5 kOhm divider. A0 must be connected to the divider midpoint, with battery-/NUCLEO GND common, before using this image. The output is battery voltage; SOC percentage is not inferred. Compare the first live reading with the meter before relying on its physical accuracy.

The disconnected-input report below is historical (2026-12-15). It explains why motion-17/18 deliberately withheld voltage while A0 was unwired.

2026-12-15 更新：使用者確認目前 **A0 沒有接線**。motion-17 的
`M1_BATTERY_INPUT_CONNECTED=0` 會回報 `input_disconnected`／無有效電壓。
先前約 63–64 V 是浮接 ADC 換算結果，並非實際電池量測；萬用表讀值為 47.7 V。
以下公式須在分壓實際接線並驗證後才能使用。

使用者指定最高電壓為 **58 V**，並確認 M1 與 `2nd-ugv` 使用相同的 **R1=100 kΩ、R2=5 kΩ** 分壓。`m1-motion-15` 已將這組分壓預設啟用；確認的是硬體配置，實際量測精度仍需現場比對。

採樣濾波移植自 `D:/code/2nd-ugv/Core/Src/main.c`（來源 commit `6458135`）目前實作，以程式中的 10 ms 分散採樣與截尾平均為準。

```text
Battery+ ── R1 ──┬── A0 / PA0 / ADC1_IN1
                 │
                 R2
                 │
Battery− ─────── GND（與 Nucleo 共地）
```

依 [ST UM2505](https://www.st.com/resource/en/user_manual/um2505-stm32g4-nucleo64-boards-mb1367-stmicroelectronics.pdf)，A0 是 CN8 第 1 pin、PA0、ADC12_IN1。本程式使用 ADC1。
JP8 可讓 VREF+ 由板上參考源或 VDD 供電；不能把 ADC 參考電壓一律當成 3.3 V。板卡設定須現場核對。

## 電阻與取樣設定

STM32 repo：`Core/Inc/m1_battery_config.h`。

```c
#define R1_OHM 100000.0   /* 上臂：Battery+ 至 A0；單位 Ω */
#define R2_OHM 5000.0     /* 下臂：A0 至 GND；單位 Ω */
#define M1_BATTERY_DIVIDER_VERIFIED 1
#define M1_BATTERY_INPUT_CONNECTED 1
#define M1_BATTERY_FULL_MV 58000u
```

分壓比為 21，58 V 時 A0 約為 2.762 V。`VERIFIED=1` 表示使用者已確認此配置；更換阻值時應同步更新設定，未確認時設回 0。萬用表比對仍用於確認實際精度。
確認兩個電阻的容差、功率／耐壓、分壓點保護與 ADC 取樣穩定度。A0 不能直接接 58 V。
58 V 時的分壓點必須低於現場實際 VREF+，並留下容差與瞬變裕量；軟體採至少 10% 量程裕量檢查，不能代替接線前的硬體保護。

換算公式：

```text
VREF+_mV = 3000 × factory_VREFINT_ADC / measured_VREFINT_ADC
Vbattery_mV = ADC_A0 / 4095 × VREF+_mV × (R1 + R2) / R2
```

使用 12-bit ADC、上電單端校正與 640.5-cycle 取樣時間。每 10 ms 開始一組 A0／VREFINT 採樣；每 1 秒視窗收集最多 128 組，至少須有 20 組，再依 A0 原始值排序，剔除最低與最高各 10%，將保留的配對讀值平均。平均值保留小數，直到最後換成 mV 才四捨五入。

M1 保留量測 VREFINT 的校正方式。每筆飽和 A0（>=4090）或不合理參考值在截尾之前就使整個視窗失效；ADC 錯誤／10 ms 轉換逾時、樣本不足、全零或分壓設定無效同樣不能成為有效電壓。ADC 轉換採非阻塞輪詢，等待時仍會服務 CAN 與運動 watchdog；每秒排序的資料量上限固定為 128 組。
實際參考電壓、原始 ADC 與錯誤原因可從診斷串列讀回；參考電壓失效、輸入飽和、零訊號或讀取失敗不回報有效電池電壓。
ADC 驅動由 `m1_battery_board.c` 管理；`.ioc` 將 PA0 保留為類比腳位。CubeMX 再產生工程時須保留自訂 HAL ADC 啟用／建置來源，避免另產生第二個 ADC1 擁有者。

## STM32 → newarchitecture → C2

每 1000 ms 發送獨立電池封包，不混用馬達命令 ACK 或 STATE 序號：

```text
M1M1 BATTERY session=<目前連線> seq=<遞增序號> valid=1 reason=ok adc=<原始值> vref_mv=<量測參考> voltage_mv=<電池mV>
M1M1 BATTERY session=<目前連線> seq=<遞增序號> valid=0 reason=divider_unconfigured adc=<原始值> vref_mv=<量測參考> voltage_mv=NA
```

只讀診斷版使用同樣欄位，但前綴為 M1D1，session=none。
上位機驗證 session、序號與數值範圍；相同／舊封包不能更新電池量測時間。STM32 的已完成視窗超過 1.5 秒會回報 `adc_stale`；上位機資料超過 1.5 秒、STM32 重啟、串列斷線或明確的無效 ADC 回報會使電池量測失效。

M1 的 `BatterySnapshot.voltage_raw` 明確使用 **mV**；保留其他 driver 的既有 raw 單位。新 M1 機型已加入 battery capability，沿用既有 ROS BatterySnapshot 欄位。
C2 `power.battery` 增加 `voltage_available`／`percentage_available`。Remote Control 的 M1 區塊在只有有效電壓時顯示例如 `48.00 V`；沒有有效資料時顯示 UNKNOWN，不把未知百分比畫成 0%。

**58 V does not determine SOC percentage.** This update supplies voltage only. The host M1 profiles now require fresh voltage for readiness and stop on missing/stale voltage during operation. A voltage-only snapshot retains unknown SOC; no low-voltage cutoff or voltage-to-percentage curve is introduced.

## 驗證與交付界線

本次依使用者要求不執行自動測試與實機測試；僅編譯韌體並檢查差異。既有過期資料檢查已改用新的 1.5 秒視窗有效期常數，沒有執行測試。以下是既有驗證範圍，不表示本次已重新驗收：

- 韌體：兩種 ADC 參考電壓、分壓換算、電阻未設定／未確認、分壓量程不足、ADC 飽和、零訊號與過期資料。
- 跨程式：實際 C 電池封包經串列送入正式 M1Api，確認毫伏、未知百分比、重複封包過期與 ADC 失效。
- C2：電壓有效而 SOC 未知、全部未知、資料過期、明確 0% 與舊機型 raw 單位互不混淆。

R1/R2 由使用者確認；ADC 精度、雜訊、板卡 JP8、萬用表比對與電量曲線仍未在本次實機驗證。本次沒有燒錄或操作馬達。
