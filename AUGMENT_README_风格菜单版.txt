版本 2：武器风格菜单版（道具箱光标停在「世界风格」上按 Y 切换客制预设）
作者署名已更新为：幼刀CDD&阿彦少爷
（仓库说明栏标题已改为「世界风格  by_幼刀CDD&阿彦少爷」；右上角像素位图位于 src/credit.rs）

冰原精确客制数据（已排除影响存档的装饰品槽位强化，拔刀/纳刀保持原样）：
- 槽位上限映射：Rare 8 -> 10槽（冰原R10）、Rare 9 -> 8槽（冰原R11）、Rare 10/X -> 6槽（冰原R12）
- 回复能力赋予：3/5/7/9槽 -> 7.5%/9.0%/11.5%/14.0%（0.2s 内置CD，12帧@60fps，向下取整，联动回复量UP ×1.25）
- 攻击力强化：3/5/7/9槽 -> +5/+10/+15/+20 真攻
- 会心率强化：2/4/6/8槽 -> +10%/+15%/+20%/+25% 会心
- 防御力强化：1/2/3/5槽 -> +15/+25/+35/+50 防御 + 独立精灵加护减伤判定
- 属性/异常强化：1/3/5/7槽 -> +3/+6/+9/+12 真实属性/异常（对应冰原表显 +30/+60/+90/+120 的 1/10）

安全设计：
- 不修改原生存档 .dat 结构，卸载直接删除 mod 文件夹即可
- 默认关闭，兼容猫火/逆恨流派
- 可通过本仓库 .github/workflows/build.yml (GitHub Actions) 或本地 build.ps1 编译为 mhw_ls_rebuild.nro

[Phase 1 Rev 3 实装状态与待确认项说明]
1. 原始 GU mRare 解码与 Iceborne 槽位映射分离（严格 fail-closed）：
   - R4 仅实测确认原始编码：0x00=Rare 1、0x01=Rare 2、0x06=Rare 7、0x0A=Rare X。
   - 尚未独立证明 GU Rare X 对应 Iceborne Rare 12 及 6 槽资格；Rare 8/9 编码亦未实测。
   - 因此当前 world_aug_map_mrare_to_tier() 对全部编码（含 0x0A）均返回 -1（暂停放行，零默认槽位）。
   - 保留 world_aug_raw_mrare_to_gu_rare() 解码与后续经独立证据重新开放映射的接口。
2. 强化效果代码路径与验证状态：
   - 攻击力强化：已接入代码路径 0x285A98 (world_get_attack)；面板 index==8u 未接入；尚未实机验证。
   - 防御力强化：已接入代码路径 0x2828CC index==9u 与 world_hp()（无法区分怪物攻击与毒伤/环境伤/自伤）；尚未实机验证。
   - 会心率强化：已接入代码路径 world_follow.inc world_aug_apply_buffs()/restore_buffs()；尚未实机验证。
   - 属性/异常强化：已接入代码路径 world_follow.inc world_aug_apply_buffs()/restore_buffs()；尚未实机验证。
   - 回复强化（吸血）：代码中存在 world_monster_damage()->world_aug_ls_finish()->world_aug_calc_heal()->world_aug_apply_heal()->0x2f0f04 调用链，本轮已暂停启用（配置禁止非零、预设跳过、运行时禁用、菜单显示暂未开放）。
3. 绑定门控：world_adapter.inc 与 world_follow.inc 全部战斗/面板 Hook 统一检查 world_aug_is_active()（binding_valid && enabled）。
4. 保存机制：64 槽纯内存会话池（满槽拒绝新记录并失效当前绑定，不覆盖旧记录），不修改原版 .dat，不使用装备箱 padding。

[Phase 1 Rev 6 原始数据核验与跨游戏档位平衡规则说明]
1. 已确认的 GU 原始数据（来源：原版 resident.arc 提取 table\weapon07BaseData）：
   - 表头：66 66 06 40；记录数：127；单条记录长度：33 字节。
   - 装备 ID 对应记录索引；原始稀有度 mRare 位于记录 +0x0B。
   - 全部有效原始稀有度编码范围为 0x00 至 0x0A：
     0x00-0x07 = Rare 1-8；0x08 = Rare 9；0x09 = Rare 10；0x0A = Rare X（等同最高等级 10，非第 11 级）。
   - 0x09 与 0x0A 原始编码不同，但同属最高等级 10；系统保留 raw_mrare 以便日志与菜单区分。
   - 与 Rev 5 实机日志交叉验证一致：
     equip ID 0x60 -> mRare 0x0A (Rare X)
     equip ID 0x2C -> mRare 0x00 (Rare 1)
     equip ID 0x68 -> mRare 0x06 (Rare 7)
     equip ID 0x6C -> mRare 0x0A (Rare X)
     equip ID 0x1B -> mRare 0x01 (Rare 2)
2. 模组采用的跨游戏档位平衡规则（非 GU 原版机制）：
   - 0x00-0x07 (Rare 1-8)  -> AUG_RARE_8  (最大 10 槽)
   - 0x08      (Rare 9)    -> AUG_RARE_9  (最大  8 槽)
   - 0x09      (Rare 10)   -> AUG_RARE_10 (最大  6 槽)
   - 0x0A      (Rare X)    -> AUG_RARE_10 (最大  6 槽)
   - 0x0B-0xFF (未知编码)  -> -1 (保持 fail-closed：保留已识别武器身份，但不授档位、0 槽、禁编辑、无效果)
3. 保留的 Rev 5 安全策略：
   - 身份识别 (g_identity_valid) 与档位资格 (g_tier_valid) 分离。
   - 武器配置按 (weapon_type, equip_id) 独立保存和恢复，防止串用与污染。
   - 64 槽纯内存配置池满载时拒绝新记录并失效当前绑定，不覆盖既有配置。
   - 回复强化（AUG_HEALTH）继续完全禁用，不得在 Rev 6 中恢复。
   - 未修改 main 分支、装备读取地址、Hook 地址及已验证读取链。

[Phase 1 Rev 6.2 客制资格映射修正]
- 仅 GU Rare 8 (0x07) / Rare 9 (0x08) / Rare 10 (0x09) / Rare X (0x0A) 开放客制资格：
  0x00-0x06 (GU Rare 1-7) -> -1 (保留 GU Rare 1-7 标签显示，但不授档位、0 槽、禁编辑、禁预设、无效果)
  0x07      (GU Rare 8)   -> AUG_RARE_8  (最大 10 槽)
  0x08      (GU Rare 9)   -> AUG_RARE_9  (最大  8 槽)
  0x09      (GU Rare 10)  -> AUG_RARE_10 (最大  6 槽)
  0x0A      (GU Rare X)   -> AUG_RARE_10 (最大  6 槽)
  0x0B-0xFF (未知编码)    -> -1 (保留已识别身份，0 槽、禁编辑、无效果)
- world_aug_max_slots() 与 ml_aug_max_slots() 对无效档位/未绑定状态统一返回 0。
