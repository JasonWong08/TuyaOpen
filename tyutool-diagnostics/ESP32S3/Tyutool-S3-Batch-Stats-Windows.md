# Tyutool 3.2.10｜修复联合烧录漏计和读取后批次归零

适用于 Windows 上已经能为 Petoi AI Core（ESP32-S3）完成“先烧录，再授权”的自编译工程。文档可单独使用。所有路径都相对 **Tyutool 工程根目录**，不是 TuyaOpen 固件目录。按函数名定位，V1、V2 和本地修改版的行号可能不同。

## 1. 修复目标

用一块板、从零累计开始，完成联合任务后应看到：

| 时点 | 烧录累计（总计 / 成功 / 失败） | 授权累计（总计 / 成功 / 失败） | 本次批次（进行中 / 成功 / 失败） |
|---|---|---|---|
| 已完成烧录，正在授权 | 1 / 1 / 0 | 0 / 0 / 0 | 1 / 0 / 0 |
| 授权成功 | 1 / 1 / 0 | 1 / 1 / 0 | 0 / 1 / 0 |
| 点击“读取”或“全部读取”后 | 1 / 1 / 0 | 1 / 1 / 0 | 0 / 1 / 0 |

此时 COM105 行可以是“空闲”，仍可显示“已授权”和 UUID。顶部横幅、批次卡片和归档都应保留这次成功结果。**累计按各阶段计数，批次按设备计数**，同一台板完成两个阶段只算一台成功。历史记录无法仅凭授权累计反推烧录次数，不自动补数。

### 1.1 三个统计区域分别计什么

**烧录累计的单位是台次。** 一批给 10 台设备各烧录一次，8 台成功、2 台失败，烧录总计就增加 10，成功增加 8，失败增加 2。批次只执行了一轮，但产生了 10 次烧录结果。若此前已有 30 次烧录记录，完成后总计为 40。

| 界面区域 | 计数单位 | 统计范围与重置时机 |
|---|---|---|
| 烧录累计 | 每台设备每次烧录的结果 | 从上次重置烧录累计起跨批次累加，重启软件后保留 |
| 授权累计 | 每台设备每次授权阶段的结果 | 从上次重置授权累计起跨批次累加，重启软件后保留 |
| 本次批次 | 本轮参与任务的设备数，按串口槽位统计 | 每台设备只显示一个当前状态或最终结果。批次完成后保留到下一批开始，重启软件后可清空 |

两项累计分别重置，互不影响。重置累计也不清除本批次结果。对烧录和授权分别计算：

- **总计 = 成功次数 + 失败次数**。操作进行中先显示在“本次批次”，收到该阶段的成功或失败结果后再累计。
- **成功率 = 成功次数 ÷ 总计 × 100%**。总计为 0 时显示“—”。下面的示例保留一位小数。

同一块板分三次烧录，累计增加 3。若只想知道本轮烧录了多少台，应看本轮烧录总计的增量，并确认本轮每台只烧录一次。仅授权的设备也会出现在“本次批次”中。需要统计不重复的生产主板数量时，应另行按设备标识去重。

### 1.2 连续三个批次的示例

假设两项累计均从零开始，期间没有重置、跳过或取消。

| 批次 | 操作 | 参与设备 | 烧录成功 | 烧录失败 | 授权成功 | 授权失败 |
|---|---|---:|---:|---:|---:|---:|
| 第一批 | 先烧录，再授权 | 5 | 5 | 0 | 5 | 0 |
| 第二批 | 先烧录，再授权 | 8 | 7 | 1 | 6 | 1 |
| 第三批 | 仅烧录 | 10 | 9 | 1 | 0 | 0 |

第二批有 1 台烧录失败，未进入授权阶段，所以只有 7 次授权结果。另有 1 台烧录成功、授权失败，该台分别贡献 1 次烧录成功和 1 次授权失败。第二批最终为 6 台成功、2 台失败。

第三批结束后，三个区域应分别显示：

| 烧录累计 | 授权累计 | 本次批次（第三批） |
|---|---|---|
| 总计 **23**，成功 21，失败 2，成功率 91.3% | 总计 **12**，成功 11，失败 1，成功率 91.7% | 进行中 0，成功 **9**，失败 1 |

### 1.3 重试、重复事件与只读操作

- **实际重试要累计。** 接第 1.1 节的 10 台示例，批次结束后只重试失败的 2 台，若两台都成功，则这两轮合计烧录 12 次、成功 10 次、失败 2 次。原失败记录保留。重试这一批显示成功 2 台、失败 0 台。
- **重复通知只计一次。** 同一次任务的进度更新、分段写入、校验和重复完成通知都不增加额外台次。联合模式下，烧录成功后即使授权失败，烧录成功也要保留。
- **未执行的阶段不计。** 仅选择固件、连接串口、点击“读取”或“全部读取”均不增加累计。仅授权不增加烧录累计，烧录失败后未进入授权也不增加授权累计。普通取消、跳过、授权码耗尽及写入后取消的处理见第 2.4 节。

### 1.4 先定位文件

| 文件 | 修改位置 |
|---|---|
| `src/stores/batch-flash-auth.ts` | 统计、事件处理、批次结束和重试 |
| `src/features/batch-flash-auth/components/BatchFlashAuthDashboard.vue` | 仅替换“本次批次”的三个绑定 |
| `src/stores/batch-flash-auth.test.ts` | 改掉旧断言，新增回归测试 |

无需修改 Rust、串口协议、MAC 获取、Excel 绑定、固件或安装包版本号。保留旧板没有 MAC 仍能显示有效 UUID 的逻辑。先保存本地修改或备份工程，再进行下列编辑。

## 2. 修复烧录累计

### 2.1 找到正确的事件入口

在 `ensureListener()` 中确认事件路由。联合任务走 `batch-auth-progress → handleAuthProgress()`。其中 `step === "flashing"` 的嵌套事件 `e.kind === "done" && "ok" in e.result` 表示烧录完成。外层 `step === "done"` 表示授权完成。另一个 `handleFlashProgress()` 属于独立的 `batch-flash-progress`，只改它无法解决本例。

旧逻辑只在关闭授权的 else 分支中给烧录成功加一。原测试在联合模式收到烧录成功事件后断言 `expect(store.cumulativeStats.flash.total).toBe(0)`，记录了这个旧行为。按台次统计时，若初始值为 0，此时烧录总计应为 **1**，尚未结束的授权阶段总计仍为 **0**。第 4 节说明如何区分这条需要修改的断言与仅收到授权事件时应保留的零值断言。

修复时把计数移至两个分支共用的成功入口，删除原 else 内的重复计数。不能在授权成功时推算烧录成功，否则会漏掉烧录成功后授权失败的设备，也会误计仅授权任务。

### 2.2 每次任务按串口记录阶段

在 `defineStore(..., () => { ... })` 内、`cumulativeStats` 之后添加以下代码。使用提交给 Rust 的配置，避免依赖事后切换的界面开关。这里的 Map 只用于事件处理，无需持久化。

```ts
type Attempt = {
  mode: BatchOpMode;
  flashDone: boolean;
  finished: boolean;
};

const attempts = new Map<string, Attempt>();

function beginAttempts(ports: string[], config: BatchAuthStartConfig) {
  const mode: BatchOpMode = !config.authorizeEnabled
    ? "flash-only"
    : config.firmwarePath
      ? "flash-then-auth"
      : "auth-only";
  for (const port of ports) {
    attempts.set(port, { mode, flashDone: false, finished: false });
    // 如果已有 resetFlashStatus 或 takeSta 负责复位，此行可省略。
    updateSlot(port, { flashSucceeded: false });
  }
}

function countPhase(phase: "flash" | "auth", result: "success" | "fail") {
  const stats = cumulativeStats.value[phase];
  stats.total++;
  stats[result]++;
  scheduleSaveStats();
}
```

若项目尚无 `BatchSlotState.flashSucceeded` 字段，省去上面的 `updateSlot` 和下文对该字段的写入，计数只依赖 `attempt.flashDone`。保留原来的错误提示逻辑。

- 在 `startAuth()` 的 `await invoke("batch_auth_start", ...)` **之前**调用 `beginAttempts(acquiredPorts, config)`。只对实际拿到的串口初始化。
- 在 `retryPort(port)` 对应 invoke 之前调用 `beginAttempts([port], config)`，不得清空其他并行端口。批量重试如果复用 `startAuth()`，不重复初始化。
- 保留原来的 `captureRunConfig(config)`。在 store 的 `cleanup()` 中清理 `attempts`。不要在只读操作、重新扫描或批次完成时立即清除去重标记。
- 若本地 `retryFailed()` 先将失败行置为空闲再调用 `startBatch()`，检查 `startAuth()` 是否会同时重置以前成功的行。建议将失败端口列表作为参数传入 `startAuth(retryPorts?: ReadonlySet<string>)`，在重置候选行和生成 `idlePorts` 两处均增加 `!retryPorts || retryPorts.has(s.port)` 条件。保持隔离设备过滤。否则“重试失败”可能再次烧录已成功的板，计数也会增加。

### 2.3 修改 handleAuthProgress

保留 `const { port, step } = ev` 和串口存在性检查。紧接着插入以下代码。生产入口必须在发起任务前调用 `beginAttempts`。旧单元测试直接注入事件，允许首次事件建立记录。

```ts
let attempt = attempts.get(port);
if (!attempt) {
  attempt = {
    mode: findSlot(port)?.status === "authorizing" ? "auth-only" : opMode.value,
    flashDone: false,
    finished: false,
  };
  attempts.set(port, attempt);
}
if (attempt.finished) return;
if (step === "flashing" && attempt.flashDone) return;
```

在 `step === "flashing" && ev.event` 分支，保留百分比和阶段处理。将原有嵌套烧录成功分支整体改成：

```ts
} else if (e.kind === "done" && "ok" in e.result) {
  if (attempt.mode === "auth-only") return;
  attempt.flashDone = true;
  countPhase("flash", "success");

  if (attempt.mode === "flash-then-auth") {
    updateSlot(port, {
      flashSucceeded: true,
      status: "reading_mac",
      progress: 0,
      currentPhase: "reading_mac",
    });
    // 联合模式此处不能释放端口或结束批次。
  } else {
    attempt.finished = true;
    updateSlot(port, {
      status: "done",
      progress: 100,
      currentPhase: "",
      readError: undefined,
      mac: undefined,
      authUuid: undefined,
      isAuthorized: undefined,
    });
    releasePortIfClaimed(port);
    checkBatchCompletion();
  }
}
```

注意 Rust 可能先发出嵌套的烧录错误，再发外层 `failed`。保留当前机制，嵌套错误和取消先不累计，等待外层终态。不要在两个层次都加一。

### 2.4 授权终态和失败归属

在上述入口去重之后、原有 `if (step === "reading_mac")` 之前，为外层终态设置一次性标记：

```ts
if (
  step === "done" || step === "failed" || step === "write_uncertain" ||
  step === "cancelled_after_write" || step === "default_mac" ||
  step === "skipped" || step === "no_code" || step === "cancelled"
) {
  attempt.finished = true;
}
```

在各原有分支中只替换累计语句，保留状态、错误翻译、隔离标记、端口释放、`checkBatchCompletion()` 和归档处理。计数必须早于完成检查，确保归档包含最新累计。

| 外层 step | 替换规则 |
|---|---|
| `done` | 用 `countPhase("auth", "success")` 替换原授权成功计数；不再给烧录加一 |
| `failed`、`write_uncertain` | 将按 `authorizeEnabled.value` 选择 `failStats` 的整段替换为下方代码 |
| `cancelled_after_write`、`default_mac` | 用 `countPhase("auth", "fail")` 替换原授权失败累计，保留隔离和告警 |
| `skipped`、`no_code`、普通 `cancelled` | 沿用原累计口径，不新增授权成功或失败。已完成的烧录不撤销。批次中 `no_code` 沿用横幅的失败口径 |

```ts
const failedDuringFlash =
  step === "failed" &&
  attempt.mode !== "auth-only" &&
  !attempt.flashDone;
countPhase(failedDuringFlash ? "flash" : "auth", "fail");
```

`countPhase` 已调用 `scheduleSaveStats()`，移除这些分支原来重复的延迟保存调用，保留批次结束的 `flushSaveStats()`。不要改动独立 `handleFlashProgress()` 的已有累计逻辑。若本地版本将同一任务同时转发给两套监听器，先消除重复转发。

**边界说明。** 上述失败分类适用于正常的烧录和授权阶段事件。若后端在任何烧录事件之前就返回了明确的 Excel 或参数校验错误，应作为启动错误单独显示，不增加硬件阶段累计。可在收到首个 `flashing` 时记录 `flashStarted`，据此区分前置校验失败。由 `failPortsOnStartError()` 处理的 invoke 拒绝不要再计一次。前端按端口去重无法区分同一端口重试后才迟到的上一轮事件；若日志证实跨轮乱序，后续需让后端回传任务 ID。

## 3. 让“本次批次”在任务完成后保持不变

### 3.1 保留实时状态，只给仪表盘增加快照

`currentStats` 从 `slots` 实时计算。读取结束时 `handleReadProgress()` 把串口恢复为 `idle`，因此实时的 done 数量变为 0。顶部横幅在 `checkBatchCompletion()` 中已经保存，仍显示“1 台全部成功”。不要让读取操作把状态强行改回 done，也不要直接冻结 `currentStats`，因为 `isBusy`、按钮禁用和串口占用仍依赖它。

在 `currentStats` 后面、`isBusy` 前面增加：

```ts
type BatchCounts = {
  active: number;
  done: number;
  failed: number;
  skipped: number;
};

const completedBatchStats = ref<BatchCounts | null>(null);

function countBatchSlots(rows: BatchSlotState[]): BatchCounts {
  return {
    active: rows.filter((s) =>
      s.status !== "reading" && ACTIVE_STATUSES.includes(s.status),
    ).length,
    done: rows.filter((s) => s.status === "done").length,
    failed: rows.filter((s) =>
      s.status === "failed" || s.status === "no_code",
    ).length,
    skipped: rows.filter((s) => s.status === "skipped").length,
  };
}

const dashboardStats = computed<BatchCounts>(() => {
  if (completedBatchStats.value) return completedBatchStats.value;
  const ports = new Set(currentBatchPorts.value);
  return countBatchSlots(slots.value.filter((s) => ports.has(s.port)));
});
```

在 store 最后的 `return { ... }` 中保留 `currentStats,`，在旁边增加 `dashboardStats,`。不要移除 `ACTIVE_STATUSES` 中的 `reading`。只读时仍需锁定串口，只是不计入仪表盘的批量进行数。

### 3.2 完成时采用与横幅相同的端口范围

在 `checkBatchCompletion()` 中保留已有的防重复判断、`batchPortSet` 和 `batchSlots`。找到从 `const done = batchSlots.filter(...)` 到 `const skipped = ...` 的三项统计，替换为：

```ts
const counts = countBatchSlots(batchSlots);
const { done, failed, skipped } = counts;
completedBatchStats.value = { ...counts, active: 0 };
```

接下来的 `batchEndTime.value = Date.now()`、横幅、`flushSaveStats()`、`completedArchive` 及 Excel 刷新原样保留。快照是四个数字，不要保存可变的槽位对象引用。若存在“一个端口已结束、其他端口仍运行”的情形，建议在本批次运行中禁止对参批端口另行读取，或单独记录各端口终态；否则批次结束前的只读操作仍可能冲掉该行结果。

### 3.3 新批次和重试的快照生命周期

- **全部开始 / 批量重试**：在 `startAuth()` 的所有启动条件通过、拿到非空的 `acquiredPorts` 后，一起设置 `currentBatchPorts.value = [...acquiredPorts]`、`completedBatchStats.value = null`、`batchStartTime.value = Date.now()`、`batchEndTime.value = null`、`completionBanner.value = null`。把原函数顶部已有的批次初始化、归档清理移到此处，避免重复初始化。若未获得任何端口，直接提示端口忙并返回，不要用空端口列表调用完成检查覆盖上一批。保留启动前的忙闲互斥。
- **单口重试**：本指南采用“上一批已结束后重试视为新的一批”这一口径。将 `retryPort()` 中原来在申请端口前就清空结束时间和归档的语句移至申请成功后。申请失败时保留原快照。成功后在更新为活动状态之前执行下方代码。若已有其他端口运行，只将重试端口并入当前批次，不得重置其余端口或整批计时。
- **保留结果**：不要在 `handleReadProgress()`、`readAll()`、热插拔、自动分配、关闭横幅、重置累计或归档时清空快照。快照只在当前应用会话中保留。无需改动已有累计持久化格式。

```ts
if (batchEndTime.value !== null || batchStartTime.value === null) {
  currentBatchPorts.value = [port];
  completedBatchStats.value = null;
  batchStartTime.value = Date.now();
  batchEndTime.value = null;
  completionBanner.value = null;
  completedArchive.value = null;
  runConfig = null;
  archiveStatus.value = "idle";
  archiveError.value = "";
  lastArchivePath.value = "";
} else if (!currentBatchPorts.value.includes(port)) {
  currentBatchPorts.value.push(port);
}
```

### 3.4 只替换仪表盘绑定

在 `src/features/batch-flash-auth/components/BatchFlashAuthDashboard.vue` 搜索以下三处。Pinia 在模板中会自动解包，不要加 `.value`。

| 原表达式 | 新表达式 |
|---|---|
| `store.currentStats.active` | `store.dashboardStats.active` |
| `store.currentStats.done` | `store.dashboardStats.done` |
| `store.currentStats.failed` | `store.dashboardStats.failed` |

两张累计卡片继续读取 `store.cumulativeStats.flash` 和 `store.cumulativeStats.auth`。计时器仍使用 `batchStartTime` 和 `batchEndTime`。不要全工程替换 `currentStats`，尤其保留工具栏和忙闲判断原有引用。

## 4. 修改自动化测试

在 `src/stores/batch-flash-auth.test.ts` 搜索测试名称，不要全局替换所有 `toBe(0)`。

1. 找到 `flashing done event still transitions to reading_mac when authorization is enabled`。保留进入 `reading_mac` 的断言，改为验证 `flash` 等于 `{ total: 1, success: 1, fail: 0 }`，此时 `auth.total` 为 0。
2. 保留 `done step: flash cumulative NOT incremented (only auth counter goes up)`。它只注入外层授权完成事件，不能凭一次授权成功补算烧录。
3. 若自编译版已有烧录后授权失败测试，增加 `flash.success === 1`、`flash.fail === 0` 和 `auth.fail === 1` 的断言。保留旧固件读取、仅烧录、取消隔离和并发测试。
4. 在已有 `beforeEach(() => setActivePinia(createPinia()))` 的测试组内加入以下主回归用例。该文件已有 `useBatchFlashAuthStore` 和 Vitest 导入。

```ts
it("counts flash and auth once and preserves the completed batch after read", () => {
  const store = useBatchFlashAuthStore();
  store.chipId = "esp32s3";
  store.flashFirmware = true;
  store.authorizeEnabled = true;
  store.firmwarePath = "/test.bin";
  const port = "COM105";
  store.addPorts([port]);
  store.currentBatchPorts = [port];
  store.batchStartTime = Date.now();
  store.slots[0].status = "flashing";

  const flashed = {
    port, step: "flashing",
    event: { kind: "done", result: { ok: { elapsed_secs: 1 } } },
  } as const;
  store.handleAuthProgress(flashed);
  store.handleAuthProgress(flashed);
  expect(store.slots[0].status).toBe("reading_mac");
  expect(store.cumulativeStats.auth.total).toBe(0);
  expect(store.dashboardStats.active).toBe(1);

  store.handleAuthProgress({ port, step: "done" });
  store.handleAuthProgress({ port, step: "done" });
  const end = store.batchEndTime;
  expect(end).not.toBeNull();
  const expected = { active: 0, done: 1, failed: 0, skipped: 0 };
  expect(store.dashboardStats).toEqual(expected);
  expect(store.completionBanner).toEqual({ kind: "all-success", count: 1 });

  store.handleReadProgress({ port, step: "done", uuid: "12345678901234567890" });
  expect(store.slots[0].status).toBe("idle");
  expect(store.currentStats.done).toBe(0);
  expect(store.dashboardStats).toEqual(expected);
  expect(store.batchEndTime).toBe(end);
  expect(store.cumulativeStats.flash).toEqual({ total: 1, success: 1, fail: 0 });
  expect(store.cumulativeStats.auth).toEqual({ total: 1, success: 1, fail: 0 });
  store.cleanup();
});
```

## 5. Windows 测试、构建和打包

在实际 Tyutool 工程根目录使用 PowerShell。已安装依赖且锁文件未变可跳过第一条。逐条执行，遇到错误先停止并排查。当前自编译基线的 `beforeBuildCommand` 为空，应先重建前端，避免旧页面被打入安装包。

```powershell
pnpm install --frozen-lockfile
pnpm exec vitest run src/stores/batch-flash-auth.test.ts src/features/batch-flash-auth
git diff --check
pnpm run build
pnpm run tauri:build --bundles nsis
```

若工程由 ZIP 解压且没有 Git 历史，只跳过 `git diff --check`。可用下面的命令核对安装包生成时间。

```powershell
$target = (cargo metadata --no-deps --format-version 1 | ConvertFrom-Json).target_directory
Get-ChildItem -LiteralPath $target -Recurse -Filter '*-setup.exe' |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 3 FullName, LastWriteTime
```

## 6. 验收清单

使用测试工程或记录现有累计基线，按增量核对，无需清空历史数据。失败和重复事件优先用模拟测试，避免消耗授权码。实板写入仅使用测试板和测试授权码。

| 操作 | 烧录累计增量 | 授权累计增量 | 本批结果 |
|---|---|---|---|
| 仅烧录成功 | 成功 1 | 0 | 成功 1 |
| 仅授权成功 | 0 | 成功 1 | 成功 1 |
| 联合模式全部成功 | 成功 1 | 成功 1 | 成功 1 |
| 烧录阶段失败，未进入授权 | 失败 1 | 0 | 失败 1 |
| 烧录成功，读 MAC 或写授权失败 | 成功 1 | 失败 1 | 失败 1 |
| 烧录成功，已授权而跳过 | 成功 1 | 0 | 跳过 1，不冒充成功 |
| 两板并行，一台全成功，另一台烧录后授权失败 | 成功 2 | 成功 1、失败 1 | 成功 1、失败 1 |
| 完成后单读、全部读取、拔板、重新扫描 | 0 | 0 | 完成结果和耗时不变 |
| 完成后仅重试一块失败板，联合成功 | 成功 1 | 成功 1 | 新批次成功 1，其他板未重新烧录 |
| 同一轮重复发送成功或失败终态 | 不重复 | 不重复 | 不重复 |
| 按第 1.2 节连续执行三批 | 总计 23，成功 21，失败 2 | 总计 12，成功 11，失败 1 | 只显示第三批成功 9、失败 1 |
| 单独重置烧录累计 | 总计、成功、失败归零 | 不变 | 不变 |
| 重启软件 | 已保存累计不变 | 已保存累计不变 | 会话快照可清空 |

最终核对两个累计卡片分别满足“总计 = 成功 + 失败”，横幅和本次批次成功数一致。完成后立即读取旧板，UUID 仍正常显示，串口行恢复空闲，不能把上一批成功数清零。

本文是针对现有前端事件结构的修改说明，未在目标电脑完成项目编译、打包和实板验收。
