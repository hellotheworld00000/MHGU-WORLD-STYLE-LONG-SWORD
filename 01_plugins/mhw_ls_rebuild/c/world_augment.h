#ifndef WORLD_AUGMENT_H
#define WORLD_AUGMENT_H

#include <stdint.h>

/* Iceborne MR Augment slots mapped to MHGU endgame rarities:
 *   Rare 8     -> R10 (base 5, max 10)
 *   Rare 9     -> R11 (base 4, max  8)
 *   Rare 10/X  -> R12 (base 3, max  6)
 * Decoration slot upgrades are intentionally excluded to keep vanilla saves safe.
 */
typedef enum {
    AUG_RARE_8 = 0,   /* 10 slots max */
    AUG_RARE_9 = 1,   /*  8 slots max */
    AUG_RARE_10 = 2   /*  6 slots max (incl. Deviant X) */
} WorldAugRare;

typedef enum {
    AUG_HEALTH = 0,   /* 3 / 5 / 7 / 9 slots -> 7.5 / 9.0 / 11.0 / 14.0% (provisional) */
    AUG_ATTACK = 1,   /* 3 / 5 / 7 / 9 slots -> +5 / +10 / +15 / +20 raw */
    AUG_AFFINITY = 2, /* 2 / 4 / 6 / 8 slots -> +10 / +15 / +20 / +25% */
    AUG_DEFENSE = 3,  /* 1 / 2 / 3 / 5 slots -> +15 / +25 / +35 / +50 def + guard proc */
    AUG_ELEMENT = 4,  /* 1 / 3 / 5 / 7 slots -> +3 / +6 / +9 / +12 true elem/status */
    AUG_KIND_COUNT = 5
} WorldAugKind;

typedef struct {
    unsigned char rare_tier;              /* WorldAugRare */
    unsigned char lv[AUG_KIND_COUNT];     /* 0..4 */
    unsigned char recovery_up_override;   /* 0=auto/off, 1=force x1.25 for testing */
    unsigned char enabled;                /* master toggle (keep off for Adrenaline/Resentment) */
    unsigned char preset_index;           /* used by Style Menu preset cycling */
    unsigned short last_heal_hp;
    unsigned int last_heal_frame;
    unsigned int frame_counter;
} WorldAugState;

void world_aug_init(void);
void world_aug_tick_frame(void);

unsigned world_aug_max_slots(unsigned rare_tier);
unsigned world_aug_slot_cost(unsigned kind, unsigned level);
unsigned world_aug_used_slots(void);
unsigned world_aug_remaining_slots(void);

unsigned world_aug_get_rare(void);
void world_aug_set_rare(unsigned rare_tier);
unsigned world_aug_get_level(unsigned kind);
unsigned world_h2_available(void); /* optional native provenance hooks */
unsigned world_h3_heal_permille(unsigned level); /* H3 rate, not the disabled legacy API */
/* H4 exact config snapshot: only Health and Defense may be nonzero.
 * Actual native actor/style/provenance guards remain in each hook. */
typedef struct {unsigned health,defense,revision;} WorldAugHD;
unsigned world_h4_scope(WorldAugHD *out);
unsigned world_h4_same_scope(const WorldAugHD *expected);
/* H5 config-only scope: H0, Defense/Element, no Attack/Affinity.
 * Typed primary + local solo proof is separate and native. */
typedef struct {unsigned health,defense,element,revision;} WorldAugHDE;
unsigned world_h5_scope(WorldAugHDE *out);
unsigned world_h5_same_scope(const WorldAugHDE *expected);


unsigned world_aug_try_set_level(unsigned kind, unsigned level);
void world_aug_reset(void);
unsigned world_aug_make_weapon_key(unsigned weapon_type, unsigned equip_id);
int world_aug_raw_mrare_to_gu_rare(unsigned raw_mrare);
int world_aug_map_mrare_to_tier(unsigned raw_mrare);
unsigned world_aug_set_weapon_identity(unsigned weapon_type, unsigned equip_id, unsigned raw_mrare);
void world_aug_invalidate_binding(void);
unsigned world_aug_identity_valid(void);
unsigned world_aug_tier_valid(void);
unsigned world_aug_get_weapon_type(void);
unsigned world_aug_get_equip_id(void);
unsigned world_aug_get_raw_mrare(void);
int world_aug_get_gu_rare(void);
unsigned world_aug_get_last_wd_status(void);
void world_aug_set_last_wd_status(unsigned status);
unsigned world_aug_binding_valid(void);
unsigned world_aug_is_active(void);
unsigned world_aug_bind_weapon(unsigned weapon_key, unsigned rare_tier);
unsigned world_aug_get_weapon_key(void);
unsigned world_aug_pool_count(void);
unsigned world_aug_pool_full_count(void);
unsigned world_aug_consume_pool_full_flag(void);
unsigned world_aug_consume_slot_deny_flag(void);

unsigned world_aug_get_enabled(void);
void world_aug_set_enabled(unsigned enabled);
unsigned world_aug_get_recovery_up(void);
void world_aug_set_recovery_up(unsigned on);

/* Exact stat queries (safe read-only helpers for combat hooks) */
unsigned world_aug_lifesteal_permille(void); /* legacy API disabled */
int world_aug_bonus_attack(void);            /* +5, +10, +15, +20 */
int world_aug_bonus_affinity(void);          /* +10, +15, +20, +25 */
int world_aug_bonus_defense(void);           /* +15, +25, +35, +50 */
int world_aug_bonus_element_true(void);      /* +3, +6, +9, +12 (MHGU true scale) */

/* Health Regen with 0.2s internal cooldown (12 frames @ 60fps).
 * Returns floored HP to heal (0 if disabled, on CD, or invalid). */
int world_aug_calc_heal(int actual_damage, unsigned recovery_up_active);

/* Defense Augment built-in damage reduction check (independent from Divine Blessing).
 * Returns modified negative HP delta. */
int world_aug_mitigate_damage(int neg_damage, unsigned rng_0_to_99);

/* Style Menu preset helpers (Chinese UI labels) */
unsigned world_aug_preset_count(void);
unsigned world_aug_get_preset(void);
void world_aug_cycle_preset(void);
const char *world_aug_preset_label(unsigned idx);

/* C ABI exports for Rust ImGui / Forge UI */
unsigned ml_aug_get_rare(void);
void ml_aug_set_rare(unsigned rare_tier);
unsigned ml_aug_get_level(unsigned kind);
unsigned ml_aug_try_set_level(unsigned kind, unsigned level);
unsigned ml_aug_used_slots(void);
unsigned ml_aug_max_slots(void);
unsigned ml_aug_slot_cost(unsigned kind, unsigned level);
unsigned ml_aug_remaining_slots(void);
unsigned ml_aug_get_enabled(void);
void ml_aug_set_enabled(unsigned enabled);
unsigned ml_aug_get_recovery_up(void);
void ml_aug_set_recovery_up(unsigned on);
void ml_aug_reset(void);
void ml_aug_bind_weapon(unsigned weapon_key, unsigned rare_tier);
unsigned ml_aug_get_weapon_key(void);

/* Gamepad-driven Iceborne augment menu (L+R+DRight hotkey, DUp/DDown select, A cycle) */
unsigned ml_aug_panel_visible(void);
void ml_aug_set_panel_visible(unsigned on);
void ml_aug_toggle_panel(void);
unsigned ml_aug_get_cursor(void);
void ml_aug_menu_input(unsigned pad_raw);

#endif
