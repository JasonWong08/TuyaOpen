# tyutool 3.2.10 的 ESP32-S3 烧录故障分析与 Windows 修改指南

2026-12-26 · COM105 · espflash 4.7.0 · esptool 4.12.0

**建议保留 Flash 自动检测和原 BIN 分区表，先验证压缩写入时的应答超时。** 实测主板、镜像头和 tyutool 指定的地址范围都对应 16 MiB。旧日志缺少 tyutool 实际探测容量和失败指令，仍需新版日志确认。随文补丁是待验证的候选修复，尚未在 Windows 编译或用主板跑通。

## 1. 配置是否有问题

| 核对项 | 本次证据 | 对修改的影响 |
|---|---|---|
| 物理容量 | 官方 `flash_id` 返回厂商 C8、设备 4018、16 MB。主板另有 8 MB PSRAM | PSRAM 与 Flash 容量无关 |
| 镜像头 | `image_info --version 2` 读取文件开头的 ESP32-S3 启动镜像，显示 **16 MB、80 MHz、DIO** | 文件名带 QIO，不能据此强改 QIO。启动镜像头也不能用来判断应用运行期的全部总线设置 |
| 地址范围 | tyutool 日志为 `-s 0x00000000 --end 0x00FFFFFF`，含末地址共 16 MiB | 这是任务范围，无法证明实际探测值。插件向底层传起始地址和文件内容 |
| Flash 探测 | espflash 的初始值确为 4 MB。正常连接后调用 `spi_autodetect()`，容量 ID `0x18` 映射为 16 MiB，并通过 `SpiSetParams` 下发。无法识别时有回退 4 MB 的路径 | 本次旧日志没有回退警告，也没有实际容量值。新日志应出现 `flash_bytes=16777216`，若出现 4194304 或缺失，先暂停量产排查探测流程 |
| 分区表 | 两工具都从地址 0 写同一个合并 BIN。官方命令未另传分区表。复位后实测 0x8000 起的分区表与文件一致 | 不需要重生成 CSV、手工拆分分区或再烧一次分区表 |

**源码定位**　espflash 的 `src/flasher/mod.rs` 中查看 `FlashSize::from_detected`、`try_connect`、`spi_autodetect`、`flash_detect`、`write_bin_to_flash`。tyutool 对应 `crates/tyutool-core/src/plugins/esp/common.rs` 的 `run_esp` 和 `run_flash`。esptool 4.12.0 的 `esptool/__init__.py` 在 keep 模式下仍探测芯片并配置 Flash，`esptool/cmds.py` 的 `_update_image_flash_params` 在三项均为 keep 时保留镜像头。

### 本次 BIN 的分区布局

文件为 `your_chat_bot_QIO_20261126_2342.bin`，15,900,843 字节。SHA256 为 `0411e473a851bbb86361c65f5e2ec242a120df1054cb2f4e56d8393bbcf1e668`。

| 名称 | 起始地址 | 长度 | 复位后与 BIN 对比 |
|---|---:|---:|---|
| nvs | 0x009000 | 0x004000 | 4,370 字节不同 |
| otadata | 0x00D000 | 0x002000 | 12 字节不同 |
| phy_init | 0x00F000 | 0x001000 | 一致 |
| ota_0 | 0x010000 | 0x680000 | 一致 |
| ota_1 | 0x690000 | 0x680000 | 一致 |
| model | 0xD10000 | 0x2B0000 | BIN 覆盖部分一致 |
| tuya | 0xFC0000 | 0x03C000 | 超出 BIN，未比对 |
| factory_nvs | 0xFFC000 | 0x004000 | 超出 BIN，未比对 |

官方工具实际擦写范围为 `0x00000000–0x00F2AFFF`。写入前按 4 字节补齐至 15,900,844 字节。复位前哈希通过，复位后独立 `verify_flash` 整包不匹配。进一步分区核对仅发现 NVS 与 OTA 元数据变化，符合启动后更新的现象，未追踪具体写入者。**量产应在复位前校验，整包写入仍会覆盖 NVS。** 不要用有重要配置的在用设备试错，不要全片擦除。

## 2. 三次失败和官方工具成功的差别

| 工具与起始时间 | 波特率 | 授权 | 结果 |
|---|---:|---|---|
| tyutool 12:23:25 | 921600 | 开启，未执行到 | 23.0 秒失败 |
| tyutool 12:54:33 | 460800 | 关闭 | 23.0 秒失败 |
| tyutool 13:08:33 | 115200 | 关闭，跳过切换波特率 | 23.0 秒失败 |
| 官方 esptool 同一主板、文件、接口 | 115200 | 无 | 写入 57.6 秒，哈希通过 |

三次均进入 `Flashing 15900843 bytes at 0x00000000`，随后报 `Error while connecting to device`。这条顶层消息也可能来自写入中的通信错误。23.0 秒是任务总耗时，经一位小数格式化，无法直接推算哪条指令超时。

官方工具日志节选如下。57.6 秒是工具报告的写入时间，不含所有后续验证耗时。

```text
Compressed 15900844 bytes to 2753423...
Writing at 0x001ff616... (47 %)
Writing at 0x00d10dc5... (48 %)
Writing at 0x00d16665... (49 %)
Wrote 15900844 bytes (2753423 compressed) at 0x00000000 in 57.6 seconds
Hash of data verified.
```

观察到官方工具在 48% 附近长时间等待后继续。按该工具的 zlib 压缩结果，每 16 KiB 分块重放，序号 80（从 0 开始）解压后为 11,605,935 字节，跨越大段填充区，序号 81 仅 22,688 字节。Rust 压缩器的实际分块可能不同，不能把 80、81 或 48% 写死，也不能断言 tyutool 当时就失败在这一块。

### 为什么要调整等待时间

在乐鑫 `esptool/cmds.py` 第 648–674、710–722 行，Stub 收到块后先应答，再执行 Flash 写入。主机发送下一块时，可能仍在等待上一块完成。官方实现把按当前块解压长度计算的超时留给下一次命令，并在结束时等待最后一块。ROM 路径的应答时序不同。

espflash 4.7.0 的 `src/target/flash_target/esp32.rs` 原来只用当前块的解压长度。根据 `src/command.rs` 的 `timeout_for_size`，压缩数据块按每百万字节 40 秒计算，最低 10 秒。以官方分块举例，两个块的预算约为 464.2 秒和 10 秒。大块后紧跟小块时，后者可能过早超时。这个数值是等待上限，不是固定延时。此次尚无原始失败指令，仍需记录验证。

## 3. 在 Windows 工程副本上应用候选补丁

使用上次能打包的 3.2.10 ESP32-S3 修复版工程，保留其 `.cargo`、`Cargo.lock`、`pnpm-lock.yaml`。先复制一份工程到独立目录，保留原工程及原安装包可回退。不要直接编辑用户目录中的 Cargo 公共缓存。下面命令使用同一 PowerShell 窗口，逐段执行，出现错误就停止。

将随文 ZIP 解压到 `D:\tyutool-kit`，使三个 patch 与本文件并列。示例工程副本为 `D:\Projects\tyutool-s3-test`。如果目录不同，仅需改开头两行。

### 3.1 确认锁定版本并复制依赖

```powershell
Set-Location 'D:\Projects\tyutool-s3-test'
$kit = 'D:\tyutool-kit'
$ErrorActionPreference = 'Stop'
$core = 'crates/tyutool-core/src/plugins/esp/common.rs'
$target = 'vendor/espflash/src/target/flash_target/esp32.rs'
if (!(Test-Path $core) -or !(Test-Path 'Cargo.lock')) { throw 'Wrong project root' }
if (Test-Path 'vendor/espflash') { throw 'Existing vendor copy. Review before merging.' }
$metadata = cargo metadata --format-version 1 --locked
if ($LASTEXITCODE -ne 0) { throw 'Cargo metadata failed' }
$packages = ($metadata | ConvertFrom-Json).packages
$pkg = @($packages | Where-Object { $_.name -eq 'espflash' -and $_.version -eq '4.7.0' })
if ($pkg.Count -ne 1 -or $pkg[0].source -notlike 'registry+*') { throw 'Check espflash version/source' }
$src = Split-Path -Parent $pkg[0].manifest_path
New-Item -ItemType Directory -Path 'vendor' -Force | Out-Null
Copy-Item -LiteralPath $src -Destination 'vendor/espflash' -Recurse -Force
if (!(Test-Path $target)) { throw 'Missing espflash source' }
```

首次执行 Cargo 可能下载依赖。若本机有多个 Rust 工程，确认终端所在位置是 tyutool 的工作区根目录。补丁基于 crates.io 的 espflash 4.7.0，锁文件校验值为 `470053a0b1671c0d2c47b69000daceb8d79cedf0ad0b13990bf137ef8ddbe5cb`。

### 3.2 应用三个补丁

```powershell
function Add-TyutoolPatch([string]$Name) {
    $path = Join-Path $kit $Name
    git apply --check --ignore-space-change "$path"
    if ($LASTEXITCODE -ne 0) { throw "Check failed. Review $Name manually." }
    git apply --ignore-space-change "$path"
    if ($LASTEXITCODE -ne 0) { throw "Apply failed. Review $Name manually." }
}
if (!(Select-String -LiteralPath $core -Pattern 'fn error_details\(' -Quiet)) {
    Add-TyutoolPatch 'esp-error-chain.patch'
}
Add-TyutoolPatch '01-timeout.patch'
Add-TyutoolPatch '02-core.patch'
Select-String -Path $core,$target -Pattern 'S3-ACK-v1'
Select-String -Path Cargo.toml -Pattern 'vendor/espflash'
```

应看到两个 Rust 文件都有标记，根 Cargo.toml 有 exclude 和本地依赖路径。若工程位于其他 Git 仓库的子目录，Git 可能跳过路径，务必核对输出。若之前已手工改过且补丁冲突，不要覆盖本地代码，按下一节对照 patch 合并。不要重复应用已成功的补丁。

### 3.3 手工修改说明

1. **工作区根 Cargo.toml**　在已有 `[workspace]` 下添加 `exclude = ["vendor/espflash"]`。文件末尾增加以下配置。若表或数组已存在，合并到原项。保留 tyutool-core 的依赖版本声明和 serialport 特性。

   ```toml
   [patch.crates-io]
   espflash = { path = "vendor/espflash" }
   ```

2. **vendor/espflash/src/target/flash_target/esp32.rs**　按 `01-timeout.patch` 给 `Esp32Target` 添加 `pending_write: std::time::Duration`，构造时与每段开始时清零。在 `write_segment` 内按以下原则改。只让 ESP32-S3、使用 Stub 且压缩时保留前一块预算。保留原始错误返回和进度更新。

   ```rust
   let current = CommandType::FlashDeflData.timeout_for_size(size as u32);
   let timeout = current.max(self.pending_write);
   // Use timeout for connection.with_timeout(...), propagate errors first.
   if pipelined {
       self.pending_write = current;
   }
   ```

   这里取两块预算的较大值，保留原有当前块等待余量。它与官方直接沿用上一块预算略有不同，代价是大块真正断线时可能等待更久。末块写入后为 MD5 验证加上余量，验证成功清零；关闭验证时由 `FlashDeflEnd` 覆盖尾块。无需统一增大所有命令超时。完整代码以补丁为准。

3. **crates/tyutool-core/src/plugins/esp/common.rs**　`esp-error-chain.patch` 增加串口、阶段、Debug 与错误来源链，保持界面短消息。`02-core.patch` 将 `Flasher::connect` 的第三个实参 verify 改为 `def.chip == Chip::Esp32s3`，第四个 skip 仍为 false。在 `device_info()` 成功后记录 `info.flash_size.size()`。这是复位前校验，会增加单台耗时。补丁仅记录容量，不会强制设为 16 MB。

4. **检查本地依赖确实参与构建**　下列命令允许首次更新 Cargo.lock 的本地依赖来源。不要删除锁文件或全量升级所有依赖。

   ```powershell
   cargo tree -p tyutool-core -i espflash
   if ($LASTEXITCODE -ne 0) { throw 'Dependency check failed' }
   ```

   输出必须包含 `espflash v4.7.0` 和工程内的 `vendor\espflash` 路径。若出现 `Patch ... was not used`，先解决依赖来源问题。保存工程时把 vendor 下的完整依赖、修改过的 Cargo.lock 与源码一起保留。

## 4. 编译、测试和生成 Windows 安装包

以下沿用原工程本地 NSIS 打包流程。若已有本地配置则保留。构建本地测试包时关闭更新签名产物，勿覆盖正式发布配置。

```powershell
rustfmt --edition 2021 $core
if ($LASTEXITCODE -ne 0) { throw 'Core format failed' }
rustfmt --edition 2024 $target
if ($LASTEXITCODE -ne 0) { throw 'ESP format failed' }
cargo test --locked -p tyutool-core --features zip,excel,mock-chip,record-io,download
if ($LASTEXITCODE -ne 0) { throw 'Rust tests failed' }
pnpm.cmd install --frozen-lockfile
if ($LASTEXITCODE -ne 0) { throw 'pnpm install failed' }
pnpm.cmd run check:tauri-versions
if ($LASTEXITCODE -ne 0) { throw 'Check Tauri versions' }
pnpm.cmd run build
if ($LASTEXITCODE -ne 0) { throw 'Frontend build failed' }
$config = 'src-tauri/tauri.local.conf.json'
if (!(Test-Path $config)) {
    '{"bundle":{"createUpdaterArtifacts":false}}' | Set-Content $config -Encoding ASCII
}
$started = Get-Date
pnpm.cmd exec tauri build --bundles nsis --config $config
if ($LASTEXITCODE -ne 0) { throw 'NSIS build failed' }
Get-ChildItem .\target -Recurse -Filter '*-setup.exe' |
    Where-Object LastWriteTime -ge $started |
    Select-Object FullName,LastWriteTime,Length
```

默认在 `target\release\bundle\nsis` 找到安装包。若配置了自定义 Cargo 输出目录，以打包终端显示的路径为准。版本号仍为 3.2.10，建议单独存放测试安装包，运行后靠日志标记确认版本。

## 5. 上板验收与失败分流

先在一块可重复烧录的测试板上操作。关闭授权、关闭其他串口工具，保持同一合并 BIN、ESP32-S3、起始地址 0、115200。成功后再依次测试 460800、921600 和多串口，最后单独验证授权。此次测试不需要改授权命令前缀。

```powershell
$logs = Join-Path $env:LOCALAPPDATA 'com.tyutool.desktop\logs'
$latest = Get-ChildItem $logs -Filter 'tyutool-*.log' |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
Select-String -LiteralPath $latest.FullName -Pattern 'S3-ACK-v1|ESP port=|caused_by=|Flash write complete|failed after|VerifyFailed'
```

| 观察 | 下一步 |
|---|---|
| 有容量日志且为 16777216，长等待后 `result=Ok(())`，写入及复位前校验成功 | 支持超时假设。记录实际 seq、prev_ms、wait_ms、elapsed_ms，重复测试并统计成功率 |
| 新版成功，但没有看到长等待 | 暂不能确定原故障原因。确认日志级别允许 espflash 的 info，检查依赖路径和实际分块 |
| 显示 4194304、无容量信息或有探测警告 | 停止批量写入，用 `flash_id` 对照，检查 SPI 探测和连接路径，不要强设容量掩盖问题 |
| `FlashDeflBegin` 或设备断开、串口 I/O 错误 | 不属于本补丁已证实能处理的情况，保存完整错误链与设备断连记录 |
| `FlashDeflData` 仍超时 | 核对序号、解压字节数和等待预算。单口复现时记录上一块与当前块耗时，避免只根据总时间判断 |
| `VerifyFailed` | 暂停授权，核对固件哈希、地址与复位前校验结果，不用复位后的 NVS 差异替代这一步 |

若要更严格地确认因果，可先仅应用错误链补丁，保留原版超时复测一次，再用完整补丁对照。块级日志来自底层库，没有 COM 标识，定位阶段建议单口测试。失败时保存整个日志并遮盖授权信息。

## 6. 官方对照与回退

使用已安装的 esptool 4.12.0，按实际位置设置路径。前两条工具命令只查询，`flash_id` 会连接并复位设备。最后的写入命令仅用于可覆盖的测试板，默认注释。

```powershell
$tool = 'D:\Petoi\New_Product\TuyaOpen\platform\ESP32\.espressif\python_env\idf5.4_py3.11_env\Scripts\esptool.exe'
$fw = 'D:\Petoi\New_Product\Tuya\general_firmware\your_chat_bot_QIO_20261126_2342.bin'
Get-FileHash $fw -Algorithm SHA256
& $tool --chip esp32s3 image_info $fw --version 2
& $tool --chip esp32s3 --port COM105 --baud 115200 flash_id
# & $tool --chip esp32s3 --port COM105 --baud 115200 write_flash 0x0 $fw
```

回退时重新打开保留的原工程，使用原 Cargo.toml、Cargo.lock 和 common.rs 重新构建，或恢复原安装包。回退工具不会恢复测试板被覆盖的数据。

**核对依据**　原日志 `tyutool-20261226-115443.log`、`tyutool-20261226-125118.log`、`tyutool-20261226-130727.log`，本次官方烧录及分区校验记录。实现可对照 [esptool 4.12.0 源码](https://github.com/espressif/esptool/blob/v4.12.0/esptool/cmds.py) 与 [espflash 4.7.0 源码包](https://static.crates.io/crates/espflash/espflash-4.7.0.crate)。本次已核对本地代码并试应用差异文件，未在本机编译 Rust、生成安装包或执行修改后的上板测试。

## 本次建议修改的重点
1. 修正 Flash Stub 压缩数据传输的超时计算逻辑。
2. 增加 Flash 实际检测容量日志。
3. 增加压缩数据块序号、解压长度和等待耗时日志。
4. 启用 ESP32-S3 烧录完成后的复位前校验。
5. 保留完整底层错误链。
