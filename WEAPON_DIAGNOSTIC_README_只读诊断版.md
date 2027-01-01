# v1.4.11 临时只读武器身份诊断版

本包以 `MHGU_WORLD_STYLE_v1.4.11_StyleMenu_SRC` 为基线，仅增加武器装备身份与 `mRare` 的只读诊断日志。**不接入自动稀有度分档，不修改客制等级、槽位上限、武器配置绑定、伤害、吸血或存档逻辑。**

## 编译识别

编译启动日志应出现：

- `[ml-rebuild] weapon-diagnostic=readonly-v1 source=v1.4.11`
- `aug_wdiag_enabled`

请使用 GitHub 在线编译生成新的 `mhw_ls_rebuild.nro`。源码包中原有的 `.nro` 是基线文件，不代表本诊断版已编译。

## 诊断采样条件

只在模组已有的本地猎人更新钩子中采样，并要求：

- 玩家管理器有效；
- 由原生 `0x2772C4(player_mgr)` 返回的本地 Actor 与当前更新 Actor 相同；
- `state == 0`；
- 当前更新回调中的 Actor 与原生本地 Actor 一致；
- 当前装备类别 `type == 0x0E` 才继续查询太刀 BaseData。

诊断会交叉验证：

- `0x275A30(player_mgr)` 返回值等于 `player_mgr + 0x7C`；
- `0xDF814(record + 4, 0)` 返回值等于 `record + 0x18`；
- 手动计算的 `base + equip_id * 0x28` 与原生 `0x13F03C(equip_mgr, item)` 返回值相同；
- BaseData 的 vtable 等于 `main_base + 0x1739A50`；
- 读取前后装备项、管理器和表基址没有变化。

不满足条件时只记录状态码并跳过，不读取未经验证的 `mRare`。

## 日志格式

所有数值均为 8 位十六进制；同一组记录的第一个参数 `serial` 相同。日志事件：

| 事件 | 参数（依次对应日志中四个数值） |
|---|---|
| `aug_wdiag_enabled` | enabled, PLAYER_MANAGER offset, equip-manager offset, local-actor getter offset |
| `aug_wdiag_ctx` | serial, status, state, actor |
| `aug_wdiag_record` | serial, player_mgr, local_actor, record |
| `aug_wdiag_item` | serial, item, raw item+0x4, type |
| `aug_wdiag_ids` | serial, bits5..9, equip_id, visual_id |
| `aug_wdiag_table` | serial, equip_mgr, subtable, count |
| `aug_wdiag_base` | serial, base, computed wep_obj, wep_obj vtable |
| `aug_wdiag_native` | serial, native 0x13F03C result, computed wep_obj, equality (1=same) |
| `aug_wdiag_result` | serial, raw mRare (仅成功状态时有效，原始值允许为0), equip_id, visual_id |

`aug_wdiag_ctx.status`：

| 状态码 | 含义 |
|---:|---|
| 1 | PLAYER_MANAGER 为空或未对齐 |
| 2 | 玩家管理器 state 非 0，已跳过 record 解引用 |
| 3 | 原生 record 与预期地址不一致 |
| 4 | 原生装备项与预期地址不一致，或采样中装备发生变化 |
| 5 | 当前装备 type 不是 0x0E |
| 6 | 装备管理器为空或未对齐 |
| 7 | 太刀子表为空或未对齐 |
| 8 | count/base 无效 |
| 9 | equip_id 超出 count |
| 10 | 记录地址加法溢出保护触发 |
| 11 | BaseData vtable 不符合预期 |
| 12 | 原生 `0x13F03C` 结果与手动计算地址不一致 |
| 13 | 全部检查通过，`mRare` 已读取 |

诊断读取最多每次输入采样序号执行一次；日志也只在快照变化时输出，不会每帧刷屏。若 `mRare` 原始值恰好为 0，仍以 `status=13` 判断读取成功，不能把日志中的零当作失败。

## 实机测试顺序

1. 编译并安装本诊断版后进入游戏，确认启动日志存在 `weapon-diagnostic=readonly-v1` 和 `aug_wdiag_enabled`。
2. 进入可使用世界风格太刀的状态，先装备一把低稀有度太刀。等待出现 `status=13` 的一组日志。
3. 依次更换为 R8、R9、R10 / Rare X 太刀。每次更换后等待新的 `serial`，记录游戏内显示的稀有度与 `aug_wdiag_result` 的原始 `mRare`。
4. 选择一把真实太刀，记录未幻化日志；再套用另一把不同稀有度太刀的外观。预期 `equip_id`、`wep_obj`、`mRare` 不变，`visual_id` 变化。
5. 如果出现 `state=1`、非 `0x0E`、非 `status=13`、原生查询不一致或没有日志，不要据此推断稀有度基准；把完整相关日志交回分析。

## 安全边界

这是临时诊断构建，不是正式功能版本。指针空值、对齐、索引、地址溢出和前后快照检查只能降低风险，不能数学上证明游戏切场景瞬间不存在悬空指针。测试时避免在切场景、读档或装备加载动画过程中强行操作；正常进入场景、等待稳定后再换武器。
