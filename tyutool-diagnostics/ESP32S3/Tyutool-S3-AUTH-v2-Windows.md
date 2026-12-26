# Windows 修改指南｜Tyutool 3.2.10 ESP32-S3 批量授权自动读取 MAC

## 目标与适用版本

在另一台 Windows 电脑上打开**曾经生成带手填 MAC 输入框的 S3-AUTH-v1 安装包的 Tyutool 工程**。下文所有路径相对于该工程根目录。TuyaOpen 仓库的 `tyutool-diagnostics` 保存诊断材料，里面较早的源码 ZIP 和官方 v3.2.10 标签都不含完整的 S3-AUTH-v1 修改。不要直接在这些旧版本上删除代码，也不要重新应用旧补丁覆盖已有修复。

目标是保留 ESP32-S3 独立选项、烧录超时修复和 MD5 校验。选择“先烧录，再授权”后，只需选固件、Excel 和冲突策略。每块板从当前串口执行 `read_mac`，使用本次返回的 Wi-Fi STA MAC。没有有效地址就停止该端口的授权，不使用手填值、历史值、Excel 旧值或 eFuse 地址代替。

对应的 Petoi 固件修改位于 TuyaOpen 分支 `cursor/add-ai-board` 的提交 `aadae5e1`。旧固件缺少命令时，单改上位机不能让它自动返回 STA MAC。

## 已授权旧板只升级固件（Petoi AI_BOARD，16 MiB）

**现场操作：开启“烧录固件”，关闭“批量授权”，确认本次操作为“仅烧录”。** 选用已核对的本地 QIO 合并包。无需加载授权表、点击“全部读取”或填写 MAC。保持授权开启再选“跳过”仍会进入授权流程，不能用于替代仅烧录。

| 板卡和任务 | 模式 | 对 read_mac 的要求 |
|---|---|---|
| 已授权旧板升级，旧应用没有该命令 | 仅烧录 | 烧录前后均不调用，不要求 Excel |
| 已授权旧板升级后需要核实授权 | 另行只读核对 | 可用 auth-read 核对原 UUID，MAC 为空不代表未授权 |
| 新板需要写授权 | 先烧录再授权 | 新固件启动后必须成功读取有效 STA MAC |
| 仅授权 | 仅授权 | 当前运行的固件必须支持 read_mac |

同一批次共用操作开关。已授权旧板与需要首次授权的新板分批处理。未授权的板选择仅烧录也不会自动获得授权。

### 为什么要核对镜像范围

Petoi 工程的 `src/tuya_cloud_service/authorize/tuya_authorize.c` 将 UUID 和 AuthKey 存入 KV。`src/tal_kv/src/tal_kv.c` 使用 LittleFS 的 UF 区。ESP32 适配层 `platform/ESP32/tuya_open_sdk/tuyaos_adapter/src/drivers/tkl_flash.c` 在名为 `tuya` 的分区内按相对偏移读写，UF 从偏移 `0x9000` 开始，长度 `0x18000`，该平台的备用许可证读取函数返回不支持。因此不能假设授权已永久写入 eFuse。

本次分析的两个 16 MiB QIO 包在偏移 `0x8000` 处的 3072 字节分区表完全相同。`tuya` 占用 `[0xFC0000, 0xFFC000)`，后面是 `factory_nvs`。保护整个尾部 `[0xFC0000, 0x1000000)`，不要只保护某几个 KV 块。下表的结束地址均不含该地址。

| 本地样本 | 文件字节数 | 从 0 写入，按 4 KiB 向上取整后的结束地址 |
|---|---:|---:|
| your_chat_bot_QIO_20261126_2342.bin | 15,900,843 | 0xF2B000 |
| your_chat_bot_QIO_1.0.0.bin（本次 read_mac 构建） | 13,988,066 | 0xD58000 |

两份镜像按各自实际长度写入均未触及授权区，但都包含 `0x9000–0xCFFF` 的全 FF 数据，会覆盖普通 NVS。**保留授权不保证保留全部设置、配网信息或 OTA 状态。** 此结论只针对已核对的布局和按段写入流程。不能仅凭文件名、芯片型号或 GUI 显示的结束地址判断。禁用整片擦除，不能使用补齐到 16 MiB 的合并包。新固件还须兼容旧 KV 的布局和格式，LittleFS 挂载失败时当前实现会尝试格式化。

### 现阶段先用现有仅烧录流程，离线核对新包

在 Windows PowerShell 中将路径换成准备烧录的 QIO 包。以下代码只读本地文件，不连接主板。它只识别本次核对的 Petoi 分区表，不能证明板上实际布局或新应用的 KV 兼容性。对于来源不明的板，先通过原始生产记录或只读分区表确认，不能仅靠此脚本放行。

```powershell
function Test-PetoiQioLayout([string]$Path) {
    $file = Get-Item -LiteralPath $Path -ErrorAction Stop
    if ($file.Length -lt 0x10018 -or $file.Length -gt 0xFC0000) {
        throw "文件过短或写入将触及保护区"
    }
    $bin = [IO.File]::ReadAllBytes($file.FullName)
    if ($bin[0] -ne 0xE9 -or [BitConverter]::ToUInt16($bin, 12) -ne 9 -or
        $bin[0x10000] -ne 0xE9 -or [BitConverter]::ToUInt16($bin, 0x1000C) -ne 9) {
        throw "不符合本批 ESP32-S3 合并镜像头"
    }
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $hash = [BitConverter]::ToString($sha.ComputeHash($bin, 0x8000, 0xC00)).Replace('-', '')
    } finally { $sha.Dispose() }
    if ($hash -ne '029cafa0c6cac813f0810bc8a21a241fc489349b24a0d47cf87a4179c76c05e4') {
        throw "分区表不同，请另行核对，暂停批量烧录"
    }
    $end = [int64]([Math]::Ceiling($bin.Length / 4096.0) * 4096)
    if ($end -gt 0xFC0000) { throw "擦除范围越界" }
    "镜像布局匹配，按地址 0 写入的结束边界为 0x{0:X}（不含）" -f $end
}
Test-PetoiQioLayout '.\your_chat_bot_QIO_1.0.0.bin'
```

### Windows 源码建议与回归检查

以下为开发机上的改进建议。V1 已有独立的仅烧录路径，无需增加旧固件 MAC 回退。先确认该路径完整，再按需要加入防误操作保护。

1. **默认和重试。** 在 `src/stores/batch-flash-auth.ts` 中，Petoi S3 新任务默认仅烧录，明确选中授权后才启用。若调整默认值，注意恢复历史配置可能把授权重新打开。开始、批量重试和单口重试沿用该次任务模式，显式发送 `authorizeEnabled: false`，不能省略，V1 后端缺省值为 true。该模式不依赖 Excel、授权前缀、读取结果或设备是否已授权。显示“仅烧录，未检查授权”，不要显示“授权已保留”。
2. **提前结束。** `src-tauri/src/batch.rs` 在关闭授权时使用 `allocator = None`，不验证、不打开也不锁定 Excel。`crates/tyutool-core/src/batch_slot.rs` 必须在烧录结束后退出仅烧录分支，不能进入授权会话。成功只计一次烧录，失败和取消也不计授权。即使缓存了之前的授权表或设备信息，也不发送 `read_mac`、`auth-read`、`auth` 或 `auth-reset`。保留下载模式的芯片识别、写入、MD5 和复位。
3. **可选的 Petoi 保护模式。** 在 `crates/tyutool-core/src/plugins/esp/common.rs` 建立连接后、任何擦写前，用当前串口和下载模式只读板上 `0x8000` 起的 `0xC00` 字节，核对板上表、新镜像表及已确认的布局。该检查不依赖旧应用 CLI。只接受已确认的 16 MiB S3 和从 0 开始的单个合并包。读失败、表不同、镜像越界、容量不确定或不支持的多段任务均在写入前停止并说明原因。按实际数据长度和扇区检查，不能只看 `flash_end_hex`。只给明确选择此保护模式的 Petoi 板使用固定布局，其他 S3 板不要套用这个地址。
4. **先验证一块已授权测试板。** 用原授权记录核对升级前的 UUID，或在受控环境下用 `auth-read` 读取，仅记录脱敏结果。该命令可能返回 AuthKey，不要把原始串口回包写入日志、截图或文档。执行仅烧录，断电重启，核对同一 UUID、授权可用性和剩余授权码数。再验证同端口重试、两个端口并行、未选 Excel 和旧固件不支持 read_mac。若授权异常，停止扩大批次，检查布局和 KV 挂载，不自动补写新授权码。


## 1. 确认工程和基线

在 Tyutool 根目录执行 PowerShell 命令。若原工程来自 ZIP 且尚未使用 Git，先复制一份完整工程作为备份，搜索时用编辑器全局搜索代替 git grep。

```powershell
git status --short
git grep -n -E 'staCheck|verifiedSta|verified_sta|STA confirmation required|struct SlotIdentity' -- src crates
git grep -n -E 'esp32s3|BATCH_FLASH_CAPABLE_CHIPS' -- src/features/batch-flash-auth/types.ts
cargo tree -p tyutool-core -i espflash
```

预期能找到手填字段、Rust 校验以及 ESP32-S3 批量烧录选项。原 S3-ACK-v1 方案使用本地 `vendor/espflash` 4.7.0。若没有这些符号，先核对源码版本。若只有已验证烧录版本的源码和 `S3-AUTH-v1.patch`，可先在副本中运行 `git apply --check <补丁路径>`，通过后再用 `git apply` 应用一次。已包含手填框的工程跳过这一步。

## 2. 去掉手填界面和传参

### 2.1 批量授权配置

打开 `src/features/batch-flash-auth/components/BatchAuthConfig.vue`。

- 在 `<!-- Excel file -->` 前面找到包含 `store.chipId === 'esp32s3'`、`store.flashFirmware` 和 `store.slots.length` 的条件块。删除这一整个内层 div，包括 `staHint`、串口循环和 `v-model.trim="slot.staCheck"`。保留外层 `v-else` 网格及 Excel 区域。
- 为贴近正式版界面，在包含 `batch-auth-command-prefix-mode` 的整组外层 div 加上 `v-if="store.chipId !== 'esp32s3'"`。该组包括自定义前缀和错误提示。给 Excel 区域的外层 div 加上 `:class="{ 'sm:col-span-2': store.chipId === 'esp32s3' }"`，让 S3 的授权表路径占满一行。其他芯片继续显示原来的前缀设置。
- 保留授权开关、授权表统计、“跳过 / 覆盖”和读取结果中的只读 MAC。

打开 `src/features/batch-flash-auth/types.ts`，从 `BatchSlotState` 删除 `staCheck?: string`，从 `BatchAuthStartConfig` 删除 `verifiedSta?: Record<string, string>`。保留 `flashSucceeded`、结果字段 `mac`，以及两个芯片列表中的 `"esp32s3"`。

### 2.2 首次启动、批量重试与单端口重试

打开 `src/stores/batch-flash-auth.ts`。将原来的 `takeSta` 函数及其后仅负责清空 `staCheck` 的 watch 替换为下列函数。保留其他 watch。

```ts
function resetFlashStatus(ports: string[]) {
  for (const port of ports) {
    const slot = findSlot(port);
    if (slot) slot.flashSucceeded = false;
  }
}
```

把两处调用 `takeSta(acquiredPorts, config)` 和 `takeSta([port], config)` 分别改为 `resetFlashStatus(acquiredPorts)` 和 `resetFlashStatus([port])`。不要删除 `captureRunConfig`。这样重试失败时不会误报上一次的烧录成功状态。

将现有 `commandPrefix` 计算属性改为以下形式，避免隐藏前缀控件后仍沿用其他芯片保存的前缀。启动、读取和重试均应使用这一属性。

```ts
const commandPrefix = computed(() =>
  chipId.value === "esp32s3" ? "" : resolveCommandPrefix(authConfig.value),
);
```

在处理 `failed` 和 `write_uncertain` 的位置，替换 S3 专有错误翻译分支。保留下方利用 `flashSucceeded` 和 `afterFlash` 区分“烧录成功，授权失败”的逻辑。

```ts
if (chipId.value === "esp32s3") {
  if (detail.includes("read_mac:"))
    detail = t("batchFlashAuth.staMissing");
  else if (detail.includes("S3:"))
    detail = t("batchFlashAuth.staFailed", { detail });
}
```

同步修改 `src/locales/zh-CN.json` 和 `src/locales/en.json` 的 `batchFlashAuth`。删除无引用的 `staHint`、`staMismatch`，保留 `staFailed`、`afterFlash`。应用下节补丁后，`staMissing` 只用于需要 MAC 的授权流程。

| 键 | 建议内容 |
|---|---|
| 中文 staMissing | 未能自动读取 Wi-Fi STA MAC，请检查串口连接并确认固件支持 read_mac。 |
| 英文 staMissing | Could not read the Wi-Fi STA MAC automatically. Check the serial connection and firmware support for read_mac. |

### 2.3 已授权旧板的“读取”和“全部读取”

配套补丁 [S3-read-uuid.patch](./S3-read-uuid.patch) 可单独应用于含手填框的 S3-AUTH-v1 工程，或在完成本指南其余修改后应用一次。它只调整只读结果，不能代替第 2.1、2.2 和 3 节的操作。将补丁复制到另一台电脑的 Tyutool 工程根目录，进入该目录执行以下命令。如果第一条报错，先核对当前版本和本地改动，避免部分应用。

```powershell
git apply --check .\S3-read-uuid.patch
if ($LASTEXITCODE -eq 0) { git apply .\S3-read-uuid.patch }
```

两个按钮共用 `handleReadProgress`。Rust 的只读探测会继续执行 `auth-read` 并标记占位 UUID。前端收到结果后按下表显示，串口恢复空闲。界面中的“已授权”表示读到了设备保存的有效格式 UUID，不代表已向云端验证。AuthKey 不传给前端。

| ESP32-S3 返回结果 | 界面显示 |
|---|---|
| 有 UUID，无 MAC | 绿色“已授权”、UUID、灰色“MAC 未读取”，不显示失败警告 |
| 有 UUID 和 MAC | 显示“已授权”、UUID 和实际 MAC |
| 明确返回占位 UUID | 显示“未授权” |
| 未解析到有效授权记录，也没有明确的占位值 | 显示“无法确认授权状态”，不据此判断设备空白 |
| 串口或协议失败 | 显示错误并清除旧结果；取消也清除旧结果 |

只读探测不会分配授权码，也不会改变批量写入授权的 MAC 要求。测试时可让同一串口先读新板再读旧板，核对旧板行不残留上一块板的 MAC。也应测试两个端口并行，其中一个失败时另一个仍显示已读出的 UUID。

## 3. Rust 后端只接受固件返回值

### 3.1 去掉手填参数，保留串口交接

在 `crates/tyutool-core/src/batch_slot.rs` 完成三处删除。

1. 删除 `BatchAuthStartConfig` 中的 `pub verified_sta: std::collections::HashMap<String, String>,` 和它上方紧邻的 `#[serde(default)]`。不要删除 `authorize_enabled` 的默认值。
2. 删除调用 `run_slot_session` 时的 `config.verified_sta.get(&port).map(String::as_str),`。保留 `verified`、`&allocator` 和后续参数。
3. 删除测试构造器中的 `verified_sta: Default::default(),`。同时全工程搜索是否有其他构造器。

在 `crates/tyutool-core/src/plugins/esp/common.rs` 中，仅移除专用于授权回退的 `VerifiedFlash.mac`、`let mut hardware_mac = None;`、`hardware_mac = info.mac_address;` 和构造器的 `mac: hardware_mac,`。保留 `VerifiedFlash.serial`、`flasher.device_info()`、容量日志、校验成功判断和串口移交。若其他功能也依赖硬件 MAC，保留其独立用途，不将其传入授权选址逻辑。

### 3.2 简化授权会话

以下修改位于 `crates/tyutool-core/src/authorize.rs`。V1 的 `SlotIdentity` 同时保存硬件地址、手填地址和 Excel 分配器。移除地址后仍须保留分配器的并发占用保护。

1. 从 `run_slot_session` 签名删除 `sta: Option<&str>,`。删除读取 `verified.as_ref().and_then(|v| v.mac.clone())` 的语句和创建 `SlotIdentity` 的代码。调用 `run_batch_auth_slot_with` 的第一个参数由 `id` 改成 `Some(excel)`。保留后面接管 `flash.serial`、设置授权波特率以及等待固件启动的闭包。
2. 删除 `SlotIdentity` 类型和紧邻的 derive。将 `run_batch_auth_slot_with` 的第一个形参 `id: SlotIdentity<'_>,` 换成下方声明。这样未启用 Excel 的构建也不依赖该类型。

```rust
#[cfg(feature = "excel")] excel: Option<&crate::batch_auth::ExcelRowAllocator>,
```

3. 普通入口和测试中原来传 `SlotIdentity::default(),` 的位置改传 `#[cfg(feature = "excel")] None,`。启用 Excel 的 S3 事务测试原来构造 `SlotIdentity { ... excel: Some(&excel) }` 的位置改传 `Some(&excel),`。
4. 将 `sess.select_mac(chip_id, &id, cancel)` 改为 `sess.select_mac(chip_id, cancel)`。保留取消检查、默认 MAC 检查和 Excel 占用。将原来的 `id.excel` 改为 `excel`。

```rust
#[cfg(feature = "excel")]
let _claim = excel
    .map(|excel| excel.claim(&mac))
    .transpose()
    .map_err(FlashError::Plugin)?;
```

### 3.3 移除旧固件回退

从 `select_mac` 签名删除 `id: &SlotIdentity<'_>,`。保留原来的 `self.mac_reply()`、重试、取消、断连处理和有效地址解析。找到重试循环后面的 `let checked = |value: Option<&str>|`，从这一行到原来的 `Ok(excel_mac(bytes))` 为止，替换为下面的代码。保留函数末尾的右花括号。

```rust
let bytes = cli.ok_or_else(|| {
    let reason = issue.unwrap_or(MacReply::Unsupported);
    fail(&format!("{reason:?}"))
})?;
if s3 {
    log::info!(
        "S3-AUTH-v2 slot={port} stage=selected source=cli mac=**:**:**:**:{:02X}:{:02X}",
        bytes[4], bytes[5]
    );
}
Ok(excel_mac(bytes))
```

上述片段沿用 V1 已有的 `cli`、`issue` 和 `fail`。保留 `fail` 的 `read_mac:` 错误前缀。成功路径调用 `excel_mac` 将地址标准化。失败路径在查找、分配或写入授权码前返回。不要把“未知命令”解释成“设备尚未授权”。如统一日志版本，仅把授权模块和 batch_slot 中的 S3-AUTH-v1 标记改为 S3-AUTH-v2，保留烧录模块的 S3-ACK-v1 标记。

**不要改动** `vendor/espflash` 的压缩写入超时、S3 的 MD5 校验、仅烧录路径、Excel 冲突处理、写后回读及取消后的不确定状态。无需修改授权表格式或把 MAC 写回主板。

## 4. 同步更新测试

- `src/features/batch-flash-auth/components/BatchAuthConfig.test.ts`：选 S3，启用烧录和授权，加入 COM3、COM4。确认能看到 Excel 路径，看不到按端口填写的 MAC 框和前缀控件。原有前缀测试明确选用普通 ESP32。
- `src/stores/batch-flash-auth.test.ts`：改写 `consumes each verified STA once` 用例。删除对 `staCheck` 的赋值和断言。断言 `batch_auth_start` 的 config 包含 `chipId: "esp32s3"`、固件路径和空 `commandPrefix`，并用 `expect(config).not.toHaveProperty("verifiedSta")` 检查实际参数。模拟烧录成功后返回 `read_mac: Unsupported`，断言授权失败、烧录成功提示和统计仍正确。
- `authorize.rs` 的 `exercise_s3`：原先多个成功用例依赖“未知命令后用手填地址”，必须改为返回有效地址。将 `no_sta`、`no_flash` 和手填冲突用例合并成 `unsupported`。保留无效地址、乱码、超时和断连。可按下面的方式确定模拟命令的响应次数。

```rust
let cli = !matches!(
    case,
    "unsupported" | "invalid" | "garbage" | "timeout" | "disconnect"
);
```

保留原有 `if cli || case == "disconnect" { 1 } else { 3 }`。在生成 read_mac 回包的 match 中去掉 `conflict` 分支，保留各类异常分支，将原来默认的未知命令回包改成以下两个分支。正常用例中的地址必须与测试常量 MAC 一致。

```rust
"unsupported" => "read_mac\r\nNo command or file name: read_mac\r\ntuya> \r\n",
_ => "mac: aa:bb:cc:dd:ee:fe\r\ntuya>\r\n",
```

- 不支持命令时断言 `lookup == 0`、`alloc == 0`、`writes == 0`，Excel 剩余数保持不变。授权预读失败的用例仍允许已经执行 MAC 查找。
- 将 `same_port_retry_requires_fresh_evidence_and_matching_board` 改为同一 COM 口依次模拟 A 板有效回包、无命令、B 板有效回包。每轮创建新会话并调用 `sess.select_mac("esp32s3", &cancel)`，预期依次为 A、错误、B。删除原来构造身份对象的代码。
- 检查全部 `run_batch_auth_slot_with`、`run_slot_session` 和 `select_mac` 调用点，避免漏改测试或特性开关。

## 5. 在 Windows 编译

在工程根目录使用 PowerShell。已有依赖且锁文件未变时，可跳过安装。下列命令逐条执行，前一步出错先处理该错误。

```powershell
pnpm install --frozen-lockfile
pnpm exec vitest run src/features/batch-flash-auth src/stores/batch-flash-auth.test.ts
cargo check -p tyutool-core --no-default-features
cargo test -p tyutool-core --features excel --lib
git diff --check
pnpm run build
pnpm run tauri:build --bundles nsis
```

此版本的 `src-tauri/tauri.conf.json` 中 `beforeBuildCommand` 为空。先执行前端构建，避免安装包仍嵌入上次的界面。查找新安装包时核对时间，版本号可能仍是 3.2.10。

```powershell
$target = (cargo metadata --no-deps --format-version 1 | ConvertFrom-Json).target_directory
Get-ChildItem -LiteralPath $target -Recurse -Filter '*-setup.exe' |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 3 FullName, LastWriteTime
```

## 6. 实板验收

1. 使用测试板、可用于测试的固件和专用授权码。选择与该板对应的 ESP32-S3 固件。重烧可能覆盖配置，复制授权表不会复制可使用的授权额度。
2. 烧录支持新命令的 Petoi 固件后，可先在串口调试中以 115200 发送 `read_mac` 加回车，预期回复类似 `mac: 24:58:7c:12:34:56`。关闭串口调试释放端口，再进入批量烧录授权。
3. 按下表验证。先做只读和失败路径测试，再用测试码验证实际写入。

| 场景 | 预期 |
|---|---|
| S3 只烧录 | 无需 Excel 或 MAC，保留原有写入和 MD5 校验 |
| S3 只读取 | 旧固件读到 UUID 时显示“已授权”和“MAC 未读取”，不能出现读取失败或要求填写 MAC |
| 旧固件不支持 read_mac | 授权失败，提示检查固件和串口，不出现手填框，Excel 未新增占用 |
| 先烧录再授权 | 烧录成功后自动获取 STA MAC，按 MAC 绑定 Excel 行，写入并回读验证 |
| 仅授权、失败重试、同 COM 换板 | 每次重新读取，不沿用上次地址 |
| 已授权设备选择跳过 | 不覆盖原凭据，不额外分配新码 |
| 两个串口并行 | 地址和授权行一一对应，单端口读取失败不影响其他端口 |
| 普通 ESP32 及其他芯片 | 原有选项、前缀设置和默认 MAC 检查仍有效 |

若仍看到手填框，先核对启动的程序路径和前端构建时间。若收到 `Failed to get MAC address.`，说明固件识别了命令但获取 STA 地址失败，应检查 Wi-Fi 初始化状态。若返回 `No command`，核对实际烧录的 BIN 是否包含 `read_mac`。不要通过跳过 MAC 检查或自动覆盖授权来处理。

## 对照源码

- [Tyutool 官方 v3.2.10 批量授权实现](https://github.com/tuya/tyutool/blob/v3.2.10/crates/tyutool-core/src/authorize.rs#L1668-L1736)
- [官方 v3.2.10 批量芯片列表](https://github.com/tuya/tyutool/blob/v3.2.10/src/features/batch-flash-auth/types.ts#L5-L18)
- [TuyaOpen 官方 read_mac 实现](https://github.com/tuya/TuyaOpen/blob/606fd126ba3a12c374bd951316f2bd250f7a8b07/src/system/authorize/tuya_authorize.c#L516-L536)

本指南根据 S3-AUTH-v1 补丁和对应源码编写。代码片段用于修改已有函数，完整编译、单元测试和实板验收由目标 Windows 开发机执行。
