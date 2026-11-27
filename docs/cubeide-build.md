# STM32CubeIDE 原生工程建置

CubeMX 重新產生的工程原本把整個 `Drivers` 列為 source root，因此誤編 CMSIS RTOS2、NN 與範例程式，出現 `os_tick.h`、`cmsis_os2.h`、`arm_math.h` 等缺檔。這個裸機韌體不需要那些模組。

在專案根目錄執行：

```powershell
python tools/configure_cubeide.py
```

工具設定 `.cproject` 的來源與編譯選項、在 HAL 設定中重新啟用 ADC，並在缺少時從 Git HEAD 恢復既有的五個 ADC HAL/LL 依賴檔。A0 電池量測由應用自行初始化，CubeMX 的「只複製必要函式庫」可能漏掉這些依賴；不要為此把整套 CMSIS/RTOS 加進 include paths。

| CubeIDE configuration | 應用 | 產物 |
| --- | --- | --- |
| Debug | M1 運動版，包含單顆 bench 命令 | `Debug/M1CN016RE_Controller.elf`、`.hex` |
| Release | M1 運動版 | `Release/M1CN016RE_Controller.elf`、`.hex` |
| Diagnostics | 只讀診斷，不包含使能／目標寫入 | `Diagnostics/M1CN016RE_Controller_diagnostics.elf`、`.hex` |

運動版定義 `M1_MOTION_APPLICATION`，只讀版不定義；共用 HAL 設定中啟用 `HAL_ADC_MODULE_ENABLED`。運動版啟用 newlib-nano 浮點 scanf，使 `RPM` / `MOVE` 命令的浮點數能正確解析。CubeIDE 使用自己的 startup、syscalls/sysmem 與 GCC CRT，因此排除原 CMake 專用的 `m1_gcc_runtime.c`，也不混編另一套應用的 board callback。

執行工具時若 IDE 已開啟工程，先儲存工作，再關閉並重新開啟該工程，讓 IDE 重新讀取 `.cproject`。如果仍顯示舊來源或舊設定，從 workspace 移除後重新匯入工程（**不要勾選刪除磁碟檔案**）。選擇 `Project → Build Configurations → Set Active → Debug`，再 `Project → Clean`、`Build Project`。

燒錄後運動版 boot 為 `M1M1 BOOT firmware=m1-motion-2 passive=1 bench=1`；只讀版使用 `M1D1`。兩者都不會因燒錄或上電自行轉動。實機步驟見 [Windows 單顆馬達測試](windows-single-motor-test.md)。

編譯成功只代表建置完成，不能當作 CAN 已接通或馬達已經實測。必須以單顆實機的讀回、零速使能、短轉及停止回授逐步驗證。
