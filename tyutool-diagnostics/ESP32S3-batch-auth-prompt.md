# Windows 开发任务｜tyutool 3.2.10 ESP32-S3 批量授权修复

请作为负责 Rust、Tauri 和 ESP32-S3 量产工具的资深工程师，在这台 Windows 电脑上直接完成以下任务。先读工程各层 AGENTS.md 和现有改动，给出简短计划，然后实施、测试、构建 Windows x64 NSIS 安装包并提交交付说明。无需等我逐步确认。保留用户改动，不自动提交或推送。没有硬件时完成软件部分并明确列出待测项。

## 1. 先确认上次修复仍在

优先检查上次构建目录 D:\Projects\tyutool，以实际工作区为准。先记录 git status、HEAD（若有）、现有 diff 和依赖来源，保存可恢复的基线。随附 tyutool-ESP32S3-Windows-kit.zip 是上次增量补丁和指南，不是完整工程。已检查的 tyutool-3.2.10-esp32s3-source.zip 仍关闭 verify 且不含 vendor/espflash，不能直接当作修复后的基线。

- 阅读旧包内 tyutool-ESP32S3-Windows.md，核对 01-timeout.patch、esp-error-chain.patch、02-core.patch。已有改动按功能核对，不重复打补丁。只有缺失时才按指南恢复，冲突逐项合并。保留 Cargo.toml 本地覆盖、Cargo.lock 及完整 vendor/espflash。
- 在工作区根目录执行 cargo tree --locked -p tyutool-core -i espflash，确认实际使用工程内 vendor/espflash 4.7.0。保留 S3 Stub 压缩写入的前块超时预算、块序号及耗时日志、容量自动探测、错误链、复位前 MD5 校验和 S3-ACK-v1 标记。禁止为绕过错误关闭校验、强制容量或修改分区表。记录修复前测试结果，区分已有失败。

## 2. 复现依据与范围

见随附日志节选。COM105、ESP32-S3、your_chat_bot_QIO_1.0.0.bin、烧录设置 921600、授权 115200、空命令前缀、Kv、冲突策略 Skip。19:09:38 verified_bytes=15900844 md5=ok。自然启动等待超时后，串口探测仍返回 tuya>。sys_log_enable 被判为 no_command，进入 Old。read_mac 三次均有 51 字节响应却无可解析 MAC，最终 Failed to read MAC address，Excel used=0 remaining=2。另一次只读探测 mac=None、has_auth=true，后者在过滤占位 UUID 前记录，不证明已有效授权。

实际 BIN 中有 auth-read、tuya> 和 No command or file name，未检出 read_mac、sys_log_enable。现有日志没有 read_mac 原始回包，禁止把响应字节数当作命令不支持的判据。重点解决旧固件缺少命令的问题，沿用现有启动等待、固件识别和串口参数。只改 tyutool，不改 TuyaOpen 或客户 BIN。

## 3. 实施方案二

1. 追踪 src-tauri/src/batch.rs → crates/tyutool-core/src/batch_slot.rs 的 run_batch_slot → run_job / registry.rs → plugins/esp/common.rs 的 run_esp、run_flash → authorize.rs 的 run_batch_auth_slot。检查 Old、New、独立读取及全部调用方。旧源码 Old 分支约 2349–2365 行在 find_by_mac、auth_read_precheck、allocate_row 之前因缺少 MAC 返回错误。按符号定位，以本机源码为准。
2. 对 ESP32-S3 的“先烧录再授权”，复用本次 Flasher 连接和已有 device_info()，查看本地 espflash 4.7.0 确认 MAC 字段、类型、读取来源和字节序。优先使用现成接口，不解析日志或界面文本，不另启 esptool，不重复打开占用中的 COM 口。核实工厂基础 MAC 与目标固件 Wi-Fi STA MAC 的映射，排除自定义地址或接口差异。用已知设备对照验证，记录依据。无法确认等价时禁止自动绑定。
3. 将可选硬件 MAC 作为结构化数据传给当前批次当前槽位的授权函数。优先采用内部返回值或任务私有上下文，保留现有公共 API、事件契约及其他插件行为。仅在同一次烧录成功且校验通过后允许使用。按任务和物理设备绑定，禁止使用按 COM 号长期缓存的全局表。取消、重试、失败、结束及时丢弃。断开、换板、端口重用或重枚举后无法确认同一设备时停止兜底。元数据缺失本身不能使原本可成功的单独烧录失败。
4. 保留原有 read_mac 优先顺序、命令前缀和重试策略。把结果区分为有效地址、明确不支持、超时/断连、乱码、无效地址等。仅对本次 S3 联合任务，固件 CLI 可通信且 read_mac 明确返回未知命令时，才自动使用已核实的硬件 MAC。识别回显、换行、提示符和 No command or file name，不能只看 sys_log_enable 的结果。其他不确定响应给出可定位的错误。Old 和 New 复用同一选择与校验逻辑，维持已有正常路径。
5. 两个来源按 6 字节比较，沿用 Excel 的规范格式和已有 is_default_mac 判断，拒绝全零、全 FF、组播及畸形地址。两者有效但不一致时停止并提示核对，不静默选边。只有 CLI 有效时保持原行为。无可靠 MAC 时在查找、分配和写入前退出，禁止伪造地址、以串口号代替 MAC 或跳过唯一性检查。
6. 选择 MAC 后复用现有 Excel 加锁、按 MAC 查找、授权预读、占位 UUID 判断、Skip/Overwrite、分配、写入和回读验证。保留已完成、跳过、取消及写入结果不确定的状态语义。不得因兜底而覆盖已有凭据或重复消耗授权码。发现预读通信异常时不得把异常当作空白设备直接写入。
7. 对“仅授权”和“读取”保留现有 CLI 能力。没有本次烧录上下文时禁止使用历史 MAC。读取仍可展示原有授权状态。旧固件无法获取 MAC 时明确引导使用“先烧录再授权”并说明重烧影响，不自动重烧或进入下载模式。独立 ROM 探测如需复位，列为后续可选功能。
8. 增加 S3-AUTH-v1 诊断日志，包含槽位、端口、固件类型、命令结果类别、MAC 来源、校验和失败阶段。只显示脱敏 MAC，禁止记录完整 UUID、AuthKey、授权命令或含密钥的原始回包。检查相关已有日志。界面区分“烧录成功，授权失败”和实际烧录失败，保持批次整体失败及计数正确，兼顾国际化。

## 4. 自动测试和 Windows 构建

优先用现有 mock 串口、模拟硬件信息及临时 Excel 测试。先写能复现原错误的回归用例，再验证以下场景。断言实际调用次数、Excel 状态及最终事件，不能只验证返回值。

| 场景 | 预期 |
|---|---|
| Old 返回未知命令，S3 硬件 MAC 可信，设备空白 | 只分配和写入一次，回读一致才完成 |
| CLI 正常，硬件地址一致或缺失 | 原流程成功，兼容大小写与已有地址格式 |
| 双来源冲突、地址非法、无来源、串口断开或乱码 | 明确报错，零分配、零写入 |
| 已授权、占位 UUID、Skip、Overwrite、授权码耗尽、回读不一致 | 按各自策略处理，无误报成功或重复分配 |
| 多端口交错、同 MAC 重入、同 COM 换板、取消后重试 | 无串槽或旧值复用，写入后取消保留不确定状态 |
| 烧录或 MD5 失败、仅烧录、仅读取、仅授权、非 S3 | 失败不进入授权，其他模式无回归 |

按照本机仓库说明和旧指南运行以下命令。PowerShell 每一步检查退出码，失败先诊断。若本地 Tauri 配置不存在，按旧指南创建仅关闭本地 updater 产物的配置，不覆盖已有配置。

```powershell
cargo tree --locked -p tyutool-core -i espflash
cargo fmt --all -- --check
cargo test --locked -p tyutool-core --features zip,excel,mock-chip,record-io,download
pnpm.cmd install --frozen-lockfile
pnpm.cmd run check:tauri-versions
pnpm.cmd run build
pnpm.cmd exec tauri build --bundles nsis --config src-tauri/tauri.local.conf.json
```

补跑实际改动涉及的 Tauri、前端及其他调用方检查。核对安装包为本次新生成，记录路径、时间、版本和 SHA256。

## 5. 真机验收和交付

仅用明确授权的测试板、测试固件和专用测试码。不要自动重烧生产板或使用生产授权表。先用独立可信方式核对同板 Wi-Fi STA MAC，再测试原 BIN 和上述联合配置。检查 S3-ACK-v1、md5=ok、S3-AUTH-v1、Excel 绑定和授权回读。使用空白测试板验证首次写入，随后不重烧核对持久化，验证已有授权的 Skip 行为。条件允许时再测两板并行与换板。无板或无测试码时明确标注未验证，提供具体步骤及预期日志。

最终用中文交付根因、基线核对结果、修改文件、MAC 来源与适用边界、测试记录、安装包及哈希、仅包含本次授权修复的增量补丁、部署与回滚步骤。回滚到上次烧录已通过的版本，保留已消耗授权码和真实 Excel 状态，不用旧表覆盖新记录。明确区分自动测试通过、构建成功和真机验收通过。
