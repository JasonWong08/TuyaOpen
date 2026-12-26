# tyutool 3.2.10 在 Windows 上增加 ESP 烧录错误链日志

适用于带 ESP32-S3 修复的 tyutool-3.2.10-esp32s3-source.zip。只改 tyutool 的 Rust 插件，无需修改 TuyaOpen 固件、授权表或前端。此改动帮助定位故障，不能直接解决通信失败。

## 1. 准备和备份

将本指南、`common.rs`、`esp-error-chain.patch` 放到同一目录，例如 `D:\tyutool-diag`。关闭运行中的 tyutool，在同一个 PowerShell 窗口逐段执行。前两行按实际目录修改。工程根目录应有 Cargo.toml、package.json、crates 和 src-tauri。

```powershell
Set-Location 'D:\Projects\tyutool'
$kit = 'D:\tyutool-diag'
$file = 'crates/tyutool-core/src/plugins/esp/common.rs'
$patch = Join-Path $kit 'esp-error-chain.patch'
$backup = Join-Path $kit ("common-{0}.rs.bak" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
Copy-Item -LiteralPath $file -Destination $backup -ErrorAction Stop
Get-FileHash -LiteralPath $file -Algorithm SHA256
```

## 2. 选择一种修改方式

**方式 A，直接替换。** 原文件 SHA256 为 `6BC50A010B0B1E59478138AB898A7B2316D6950321E988D3EF3A95DB5257894D` 时，可直接执行下列命令。若不同，可能是换行符或已有其他改动，请用方式 B 或 C。

```powershell
Copy-Item -LiteralPath (Join-Path $kit 'common.rs') -Destination $file
```

**方式 B，应用补丁。** 有 Git 时优先用此方式保留本地修改。检查失败会停止，改用方式 C。若从 ZIP 解压且父目录属于其他 Git 仓库，请改用方式 C。

```powershell
git apply --check "$patch"
if ($LASTEXITCODE -ne 0) { throw 'Patch check failed' }
git apply "$patch"
if ($LASTEXITCODE -ne 0) { throw 'Patch failed' }
```

**方式 C，手动合并。** 在 VS Code 对比本机文件（左）与随附文件（右），把下面列出的修改合并到左侧并保存。也可按文末完整差异逐段编辑。`-` 表示删除，`+` 表示新增，代码中不保留行首标记。

```powershell
code --diff "$file" (Join-Path $kit 'common.rs')
```

1. 搜索原第 120 行的 `fn esp_err`，加入 `error_details`。保留顶层 Display、Debug，再用 `source()` 逐层输出原因。改变 esp_err 参数后，必须同步改调用处。界面继续返回原来的 `FlashError::Plugin(e.to_string())`。
2. 在 `map_connect_error` 增加串口参数，先记录错误再匹配类型，保留原有下载模式提示和芯片不匹配提示。在 `run_esp` 更新调用，补充打开串口、读取设备信息、切换波特率和复位的日志。
3. 在 `run_flash` 搜索 `write_bin_to_flash`，替换其后的错误转换，加入分段序号、起始地址、段长度和请求波特率。这是排查本次 COM105 故障的关键位置。
4. 同步修改 `run_erase`、`run_read`、`read_flash_with_progress`。读回流程通过闭包传入串口，所有原来的 `.map_err(esp_err)` 都要更新。
5. 在 `mod tests` 中加入两个测试。使用项目已有的 thiserror 依赖。无需修改 Cargo.toml。

## 3. 编译与测试

先检查差异。Git 比较发现改动时返回 1 属正常情况。确认保留了本地已有功能。

```powershell
git diff --no-index --ignore-space-at-eol "$backup" "$file"
rustfmt --edition 2021 "$file"
cargo test -p tyutool-core --features zip,excel,mock-chip,record-io,download
if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
```

确认 `error_details_preserve_nested_causes` 和 `esp_error_keeps_operator_message` 均显示 ok。若显示 0 个测试，请确认修改的是当前工程。下面沿用原 Windows 打包流程。已有本地打包配置会保留，缺失时才创建。每条命令成功后再运行下一条。

```powershell
pnpm.cmd install --frozen-lockfile
pnpm.cmd run build
if (-not (Test-Path '.\src-tauri\tauri.local.conf.json')) {
    '{"bundle":{"createUpdaterArtifacts":false}}' | Set-Content '.\src-tauri\tauri.local.conf.json' -Encoding ASCII
}
pnpm.cmd exec tauri build --bundles nsis --config src-tauri/tauri.local.conf.json
Get-ChildItem .\target -Recurse -Filter '*-setup.exe' | Sort-Object LastWriteTime -Descending | Select-Object FullName,LastWriteTime
```

版本号仍是 3.2.10。按生成时间辨认新安装包，保留旧安装包供回退。确认运行的是新构建，避免打开原来的便携版。

## 4. 验证日志

使用可重复烧录的测试板，先关闭批量授权，保留 ESP32-S3、原固件和原烧录参数。不要用已入库设备做擦写实验。若出现失败，在 tyutool 导出日志，解压后查找以下字段。

```powershell
Get-ChildItem 'D:\导出的日志目录' -Recurse -Filter '*.log' | Select-String 'ESP port=|caused_by=|failed after'
```

下行为格式示意，省略号代表实际错误内容，并非对上次失败原因的判定。

```text
ESP port=COM105 stage=write segment=1/1 address=0x00000000 bytes=15900843 baud=921600 error=... debug=... caused_by=...
```

| 字段 | 作用 |
| --- | --- |
| open / connect | 区分串口打开失败和下载连接失败 |
| change_baud / write | 区分切换波特率和调用写入接口失败。bytes 是计划写入的段长度，无法据此判断已写入多少 |
| read / erase_region / erase_flash | 读回、局部擦除或全片擦除 |
| device_info / watchdog_reset / reset | 设备信息或复位警告，需结合最终任务状态 |
| debug / caused_by | 查看具体错误类型和底层原因。库未提供 source 时只有 debug，成功时不会新增错误行 |

按串口与时间匹配前后日志。分享前请遮盖 UUID、AuthKey 等授权信息。若依旧只有顶层报错，先确认运行程序路径和构建时间，再检查失败阶段是否经过该插件。

## 5. 回退

如修改后没有再编辑该文件，在原 PowerShell 窗口执行下面命令恢复源码。若已关闭窗口，先按第 1 节设置工程路径和 $file，将 $backup 指向当时的 .bak 文件，切勿重新备份覆盖。已安装的程序需重新构建或恢复旧安装包。

```powershell
Copy-Item -LiteralPath $backup -Destination $file
```

## 附录　完整修改差异

```diff
--- a/crates/tyutool-core/src/plugins/esp/common.rs
+++ b/crates/tyutool-core/src/plugins/esp/common.rs
@@ -117,7 +117,22 @@
 
 // ── Error conversion ─────────────────────────────────────────────────────────
 
-fn esp_err(e: espflash::Error) -> FlashError {
+// Keep the operator-facing message short. Debug retains enum variants
+// even when espflash does not expose a nested error through source().
+fn error_details(error: &dyn std::error::Error) -> String {
+    use std::fmt::Write as _;
+
+    let mut details = format!("error={error} debug={error:?}");
+    let mut source = error.source();
+    while let Some(cause) = source {
+        let _ = write!(details, " caused_by={cause} ({cause:?})");
+        source = cause.source();
+    }
+    details
+}
+
+fn esp_err(port: &str, stage: &str, e: espflash::Error) -> FlashError {
+    log::error!("ESP port={port} stage={stage} {}", error_details(&e));
     FlashError::Plugin(e.to_string())
 }
 
@@ -170,11 +185,13 @@
 /// attach our own guidance here and surface it to the user via
 /// `FlashEvent::Warning`. Non-connection variants keep espflash's own message.
 fn map_connect_error(
+    port: &str,
     e: espflash::Error,
     def: &EspChipDef,
     progress: &dyn Fn(FlashEvent),
 ) -> FlashError {
     use espflash::Error as E;
+    log::error!("ESP port={port} stage=connect {}", error_details(&e));
     match e {
         E::Connection(_) => {
             let guidance = format!(
@@ -182,7 +199,6 @@
                  (hold BOOT/GPIO0 while tapping RESET), then re-check the cable and port",
                 def.id
             );
-            log::error!("ESP connect failed for {}: {e:#?}", def.id);
             progress(FlashEvent::Warning {
                 message: guidance.clone(),
             });
@@ -191,7 +207,7 @@
         E::ChipMismatch(expected, got) => FlashError::Plugin(format!(
             "chip mismatch: selected {expected} but device reports {got}; pick the matching chip"
         )),
-        other => esp_err(other),
+        other => FlashError::Plugin(other.to_string()),
     }
 }
 
@@ -234,7 +250,10 @@
     let serial = serialport::new(&job.port, 115_200)
         .timeout(Duration::from_millis(500))
         .open_native()
-        .map_err(|e| FlashError::Plugin(format!("cannot open port {}: {e}", job.port)))?;
+        .map_err(|e| {
+            log::error!("ESP port={} stage=open {}", job.port, error_details(&e));
+            FlashError::Plugin(format!("cannot open port {}: {e}", job.port))
+        })?;
 
     // NoResetNoStub: espflash applies the ResetAfterOperation on its own at the
     // end of write_bins_to_flash (Esp32Target::finish → reset_after). With
@@ -266,7 +285,7 @@
         None,           // baud — will change after stub loads if needed
     ) {
         Ok(f) => f,
-        Err(e) => return Err(map_connect_error(e, def, progress)),
+        Err(e) => return Err(map_connect_error(&job.port, e, def, progress)),
     };
 
     // Log device information
@@ -279,7 +298,7 @@
             });
         }
         Err(e) => {
-            log::warn!("Failed to read ESP device info: {}", e);
+            log::warn!("ESP port={} stage=device_info {}", job.port, error_details(&e));
         }
     }
 
@@ -287,7 +306,9 @@
     let target_baud = job.baud_rate.max(115_200);
     if target_baud > 115_200 {
         log::info!("Switching baud rate to {}", target_baud);
-        flasher.change_baud(target_baud).map_err(esp_err)?;
+        flasher
+            .change_baud(target_baud)
+            .map_err(|e| esp_err(&job.port, "change_baud", e))?;
     }
 
     if cancel.load(Ordering::Relaxed) {
@@ -326,7 +347,7 @@
         log::info!("Soft-resetting ESP device via RTC watchdog to exit the flasher stub");
         std::thread::sleep(Duration::from_millis(100));
         if let Err(e) = soft_reset_via_wdt(&mut flasher, def.chip) {
-            log::warn!("ESP RTC watchdog soft reset failed: {e}");
+            log::warn!("ESP port={} stage=watchdog_reset {}", job.port, error_details(&e));
         }
         std::thread::sleep(Duration::from_millis(200));
     }
@@ -341,7 +362,7 @@
     // NoResetNoStub (see Connection::new above).
     log::info!("Resetting ESP device to exit download mode");
     if let Err(e) = flasher.connection().reset() {
-        log::warn!("ESP reset after operation failed: {e}");
+        log::warn!("ESP port={} stage=reset {}", job.port, error_details(&e));
         progress(FlashEvent::Warning {
             message: "could not reset the device after the operation; \
                       power-cycle or reset it manually before authorizing"
@@ -464,7 +485,16 @@
         let mut cb = ProgressAdapter::new(progress, 0, 100);
         flasher
             .write_bin_to_flash(flash_addr, &firmware, &mut cb)
-            .map_err(esp_err)?;
+            .map_err(|e| {
+                let stage = format!(
+                    "write segment={}/{} address=0x{flash_addr:08X} bytes={} baud={}",
+                    i + 1,
+                    total_segments,
+                    firmware.len(),
+                    job.baud_rate.max(115_200)
+                );
+                esp_err(&job.port, &stage, e)
+            })?;
 
         log::info!(
             "Flash write complete for segment {}/{}",
@@ -530,7 +560,9 @@
                 phase: FlashPhase::Erase,
             });
             progress(FlashEvent::Percent { value: 10 });
-            flasher.erase_region(aligned_start, size).map_err(esp_err)?;
+            flasher
+                .erase_region(aligned_start, size)
+                .map_err(|e| esp_err(&job.port, "erase_region", e))?;
         }
         _ => {
             log::info!("Erasing all flash");
@@ -538,7 +570,9 @@
                 phase: FlashPhase::Erase,
             });
             progress(FlashEvent::Percent { value: 10 });
-            flasher.erase_flash().map_err(esp_err)?;
+            flasher
+                .erase_flash()
+                .map_err(|e| esp_err(&job.port, "erase_flash", e))?;
         }
     }
 
@@ -594,7 +628,7 @@
     // replicate its block-read loop here using the public connection() API to
     // emit per-block progress updates (10 % → 90 %).
     read_flash_with_progress(
-        flasher, read_start, size, 0x1000, 64, file_path, cancel, progress,
+        &job.port, flasher, read_start, size, 0x1000, 64, file_path, cancel, progress,
     )?;
 
     log::info!("Read complete");
@@ -610,6 +644,7 @@
 /// Progress advances linearly from `pct_start` (10 %) to `pct_end` (90 %).
 #[allow(clippy::too_many_arguments)]
 fn read_flash_with_progress(
+    port: &str,
     flasher: &mut Flasher,
     offset: u32,
     size: u32,
@@ -626,6 +661,7 @@
     use espflash::Error as EspError;
     use md5::{Digest as _, Md5};
 
+    let read_err = |e| esp_err(port, "read", e);
     const PCT_START: u64 = 10;
     const PCT_END: u64 = 90;
 
@@ -642,7 +678,7 @@
                 max_in_flight,
             })
         })
-        .map_err(esp_err)?;
+        .map_err(read_err)?;
 
     // Read blocks until we have the full image.
     while data.len() < size as usize {
@@ -653,16 +689,16 @@
         let response = flasher
             .connection()
             .read_flash_response()
-            .map_err(esp_err)?;
+            .map_err(read_err)?;
         let chunk: Vec<u8> = match response {
-            Some(resp) => resp.value.try_into().map_err(esp_err)?,
-            None => return Err(esp_err(EspError::IncorrectResponse)),
+            Some(resp) => resp.value.try_into().map_err(read_err)?,
+            None => return Err(read_err(EspError::IncorrectResponse)),
         };
 
         data.extend_from_slice(&chunk);
 
         if data.len() < size as usize && chunk.len() < block_size as usize {
-            return Err(esp_err(EspError::CorruptData(
+            return Err(read_err(EspError::CorruptData(
                 block_size as usize,
                 chunk.len(),
             )));
@@ -677,30 +713,30 @@
         flasher
             .connection()
             .write_raw(data.len() as u32)
-            .map_err(esp_err)?;
+            .map_err(read_err)?;
     }
 
     if data.len() > size as usize {
-        return Err(esp_err(EspError::ReadMoreThanExpected));
+        return Err(read_err(EspError::ReadMoreThanExpected));
     }
 
     // Read and verify the trailing MD5 digest sent by the stub.
     let response = flasher
         .connection()
         .read_flash_response()
-        .map_err(esp_err)?;
+        .map_err(read_err)?;
     let digest: Vec<u8> = match response {
-        Some(resp) => resp.value.try_into().map_err(esp_err)?,
-        None => return Err(esp_err(EspError::IncorrectResponse)),
+        Some(resp) => resp.value.try_into().map_err(read_err)?,
+        None => return Err(read_err(EspError::IncorrectResponse)),
     };
 
     if digest.len() != 16 {
-        return Err(esp_err(EspError::IncorrectDigestLength(digest.len())));
+        return Err(read_err(EspError::IncorrectDigestLength(digest.len())));
     }
 
     let checksum_md5 = Md5::digest(&data);
     if digest != checksum_md5[..] {
-        return Err(esp_err(EspError::DigestMismatch(
+        return Err(read_err(EspError::DigestMismatch(
             digest,
             checksum_md5.to_vec(),
         )));
@@ -722,6 +758,28 @@
 mod tests {
     use super::*;
     use std::cell::RefCell;
+
+    #[test]
+    fn error_details_preserve_nested_causes() {
+        #[derive(Debug, thiserror::Error)]
+        #[error("wrapper")]
+        struct Wrapper(#[source] Box<dyn std::error::Error>);
+
+        let root = std::io::Error::from(std::io::ErrorKind::TimedOut);
+        let error = Wrapper(Box::new(Wrapper(Box::new(root))));
+        let details = error_details(&error);
+        assert!(details.starts_with("error=wrapper debug="));
+        assert_eq!(details.matches("caused_by=").count(), 2);
+        assert!(details.contains("TimedOut"));
+    }
+
+    #[test]
+    fn esp_error_keeps_operator_message() {
+        let error = espflash::Error::IncorrectResponse;
+        let expected = error.to_string();
+        let result = esp_err("COM105", "read", error);
+        assert!(matches!(result, FlashError::Plugin(message) if message == expected));
+    }
 
     fn usb_info(vid: u16, pid: u16) -> UsbPortInfo {
         UsbPortInfo {
```
