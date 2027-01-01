# 起身戳刺（Getup Thrust）误触发 — 诊断说明

## 一、现象与结论

- **现象**：猎人从倒地起身时，主观上没按 Y/X/A/B（可能只按着 R 和左摇杆），却触发了**戳刺**（A 键突刺），随后被怪物打空血。
- **关键区分**（用户已确认）：
  - **戳刺** = A 键 = `source 105` = `native_action 4` = 命令 `32`
  - **气刃突刺** = R+X = `W_THRUST` = 命令 `53`，与戳刺是完全不同的招式。

## 二、待验证的根因假设（仅假设，未改动模组）

MHGU 原生的输入系统会缓冲"倒地前按过的 A 键"（例如倒地前刚打了一发戳刺/袈裟斩）。起身瞬间，GU 原生可能把这个缓冲重放为**起身突刺**（同样是 `native_action 4`）。

而 mod 在 `world_request()` 里拦截 `action==4` 请求时，只在 `source==1`（**收刀**站立）分支拦截：

```c
if(source==1 && attack && (action==0 || action==4 || action==8) && ...) return 1;
```

当猎人处于**拔刀**状态（`source==101` 站立、或倒地起身时 `source==0`）时，这条拦截不生效，于是 GU 原生可能把缓冲的 A 键重放成了起身突刺——表现为"我没按 A 却戳刺了"。

## 三、本次修改内容（诊断日志 + 消抖）

经 `world_raw_pad` 已确认：A 键是独立硬件信号（不是 Y/B 误映射），根因是「A 键超短误触被输入缓冲放大成戳刺」。本版在保留诊断日志的基础上，加入**消抖（debounce）**。

### 1. `c/world_adapter.inc` — 戳刺诊断 + 消抖

```c
if(action==4){
    const WCommands *c=&world.controls.commands;
    unsigned a32=(w_command_has(c->raw,32))|(w_command_has(c->observed,32)<<1)|
        (w_command_has(c->buffered,32)<<2)|(w_command_has(c->executable,32)<<3);
    log_event("world_thrust_request", ...);
    /* DEBOUNCE: 要求 A 键已离开等待缓冲(waiting)才算成熟，
     * 过滤掉「按下瞬间就触发戳刺」的超短误触 */
    const WButton *ab=&world.controls.buttons[1]; /* A */
    if(ab->waiting){
        log_event("world_thrust_debounce", ...);
        return 1;   // 丢弃：A 键按下不足阈值
    }
}
```

`world.controls.buttons[1]` 是 A 键的 `WButton`，其 `waiting` 阶段是 mod 自带的「按键成熟缓冲」（约 70ms ≈ 4 帧）。之前 `raw_executable` 路径会在 A 键按下瞬间就放行戳刺、绕过成熟缓冲；本版改为**必须等 A 键离开 `waiting`（成熟）后才放行**，从而丢弃超短误触。

### 2. `c/gu_adapter.c` — 底层 raw 位日志

`ml_pad_read()` 里新增 `world_raw_pad`，记录手柄原始 `raw` 值（去重），用于排查按键映射。

## 四、诊断日志解读

`world_thrust_request` 格式：

```
ML_REBUILD: world_thrust_request <actor> <source> <action<<16|motion> <held<<16|a32>
```

`world_thrust_debounce` 格式：

```
ML_REBUILD: world_thrust_debounce <actor> <source> <age*1000> <a32>
```

出现 `world_thrust_debounce` 即表示该次戳刺被消抖丢弃。

| 字段 | 含义 |
| --- | --- |
| `source` | 当前动作来源。`0`=倒地/起身（非攻击），`101`=拔刀站立，`105`=戳刺本体，`107`=上挑等 |
| `action<<16|motion` | 高 16 位当前 native action，低 16 位当前 motion |
| `held`（高 16 位） | 物理按键位：`X=1 A=2 R=4 B=8 Y=16 ZR=32 UI=64` |
| `a32`（低 4 位） | 命令 32（A 键）状态：`bit0=raw bit1=observed bit2=buffered bit3=executable` |

**复现后如何判断**：
- 找到死亡前最后一条（或起身附近）的 `world_thrust_request`：
  - 若 `source==0` 且 `held` 无 A、`a32==0` → 证实是 GU 缓冲重放的起身突刺（无真实 A 输入）；
  - 若 `held` 含 A 或 `a32` 非 0 → 说明当时确有 A 键输入/命令，属于另一类触发。

### 底层 raw 位日志 `world_raw_pad`

本次还新增了最底层的手柄原始位日志，用于判定「是否 Y/B 被误映射成 A」：

```
ML_REBUILD: world_raw_pad <槽位index> <raw_orig> <held> <sample_sequence>
```

| 字段 | 含义 |
| --- | --- |
| `raw_orig` | 手柄原始 32 位（未做 R/ZR 分离前的 `0x1d0` 值）。硬件位：`A=0x2000 B=0x4000 Y=0x8000 X=0x1000 R=0x200 ZR=0x800` |
| `held` | 分离/映射后的 ML 位（`X=1 A=2 R=4 B=8 Y=16 ZR=32 UI=64`） |

该日志在 raw 值变化时才会打一条（避免刷屏）。**判定方法**：找到戳刺前的那条 `world_raw_pad`，看 `raw_orig`：

- 只有 `0x2000`（纯 A）→ A 键硬件信号，属超短误触/瞬态；
- 同时含 `0x8000`（Y）或 `0x4000`（B）→ SDL 层把 Y/B 灌进了 A 位，是映射问题。

## 五、编译诊断版本

构建依赖见 `BUILD.txt`。**关键：必须用 `MHGU_WORLD_STYLE_v1.3_Recomp.zip`（PC 基座）恢复挂点数据**，不要用 v1.3.x Fixed 包（其 NRO 布局不同，偏移会错位导致武器模型异常）。

1. 恢复动作挂点数据：
   ```powershell
   python prepare.py MHGU_WORLD_STYLE_v1.3_Recomp.zip
   ```
2. 编辑 `build.ps1`，在 `$env:ML_WORLD_INPUT_VM="1"` 后加一行开启输入跟踪：
   ```powershell
   $env:ML_WORLD_INPUT_TRACE="1"
   ```
3. 编译：
   ```powershell
   .\build.ps1
   ```
4. 换入成品 NRO（或用 `repack.py` 打回 Recomp 包）。

## 六、复现与验证

1. 用诊断版进入狩猎，**尽量在进任务后不久**复现"起身戳刺"（保证诊断日志未达 `logs` 上限）。
2. 被怪物击杀后，走"分享日志"导出新 log。
3. 在新 log 里搜索：
   - `world_thrust_debounce`：出现即表示该次超短误触**已被消抖丢弃**（说明修复生效）；
   - `world_thrust_request`（且无紧随的 `world_thrust_debounce`）：说明戳刺被放行，按第四节解读 `source`/`held`/`a32` 看是否仍有异常触发，反馈回来调整阈值。

## 七、测试包（v1.3.4-test）打包结果

已在沙箱用 **v1.3 Recomp 官方包**为基座、替换为诊断版 NRO 重新打包：

| 项目 | 值 |
| --- | --- |
| 安装包 | `MHGU_WORLD_STYLE_v1.3.4-test.zip` |
| 包 SHA256 | `1feea557be6173421c92ce353e72b75c963b9d5d1cab4870bf0d0d52ded80dac` |
| 内含 NRO SHA256 | `2c0a8f4ab93297547a094d2c98d5dc0f59df0570298828a591cbfeeaf65acd00` |
| 编译宏 | `ML_WORLD_COMBAT=1` `ML_WORLD_INPUT_VM=1` `ML_WORLD_INPUT_TRACE=1` `ML_WORLD_PRESENTATION=1` |

**安装**：解压 zip，把其中的 `MHGU_WORLD_STYLE` 整个目录放入 `mods`（替换掉 v1.3.3 的同名目录，勿同时启用两个版本），进游戏在道具箱重新确认装备「世界风格」。

## 八、回滚指引（解决问题后）

解决问题后，**删除以下改动**即可回到原版（或把消抖逻辑保留为正式修复）：

- 删除 `c/world_adapter.inc` 里 `if(action==4){ ... }` 这一整块（含 `world_thrust_request` 日志 + `world_thrust_debounce` 消抖拦截）。
- 删除 `c/gu_adapter.c` 里 `ml_pad_read()` 末尾新增的 `world_raw_pad` 日志块（含 `raw_orig`、`raw_prev`、`raw_seen` 相关代码）。
- 移除 `build.ps1` 中新增的 `$env:ML_WORLD_INPUT_TRACE="1"`。
- `RELEASE.json` 本就没有改动，无需处理。

> 若确认消抖有效，正式版可只保留「`if(ab->waiting) return 1;` 拦截」这一句（去掉 `log_event`），作为最终的防误触修复。
