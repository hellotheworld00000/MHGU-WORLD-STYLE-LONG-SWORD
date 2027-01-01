#include "world_augment.h"

enum { AUG_HEALTH_REGEN_PAUSED = 1 };
/* H2 transient config version; never serialized into weapon profiles. */
static unsigned g_h2_config_revision;
unsigned world_h2_config_revision(void)
{return __atomic_load_n(&g_h2_config_revision,__ATOMIC_ACQUIRE);}
static void h2_config_changed(void)
{__atomic_add_fetch(&g_h2_config_revision,1u,__ATOMIC_ACQ_REL);}

/* Exact cumulative Iceborne slot costs (Lv 0..4) */
static const unsigned char AUG_COST[AUG_KIND_COUNT][5] = {
    /* HEALTH   */ { 0, 3, 5, 7, 9 },
    /* ATTACK   */ { 0, 3, 5, 7, 9 },
    /* AFFINITY */ { 0, 2, 4, 6, 8 },
    /* DEFENSE  */ { 0, 1, 2, 3, 5 },
    /* ELEMENT  */ { 0, 1, 3, 5, 7 }
};

/* Max slots after 3x Extra Slot upgrades */
static const unsigned char AUG_MAX_SLOTS[3] = {
    10, /* Rare 8  -> R10 */
     8, /* Rare 9  -> R11 */
     6  /* Rare 10 -> R12 (incl. Deviant X) */
};

/* H3 provisional GU adaptation: Iceborne empirical 7.5/9/11,
 * modder-documented 14 for LV4. Legacy heal API remains disabled. */
static const unsigned short AUG_HEAL_PM[5] = { 0, 75, 90, 110, 140 };
unsigned world_h3_heal_permille(unsigned level)
{return level<sizeof(AUG_HEAL_PM)/sizeof(AUG_HEAL_PM[0])?AUG_HEAL_PM[level]:0u;}
static const signed char AUG_ATK[5] = { 0, 5, 10, 15, 20 };
static const signed char AUG_AFF[5] = { 0, 10, 15, 20, 25 };
static const signed char AUG_DEF[5] = { 0, 15, 25, 35, 50 };
/* Defense augment independent reduction chance (%) & damage kept (%) */
static const unsigned char AUG_DEF_CHANCE[5] = { 0, 15, 20, 25, 30 };
static const unsigned char AUG_ELEM_TRUE[5] = { 0, 3, 6, 9, 12 };

/* 0.2s internal cooldown at 60Hz logic clock (Helm Breaker hits are throttled to 1 tick) */
enum { AUG_HEAL_CD_FRAMES = 12 };

typedef struct {
    const char *label;
    unsigned char lv[AUG_KIND_COUNT];
} AugPreset;

static const AugPreset AUG_PRESETS[] = {
    { "客制：关闭（兼容猫火/逆恨）",        { 0, 0, 0, 0, 0 } },
    { "客制：吸血1 (3槽 / 7.5%)",           { 1, 0, 0, 0, 0 } },
    { "客制：吸血1+会心1 (5槽)",            { 1, 0, 1, 0, 0 } },
    { "客制：吸血1+会心1+防御1 (6槽)",      { 1, 0, 1, 1, 0 } },
    { "客制：吸血1+攻击1 (6槽)",            { 1, 1, 0, 0, 0 } },
    { "客制：会心3 (6槽 / +20%)",           { 0, 0, 3, 0, 0 } },
    { "客制：吸血2+会心1+防御1 (8槽 R9+)",  { 2, 0, 1, 1, 0 } },
    { "客制：吸血1+攻击2+会心1 (10槽 R8)",  { 1, 2, 1, 0, 0 } },
};

static WorldAugState g_aug;
static unsigned long long g_heal_rem;

/* Per-weapon augment profile table (in-memory, session-persistent; zero .dat edits). */
enum { AUG_MAX_WEAPONS = 64 };
typedef struct {
    unsigned int weapon_key;
    unsigned char valid;
    unsigned char rare_tier;
    unsigned char lv[AUG_KIND_COUNT];
} AugWeaponProfile;
static AugWeaponProfile g_weapon_profiles[AUG_MAX_WEAPONS];
static unsigned int g_current_weapon_key;
static unsigned char g_identity_valid;
static unsigned char g_tier_valid;
static unsigned char g_active_binding_valid;
static unsigned char g_current_weapon_type;
static unsigned short g_current_equip_id;
static unsigned char g_current_raw_mrare;
static signed char g_current_gu_rare;
static unsigned int g_last_wd_status;
static unsigned int g_pool_full_count;
static unsigned char g_pool_full_pending;
static unsigned char g_slot_deny_pending;

static void aug_sync_enabled(void)
{
    if (!g_active_binding_valid) {
        g_aug.enabled = 0u;
        return;
    }
    for (unsigned k = 0; k < AUG_KIND_COUNT; ++k) {
        if (g_aug.lv[k] > 0u) {
            g_aug.enabled = 1u;
            return;
        }
    }
    g_aug.enabled = 0u;
}

static void aug_clear_tier_state(void)
{
    if(g_tier_valid||g_active_binding_valid||g_aug.enabled)h2_config_changed();
    g_tier_valid = 0u;
    g_active_binding_valid = 0u;
    for (unsigned k = 0; k < AUG_KIND_COUNT; ++k)
        g_aug.lv[k] = 0u;
    g_aug.preset_index = 0u;
    g_aug.enabled = 0u;
    g_heal_rem = 0u;
}

static void aug_clear_active_state(void)
{
    g_identity_valid = 0u;
    g_current_weapon_key = 0u;
    g_current_weapon_type = 0u;
    g_current_equip_id = 0u;
    g_current_raw_mrare = 0u;
    g_current_gu_rare = -1;
    aug_clear_tier_state();
}

unsigned world_aug_make_weapon_key(unsigned weapon_type, unsigned equip_id)
{
    return ((weapon_type & 0xFFu) << 16) | (equip_id & 0xFFFFu);
}

/* Raw GU mRare decoding verified against vanilla resident.arc
 * table\weapon07BaseData (header 66 66 06 40, 127 records, 33 bytes/record,
 * equip_id = record index, raw mRare at +0x0B, valid range 0x00..0x0A):
 *   0x00..0x07 -> Rare 1..8
 *   0x08       -> Rare 9
 *   0x09       -> Rare 10
 *   0x0A       -> Rare X (max grade 10; distinct raw_mrare preserved)
 *   0x0B..0xFF -> unknown (-1, fail-closed)
 */
int world_aug_raw_mrare_to_gu_rare(unsigned raw_mrare)
{
    if (raw_mrare <= 0x07u) return (int)(raw_mrare + 1u);
    if (raw_mrare == 0x08u) return 9;
    if (raw_mrare == 0x09u) return 10;
    if (raw_mrare == 0x0Au) return 10; /* Rare X shares max grade 10 */
    return -1;
}

/* Cross-game balance mapping from verified GU raw mRare to Iceborne-style
 * internal augment slot tiers (Rare 1..7 and 0x0B..0xFF are fail-closed):
 *   0x00..0x06 (Rare 1..7) -> -1          (disabled, zero slots, no effects)
 *   0x07       (Rare 8)    -> AUG_RARE_8  (10 slots max)
 *   0x08       (Rare 9)    -> AUG_RARE_9  ( 8 slots max)
 *   0x09/0x0A  (Rare 10/X) -> AUG_RARE_10 ( 6 slots max)
 *   other                  -> -1          (disabled, zero slots, no effects)
 */
int world_aug_map_mrare_to_tier(unsigned raw_mrare)
{
    int gu_rare = world_aug_raw_mrare_to_gu_rare(raw_mrare);
    if (gu_rare == 8) return AUG_RARE_8;
    if (gu_rare == 9) return AUG_RARE_9;
    if (gu_rare == 10) return AUG_RARE_10;
    return -1;
}

/* Save current active weapon config to the 64-slot in-memory pool.
 * Only executes when g_active_binding_valid is true (prevents writing stale
 * or invalid state into any slot). Overflow policy: reject new record when
 * pool is full (no LRU eviction, no overwrite).
 * Returns 1 when saved/updated, 0 when rejected or no valid binding.
 */
static unsigned aug_save_current_weapon(void)
{
    if (!g_active_binding_valid || g_current_weapon_key == 0u) return 0u;
    h2_config_changed();
    int empty_slot = -1;
    for (unsigned i = 0; i < AUG_MAX_WEAPONS; ++i) {
        if (g_weapon_profiles[i].valid && g_weapon_profiles[i].weapon_key == g_current_weapon_key) {
            g_weapon_profiles[i].rare_tier = g_aug.rare_tier;
            for (unsigned k = 0; k < AUG_KIND_COUNT; ++k)
                g_weapon_profiles[i].lv[k] = g_aug.lv[k];
            return 1u;
        }
        if (!g_weapon_profiles[i].valid && empty_slot < 0)
            empty_slot = (int)i;
    }
    if (empty_slot >= 0) {
        AugWeaponProfile *p = &g_weapon_profiles[empty_slot];
        p->valid = 1;
        p->weapon_key = g_current_weapon_key;
        p->rare_tier = g_aug.rare_tier;
        for (unsigned k = 0; k < AUG_KIND_COUNT; ++k)
            p->lv[k] = g_aug.lv[k];
        return 1u;
    }
    ++g_pool_full_count;
    g_pool_full_pending = 1u;
    return 0u;
}

void world_aug_invalidate_binding(void)
{
    /* Save outgoing valid config before invalidating; never clear the pool. */
    if (g_active_binding_valid && g_current_weapon_key != 0u)
        aug_save_current_weapon();
    aug_clear_active_state();
}

unsigned world_aug_identity_valid(void) { return g_identity_valid; }
unsigned world_aug_tier_valid(void) { return g_tier_valid; }
unsigned world_aug_get_weapon_type(void) { return g_current_weapon_type; }
unsigned world_aug_get_equip_id(void) { return g_current_equip_id; }
unsigned world_aug_get_raw_mrare(void) { return g_current_raw_mrare; }
int world_aug_get_gu_rare(void) { return (int)g_current_gu_rare; }
unsigned world_aug_get_last_wd_status(void) { return g_last_wd_status; }
void world_aug_set_last_wd_status(unsigned status) { g_last_wd_status = status; }
unsigned world_aug_binding_valid(void) { return (g_identity_valid && g_tier_valid && g_active_binding_valid) ? 1u : 0u; }

/* Record verified weapon identity independently from Iceborne augment tier eligibility.
 * Returns 1 when both identity and augment tier are valid, 0 when identity is valid
 * but augment tier is unconfirmed/disabled (zero slots, zero edits, zero effects).
 */
static unsigned aug_set_weapon_identity_with_tier(unsigned weapon_type, unsigned equip_id, unsigned raw_mrare, int tier)
{
    unsigned wkey = world_aug_make_weapon_key(weapon_type, equip_id);
    int gu_rare = world_aug_raw_mrare_to_gu_rare(raw_mrare);
    if (wkey == 0u) {
        world_aug_invalidate_binding();
        return 0u;
    }
    if (tier < 0) {
        /* Save outgoing valid tier-bound weapon BEFORE replacing g_current_weapon_key. */
        if (g_active_binding_valid && g_tier_valid && g_current_weapon_key != 0u && g_current_weapon_key != wkey)
            aug_save_current_weapon();
        g_identity_valid = 1u;
        g_current_weapon_key = wkey;
        g_current_weapon_type = (unsigned char)(weapon_type & 0xFFu);
        g_current_equip_id = (unsigned short)(equip_id & 0xFFFFu);
        g_current_raw_mrare = (unsigned char)(raw_mrare & 0xFFu);
        g_current_gu_rare = (signed char)gu_rare;
        /* Identity is valid, but augment tier is NOT confirmed: block augments. */
        aug_clear_tier_state();
        return 0u;
    }
    /* CRITICAL: bind/save/restore BEFORE updating g_current_weapon_key so
     * world_aug_bind_weapon() always sees the true outgoing key and never
     * mistakes a weapon switch (A -> B) for a same-weapon refresh. */
    unsigned bound = world_aug_bind_weapon(wkey, (unsigned)tier);
    g_identity_valid = 1u;
    g_current_weapon_key = wkey;
    g_current_weapon_type = (unsigned char)(weapon_type & 0xFFu);
    g_current_equip_id = (unsigned short)(equip_id & 0xFFFFu);
    g_current_raw_mrare = (unsigned char)(raw_mrare & 0xFFu);
    g_current_gu_rare = (signed char)gu_rare;
    return bound;
}

unsigned world_aug_set_weapon_identity(unsigned weapon_type, unsigned equip_id, unsigned raw_mrare)
{
    int tier = world_aug_map_mrare_to_tier(raw_mrare);
    return aug_set_weapon_identity_with_tier(weapon_type, equip_id, raw_mrare, tier);
}
unsigned world_aug_is_active(void) { return (g_active_binding_valid && g_aug.enabled) ? 1u : 0u; }

unsigned world_aug_pool_count(void)
{
    unsigned count = 0u;
    for (unsigned i = 0; i < AUG_MAX_WEAPONS; ++i)
        if (g_weapon_profiles[i].valid) ++count;
    return count;
}

unsigned world_aug_pool_full_count(void) { return g_pool_full_count; }

unsigned world_aug_consume_pool_full_flag(void)
{
    unsigned pending = g_pool_full_pending;
    g_pool_full_pending = 0u;
    return pending;
}

unsigned world_aug_consume_slot_deny_flag(void)
{
    unsigned pending = g_slot_deny_pending;
    g_slot_deny_pending = 0u;
    return pending;
}

/* Bind active weapon by (weapon_type << 16) | equip_id.
 * Returns 1 when bound/restored/saved, 0 when rejected (invalid key/tier or
 * 64-slot pool full). On rejection, the active binding is invalidated so no
 * previous weapon config can bleed into the current weapon; all saved pool
 * entries remain untouched.
 */
unsigned world_aug_bind_weapon(unsigned weapon_key, unsigned rare_tier)
{
    if (weapon_key == 0u || rare_tier > AUG_RARE_10) {
        world_aug_invalidate_binding();
        return 0u;
    }
    if (g_active_binding_valid && weapon_key == g_current_weapon_key) {
        if (g_aug.rare_tier != (unsigned char)rare_tier) {
            world_aug_set_rare(rare_tier);
            aug_save_current_weapon();
        }
        return 1u;
    }
    /* Save outgoing weapon config before switching away. */
    if (g_active_binding_valid && g_current_weapon_key != 0u)
        aug_save_current_weapon();

    /* Restore saved config if this weapon already exists in the pool. */
    for (unsigned i = 0; i < AUG_MAX_WEAPONS; ++i) {
        if (g_weapon_profiles[i].valid && g_weapon_profiles[i].weapon_key == weapon_key) {
            g_current_weapon_key = weapon_key;
            g_identity_valid = 1u;
            g_tier_valid = 1u;
            g_active_binding_valid = 1u;
            g_aug.rare_tier = (unsigned char)rare_tier;
            for (unsigned k = 0; k < AUG_KIND_COUNT; ++k)
                g_aug.lv[k] = g_weapon_profiles[i].lv[k];
            /* H3 opt-in health profile preserved; optional readiness gates effects. */
            world_aug_set_rare(rare_tier); /* trims safely if cap shrunk */
            aug_sync_enabled();
            g_heal_rem = 0u;
            aug_save_current_weapon();
            return 1u;
        }
    }

    /* New weapon: reserve an empty slot; fail-closed if all 64 slots are full. */
    int empty_slot = -1;
    for (unsigned i = 0; i < AUG_MAX_WEAPONS; ++i) {
        if (!g_weapon_profiles[i].valid) {
            empty_slot = (int)i;
            break;
        }
    }
    if (empty_slot < 0) {
        ++g_pool_full_count;
        g_pool_full_pending = 1u;
        aug_clear_tier_state();
        return 0u;
    }

    g_current_weapon_key = weapon_key;
    g_identity_valid = 1u;
    g_tier_valid = 1u;
    g_active_binding_valid = 1u;
    for (unsigned k = 0; k < AUG_KIND_COUNT; ++k)
        g_aug.lv[k] = 0u;
    g_aug.rare_tier = (unsigned char)rare_tier;
    g_aug.preset_index = 0u;
    g_aug.enabled = 0u;
    g_heal_rem = 0u;
    aug_save_current_weapon();
    return 1u;
}

unsigned world_aug_get_weapon_key(void) { return g_current_weapon_key; }

void world_aug_init(void)
{
    g_aug.rare_tier = AUG_RARE_10;
    g_aug.recovery_up_override = 0;
    g_aug.last_heal_hp = 0;
    g_aug.last_heal_frame = 0;
    g_aug.frame_counter = 0;
    for (unsigned i = 0; i < AUG_MAX_WEAPONS; ++i) {
        g_weapon_profiles[i].valid = 0;
        g_weapon_profiles[i].weapon_key = 0;
        g_weapon_profiles[i].rare_tier = 0;
        for (unsigned k = 0; k < AUG_KIND_COUNT; ++k) g_weapon_profiles[i].lv[k] = 0;
    }
    g_last_wd_status = 0u;
    g_pool_full_count = 0u;
    g_pool_full_pending = 0u;
    g_slot_deny_pending = 0u;
    aug_clear_active_state();
}

void world_aug_tick_frame(void)
{
    ++g_aug.frame_counter;
}

unsigned world_aug_max_slots(unsigned rare_tier)
{
    if (rare_tier > AUG_RARE_10) return 0u;
    return AUG_MAX_SLOTS[rare_tier];
}

/* Iceborne augment levels: 0 = off, 1..4 = I/II/III/IV (A repeats 0->1->2->3->4->0) */
enum { AUG_MAX_LEVEL = 4 };

unsigned world_aug_slot_cost(unsigned kind, unsigned level)
{
    if (kind >= AUG_KIND_COUNT || level > AUG_MAX_LEVEL) return 0;
    return AUG_COST[kind][level];
}

unsigned world_aug_used_slots(void)
{
    unsigned sum = 0;
    for (unsigned i = 0; i < AUG_KIND_COUNT; ++i)
        sum += world_aug_slot_cost(i, g_aug.lv[i]);
    return sum;
}

unsigned world_aug_remaining_slots(void)
{
    if (!g_active_binding_valid) return 0u;
    unsigned max_s = world_aug_max_slots(g_aug.rare_tier);
    unsigned used = world_aug_used_slots();
    return used >= max_s ? 0 : (max_s - used);
}

unsigned world_aug_get_rare(void) { return g_aug.rare_tier; }

void world_aug_set_rare(unsigned rare_tier)
{
    if (!g_active_binding_valid) return;
    if (rare_tier > AUG_RARE_10) rare_tier = AUG_RARE_10;
    g_aug.rare_tier = (unsigned char)rare_tier;
    /* Trim highest-cost entries down if switching to a lower slot cap */
    while (world_aug_used_slots() > world_aug_max_slots(g_aug.rare_tier)) {
        unsigned trimmed = 0;
        for (int i = AUG_KIND_COUNT - 1; i >= 0; --i) {
            if (g_aug.lv[i] > 0) {
                --g_aug.lv[i];
                trimmed = 1;
                break;
            }
        }
        if (!trimmed) break;
    }
    aug_sync_enabled();
}

unsigned world_aug_get_level(unsigned kind)
{
    return kind < AUG_KIND_COUNT ? g_aug.lv[kind] : 0;
}

/* Only the isolated Health/Defense combination is widened. Retain
 * allocation limits and fail closed when optional healing is unavailable. */
unsigned world_h4_scope(WorldAugHD *out)
{
    unsigned revision=world_h2_config_revision();
    unsigned health=world_aug_get_level(AUG_HEALTH);
    unsigned defense=world_aug_get_level(AUG_DEFENSE);
    if(out)*out=(WorldAugHD){health,defense,revision};
    unsigned tier=world_aug_get_rare();
    return health<=4u&&defense<=4u&&tier<=2u&&world_aug_binding_valid()&&
       !world_aug_get_level(AUG_ATTACK)&&!world_aug_get_level(AUG_AFFINITY)&&
       !world_aug_get_level(AUG_ELEMENT)&&
       (!(health||defense)||world_aug_is_active())&&
       (!health||(world_h2_available()&&world_h3_heal_permille(health)))&&
       world_aug_slot_cost(AUG_HEALTH,health)+world_aug_slot_cost(AUG_DEFENSE,defense)<=world_aug_max_slots(tier)&&
       world_h2_config_revision()==revision;
}
unsigned world_h4_same_scope(const WorldAugHD *expected)
{
    WorldAugHD current;
    return world_h4_scope(&current)&&current.health==expected->health&&
       current.defense==expected->defense&&current.revision==expected->revision;
}

/* H5 separate scope, deliberately does not widen H4 health provenance.
 * Standalone element retains E2/E3 support; DE typed native gate in adapter. */
unsigned world_h5_scope(WorldAugHDE *out)
{
    unsigned revision=world_h2_config_revision();
    unsigned health=world_aug_get_level(AUG_HEALTH),defense=world_aug_get_level(AUG_DEFENSE),
        element=world_aug_get_level(AUG_ELEMENT),tier=world_aug_get_rare();
    if(out)*out=(WorldAugHDE){health,defense,element,revision};
    return !health&&defense<=4u&&element<=4u&&tier<=2u&&world_aug_binding_valid()&&
       !world_aug_get_level(AUG_ATTACK)&&!world_aug_get_level(AUG_AFFINITY)&&
       (!(defense||element)||world_aug_is_active())&&
       world_aug_slot_cost(AUG_DEFENSE,defense)+world_aug_slot_cost(AUG_ELEMENT,element)<=world_aug_max_slots(tier)&&
       world_h2_config_revision()==revision;
}
unsigned world_h5_same_scope(const WorldAugHDE *expected)
{
    WorldAugHDE current;
    return world_h5_scope(&current)&&current.health==expected->health&&
       current.defense==expected->defense&&current.element==expected->element&&
       current.revision==expected->revision;
}

unsigned world_aug_try_set_level(unsigned kind, unsigned level)
{
    if (!g_active_binding_valid || kind >= AUG_KIND_COUNT || level > AUG_MAX_LEVEL) return 0;
    /* H3 isolated health LV1–4, optional chain ready; legacy healing paused. */
    if (kind == AUG_HEALTH && level && !world_h2_available()) return 0;
    unsigned prev = g_aug.lv[kind];
    unsigned other_used = world_aug_used_slots() - world_aug_slot_cost(kind, prev);
    unsigned next_used = other_used + world_aug_slot_cost(kind, level);
    if (next_used > world_aug_max_slots(g_aug.rare_tier)) {
        g_slot_deny_pending = 1u;
        return 0;
    }
    g_aug.lv[kind] = (unsigned char)level;
    aug_sync_enabled();
    aug_save_current_weapon();
    return 1;
}

void world_aug_reset(void)
{
    if (!g_active_binding_valid) return;
    for (unsigned i = 0; i < AUG_KIND_COUNT; ++i) g_aug.lv[i] = 0;
    g_aug.preset_index = 0;
    aug_sync_enabled();
    g_heal_rem = 0;
    aug_save_current_weapon();
}

unsigned world_aug_get_enabled(void) { return g_aug.enabled; }
void world_aug_set_enabled(unsigned enabled) { unsigned v=enabled?1u:0u; if(g_aug.enabled!=v)h2_config_changed(); g_aug.enabled=(unsigned char)v; }
unsigned world_aug_get_recovery_up(void) { return g_aug.recovery_up_override; }
void world_aug_set_recovery_up(unsigned on) { g_aug.recovery_up_override = on ? 1 : 0; }

/* Feature integration status (code path vs live test):
 * - AUG_ATTACK:   Code path wired via 0x285A98 (world_get_attack); panel index==8u NOT wired. Final loop NOT live-verified.
 * - AUG_DEFENSE:  Code path wired via 0x2828CC index==9u and world_hp(). Final loop NOT live-verified.
 * - AUG_AFFINITY: Code path wired in world_follow.inc world_aug_apply_buffs()/restore_buffs(). NOT live-verified.
 * - AUG_ELEMENT:  Code path wired in world_follow.inc world_aug_apply_buffs()/restore_buffs(). NOT live-verified.
 * - AUG_HEALTH:   Call chain exists in world_follow.inc -> 0x2f0f04, PAUSED this phase (config & runtime disabled).
 */
unsigned world_aug_lifesteal_permille(void)
{
    if (AUG_HEALTH_REGEN_PAUSED) return 0u;
    return world_aug_is_active() ? AUG_HEAL_PM[g_aug.lv[AUG_HEALTH]] : 0;
}

int world_aug_bonus_attack(void) { return world_aug_is_active() ? AUG_ATK[g_aug.lv[AUG_ATTACK]] : 0; }
int world_aug_bonus_affinity(void) { return world_aug_is_active() ? AUG_AFF[g_aug.lv[AUG_AFFINITY]] : 0; }
int world_aug_bonus_defense(void) { return world_aug_is_active() ? AUG_DEF[g_aug.lv[AUG_DEFENSE]] : 0; }
int world_aug_bonus_element_true(void) { return world_aug_is_active() ? AUG_ELEM_TRUE[g_aug.lv[AUG_ELEMENT]] : 0; }

int world_aug_calc_heal(int actual_damage, unsigned recovery_up_active)
{
    if (AUG_HEALTH_REGEN_PAUSED || !world_aug_is_active() || actual_damage <= 0) return 0;
    unsigned pm = AUG_HEAL_PM[g_aug.lv[AUG_HEALTH]];
    if (pm == 0) return 0;

    if (g_aug.last_heal_frame != 0 &&
        (g_aug.frame_counter - g_aug.last_heal_frame) < AUG_HEAL_CD_FRAMES)
        return 0;

    /* MHGU Recovery Up skill multiplier = 1.25x (125/100) */
    unsigned mult = (recovery_up_active || g_aug.recovery_up_override) ? 125u : 100u;
    unsigned long long num = (unsigned long long)actual_damage * pm * mult + g_heal_rem;
    int heal = (int)(num / 100000ull);
    g_heal_rem = num % 100000ull;
    if (heal <= 0) return 0;

    g_aug.last_heal_frame = g_aug.frame_counter;
    g_aug.last_heal_hp = (unsigned short)heal;
    return heal;
}

int world_aug_mitigate_damage(int neg_damage, unsigned rng_0_to_99)
{
    if (!world_aug_is_active() || neg_damage >= 0) return neg_damage;
    unsigned chance = AUG_DEF_CHANCE[g_aug.lv[AUG_DEFENSE]];
    if (chance == 0 || (rng_0_to_99 % 100u) >= chance) return neg_damage;
    /* Reduce incoming hit by ~30% (keep at least 1 damage) */
    int reduced = (neg_damage * 7) / 10;
    return reduced >= 0 ? -1 : reduced;
}

unsigned world_aug_preset_count(void)
{
    return (unsigned)(sizeof(AUG_PRESETS) / sizeof(AUG_PRESETS[0]));
}

unsigned world_aug_get_preset(void) { return g_aug.preset_index; }

void world_aug_cycle_preset(void)
{
    if (!g_active_binding_valid) return;
    unsigned count = world_aug_preset_count();
    unsigned max_s = world_aug_max_slots(g_aug.rare_tier);
    for (unsigned step = 1; step <= count; ++step) {
        unsigned idx = (g_aug.preset_index + step) % count;
        if (AUG_HEALTH_REGEN_PAUSED && AUG_PRESETS[idx].lv[AUG_HEALTH] > 0u) continue;
        unsigned cost = 0;
        for (unsigned k = 0; k < AUG_KIND_COUNT; ++k)
            cost += world_aug_slot_cost(k, AUG_PRESETS[idx].lv[k]);
        if (cost <= max_s) {
            g_aug.preset_index = (unsigned char)idx;
            for (unsigned k = 0; k < AUG_KIND_COUNT; ++k)
                g_aug.lv[k] = AUG_PRESETS[idx].lv[k];
            aug_sync_enabled();
            aug_save_current_weapon();
            return;
        }
    }
}

const char *world_aug_preset_label(unsigned idx)
{
    if (idx >= world_aug_preset_count()) return AUG_PRESETS[0].label;
    return AUG_PRESETS[idx].label;
}

/* Rust / ImGui C ABI */
unsigned ml_aug_get_rare(void) { return world_aug_get_rare(); }
void ml_aug_set_rare(unsigned rare_tier) { world_aug_set_rare(rare_tier); }
unsigned ml_aug_get_level(unsigned kind) { return world_aug_get_level(kind); }
unsigned ml_aug_try_set_level(unsigned kind, unsigned level) { return world_aug_try_set_level(kind, level); }
unsigned ml_aug_used_slots(void) { return world_aug_used_slots(); }
unsigned ml_aug_max_slots(void) { return g_active_binding_valid ? world_aug_max_slots(world_aug_get_rare()) : 0u; }
unsigned ml_aug_slot_cost(unsigned kind, unsigned level) { return world_aug_slot_cost(kind, level); }
unsigned ml_aug_remaining_slots(void) { return world_aug_remaining_slots(); }
unsigned ml_aug_get_enabled(void) { return world_aug_get_enabled(); }
void ml_aug_set_enabled(unsigned enabled) { world_aug_set_enabled(enabled); }
unsigned ml_aug_get_recovery_up(void) { return world_aug_get_recovery_up(); }
void ml_aug_set_recovery_up(unsigned on) { world_aug_set_recovery_up(on); }
void ml_aug_reset(void) { world_aug_reset(); }
void ml_aug_bind_weapon(unsigned weapon_key, unsigned rare_tier) { world_aug_bind_weapon(weapon_key, rare_tier); }
unsigned ml_aug_get_weapon_key(void) { return world_aug_get_weapon_key(); }

/* ---- Gamepad-driven Iceborne augment menu ----
 * MHGU joy bits: DUp=0x0010, DRight=0x0020, DDown=0x0040, DLeft=0x0080, L=0x0100, R=0x0200, A=0x2000.
 * L+R+DRight (0x308) toggles the panel; DUp/DDown cycle rows;
 * A cycles the selected augment level 0 -> 1 -> 2 -> 3 -> 4 -> 0 (5 presses).
 */
static unsigned char aug_panel_visible, aug_menu_cursor;
static unsigned aug_prev_hotkey, aug_prev_up, aug_prev_down, aug_prev_a;

unsigned ml_aug_panel_visible(void) { return aug_panel_visible; }
void ml_aug_set_panel_visible(unsigned on) { aug_panel_visible = on ? 1 : 0; }
void ml_aug_toggle_panel(void) { aug_panel_visible = !aug_panel_visible; }
unsigned ml_aug_get_cursor(void) { return aug_menu_cursor; }

void ml_aug_menu_input(unsigned raw)
{
    unsigned hotkey = (raw & 0x0320u) == 0x0320u;
    if (hotkey && !aug_prev_hotkey) ml_aug_toggle_panel();
    aug_prev_hotkey = hotkey;

    if (!aug_panel_visible) { aug_prev_up = aug_prev_down = aug_prev_a = 0; return; }

    unsigned up = (raw & 0x0010u) != 0;
    unsigned down = (raw & 0x0040u) != 0;
    unsigned a = (raw & 0x2000) != 0;

    if (up && !aug_prev_up)
        aug_menu_cursor = (aug_menu_cursor + AUG_KIND_COUNT - 1) % AUG_KIND_COUNT;
    if (down && !aug_prev_down)
        aug_menu_cursor = (aug_menu_cursor + 1) % AUG_KIND_COUNT;

    if (a && !aug_prev_a && g_active_binding_valid) {
        unsigned kind = aug_menu_cursor;
        if(kind==AUG_HEALTH&&!g_aug.lv[kind]&&!world_h2_available()){
            aug_prev_up=up;aug_prev_down=down;aug_prev_a=a;return;
        }
        unsigned next = kind == AUG_HEALTH && !world_h2_available() ? 0u : (g_aug.lv[kind] + 1u) % (AUG_MAX_LEVEL + 1u);
        if (next == 0) {
            g_aug.lv[kind] = 0;
            g_aug.preset_index = 0;
            aug_sync_enabled();
            aug_save_current_weapon();
        } else if (world_aug_try_set_level(kind, next)) {
            g_aug.preset_index = 0;
            aug_sync_enabled();
            aug_save_current_weapon();
        } else {
            /* Insufficient slots: keep current level; only IV->0 wraps. */
            g_slot_deny_pending = 1u;
        }
    }
    aug_prev_up = up; aug_prev_down = down; aug_prev_a = a;
}
