# M1 電池電壓：NUCLEO-G474RE A0 分壓量測

使用者指定最高電壓為 **54 V**；R1、R2 阻值尚未決定。程式已實作 ADC 與完整回報鏈，預設不宣告量測有效。

```text
Battery+ ── R1 ──┬── A0 / PA0 / ADC1_IN1
                 │
                 R2
                 │
Battery− ─────── GND（與 Nucleo 共地）
```

依 [ST UM2505](https://www.st.com/resource/en/user_manual/um2505-stm32g4-nucleo64-boards-mb1367-stmicroelectronics.pdf)，A0 是 CN8 第 1 pin、PA0、ADC12_IN1。本程式使用 ADC1。
JP8 可讓 VREF+ 由板上參考源或 VDD 供電；不能把 ADC 參考電壓一律當成 3.3 V。板卡設定須現場核對。

## 之後只需集中填寫的電阻設定

STM32 repo：`Core/Inc/m1_battery_config.h`。

```c
#define R1_OHM 0.0   /* 上臂：Battery+ 至 A0；單位 Ω */
#define R2_OHM 0.0   /* 下臂：A0 至 GND；單位 Ω */
#define M1_BATTERY_DIVIDER_VERIFIED 0
#define M1_BATTERY_FULL_MV 54000u
```

0 是「未知」佔位值，不是可使用的電阻。填入實際阻值、確認配線與萬用表讀值後，再將 VERIFIED 設為 1。
確認兩個電阻的容差、功率／耐壓、分壓點保護與 ADC 取樣穩定度。A0 不能直接接 54 V。
54 V 時的分壓點必須低於現場實際 VREF+，並留下容差與瞬變裕量；軟體採至少 10% 量程裕量檢查，不能代替接線前的硬體保護。

換算公式：

```text
VREF+_mV = 3000 × factory_VREFINT_ADC / measured_VREFINT_ADC
Vbattery_mV = ADC_A0 / 4095 × VREF+_mV × (R1 + R2) / R2
```

使用 12-bit ADC、上電單端校正、640.5-cycle 取樣時間與每次 8 組 A0／VREFINT 平均。ADC 轉換採非阻塞輪詢，不等待類比輸入而卡住運動 watchdog。
實際參考電壓、原始 ADC 與錯誤原因可從診斷串列讀回；參考電壓失效、輸入飽和、零訊號或讀取失敗不回報有效電池電壓。
ADC 驅動由 `m1_battery_board.c` 管理；`.ioc` 將 PA0 保留為類比腳位。CubeMX 再產生工程時須保留自訂 HAL ADC 啟用／建置來源，避免另產生第二個 ADC1 擁有者。

## STM32 → newarchitecture → C2

每 500 ms 發送獨立電池封包，不混用馬達命令 ACK 或 STATE 序號：

```text
M1M1 BATTERY session=<目前連線> seq=<遞增序號> valid=1 reason=ok adc=<原始值> vref_mv=<量測參考> voltage_mv=<電池mV>
M1M1 BATTERY session=<目前連線> seq=<遞增序號> valid=0 reason=divider_unconfigured adc=<原始值> vref_mv=<量測參考> voltage_mv=NA
```

只讀診斷版使用同樣欄位，但前綴為 M1D1，session=none。
上位機驗證 session、序號與數值範圍；相同／舊封包不能更新電池量測時間。資料超過 1.5 秒、STM32 重啟、串列斷線或明確的無效 ADC 回報會使電池量測失效。

M1 的 `BatterySnapshot.voltage_raw` 明確使用 **mV**；保留其他 driver 的既有 raw 單位。新 M1 機型已加入 battery capability，沿用既有 ROS BatterySnapshot 欄位。
C2 `power.battery` 增加 `voltage_available`／`percentage_available`。Remote Control 的 M1 區塊在只有有效電壓時顯示例如 `48.00 V`；沒有有效資料時顯示 UNKNOWN，不把未知百分比畫成 0%。

**54 V 不能單獨定義電量百分比。** 尚未提供電池化學種類、串數與放電／電量對照，所以目前不採 `V/54`，也不虛構 100%。電壓量測校正完成後仍需補充適用的 SOC 對照，既有 unknown-battery 安全策略仍保留，沒有套用無電池資料放行策略。

## 驗證與交付界線

- 韌體：兩種 ADC 參考電壓、分壓換算、電阻未設定／未確認、分壓量程不足、ADC 飽和、零訊號與過期資料。
- 跨程式：實際 C 電池封包經串列送入正式 M1Api，確認毫伏、未知百分比、重複封包過期與 ADC 失效。
- C2：電壓有效而 SOC 未知、全部未知、資料過期、明確 0% 與舊機型 raw 單位互不混淆。

實際 R1/R2、ADC 精度、雜訊、配線、板卡 JP8、萬用表比對與電量曲線均尚未實機驗證。本次沒有燒錄或操作馬達。
