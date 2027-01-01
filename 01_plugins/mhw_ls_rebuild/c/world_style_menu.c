#include "world_style_menu.h"
#include "world_style_save.h"
#include "world_augment.h"

/* Addresses relative to the retail GU main NSO. All UI calls here have only
 * integer/pointer arguments in r0-r3; there are no float or stack arguments. */
typedef uintptr_t Word;
typedef Word (*Call)(Word, Word, Word, Word);
typedef struct { void *target, *detour, *original, *context; void **cell; unsigned has_context; } Hook;
extern Hook forge_hook_create(void *, void *, void **);

static Word main_base, box_controller, preview_label;
static unsigned preview_slot, installed;
static unsigned aug_edit_mode, aug_edit_row, current_page, aug_slot_deny_notice;
static Call original_open, original_tick, original_description;
static Call original_large, original_small, original_preview, original_label;

enum { WORLD_ROW = 6, WORLD_NODE = 0x4e, GUILD_NODE = 7 };
static Word word(Word obj, unsigned off) { return *(Word *)(obj + off); }
static unsigned char *byte_at(Word obj, unsigned off) { return (unsigned char *)(obj + off); }
static Word native(unsigned offset, Word a, Word b, Word c, Word d)
{
    return ((Call)(main_base + offset))(a, b, c, d);
}
static const char *world_name(void)
{
    return "世界风格";
}
static void set_text(Word ui, unsigned node, unsigned part, const char *value)
{
    native(0x56ea08, ui, node, part, (Word)value);
}
static unsigned is_world_choice(Word record)
{
    Word manager = word(main_base, 0x1885b58);
    return record && manager && native(0x275a30, manager, 0, 0, 0) == record
        && *byte_at(record, 1241) == 0 && world_style_selected();
}
static void label_current(Word menu)
{
    unsigned world = word(menu, 104) == 0 && world_style_selected();
    native(0x56e530, menu, WORLD_NODE, 1, world);
    if (world) {
        native(0x56e530, menu, GUILD_NODE, 1, 0);
        set_text(menu, 0x55, 1, world_name());
    }
}
/* The description panel has seven rows. Keep the footer on rows 5-7
 * both before equipping the style and after switching control layouts. */
#define WORLD_FOOTER "B站演示\nhttps://www.bilibili.com/video/BV1mTC2zKE12/\n本MOD完全免费，请勿购买。"
static char desc_buf[1024];
static void copy_str(char **dst, const char *src, char *end)
{
    while (*src && *dst < end) *(*dst)++ = *src++;
}
static void copy_uint(char **dst, unsigned val, char *end)
{
    char tmp[12];
    unsigned n = 0;
    if (val == 0) {
        if (*dst < end) *(*dst)++ = '0';
        return;
    }
    while (val > 0 && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    }
    while (n > 0 && *dst < end) *(*dst)++ = tmp[--n];
}
/* Iceborne augment list order (excludes Decoration Slot upgrade for save safety). */
static const unsigned char AUG_MENU_KIND[AUG_KIND_COUNT] = {
    AUG_ATTACK,
    AUG_AFFINITY,
    AUG_DEFENSE,
    AUG_HEALTH,
    AUG_ELEMENT
};
static const char *const AUG_MENU_NAME[AUG_KIND_COUNT] = {
    "攻击力强化",
    "会心率强化",
    "防御力强化",
    "赋予回复能力",
    "属性/异常强化"
};
/* Next-level boost text. Health H3 rates provisional empirical GU adaptation. */
static const char *const AUG_NEXT_DESC[AUG_KIND_COUNT][5] = {
    { "0->5",     "5->10",    "10->15",    "15->20",    "20(满)" },
    { "0%->10%",  "10%->15%", "15%->20%",  "20%->25%",  "25%(满)" },
    { "0->15",    "15->25",   "25->35",    "35->50",    "50(满)" },
    { "0->7.5%",  "7.5->9%",  "9->11%",    "11->14%",   "14%(试)" },
    { "0->3",     "3->6",     "6->9",      "9->12",     "12(满)" }
};
static const char *const AUG_ROMAN[5] = { "", "I", "II", "III", "IV" };
static void aug_refresh_enabled(void)
{
    if (!world_aug_binding_valid()) {
        world_aug_set_enabled(0u);
        return;
    }
    unsigned any = 0u;
    for (unsigned i = 0; i < AUG_KIND_COUNT; ++i)
        if (world_aug_get_level(i) > 0u) any = 1u;
    world_aug_set_enabled(any);
}
/* Proportional glyph width estimator in tenths of a pixel (calibrated from v1.4.8 screenshot). */
static unsigned utf8_px10_width(const char *s)
{
    unsigned w = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p < 0x80u) {
            unsigned char ch = *p++;
            if (ch == ' ') w += 83u;       /* measured 8.29px avg across all 5 rows */
            else if (ch == 'I') w += 70u;
            else if (ch == '.') w += 140u;
            else if (ch == '-') w += 120u;
            else if (ch == '/') w += 140u;
            else if (ch == '(' || ch == ')') w += 110u;
            else if (ch == '>') w += 180u;
            else if (ch == '+') w += 170u;
            else if (ch == '%') w += 260u;
            else w += 155u; /* digits 0-9 */
        } else if ((*p & 0xE0u) == 0xC0u) {
            w += 155u;
            p += 2;
        } else if ((*p & 0xF0u) == 0xE0u) {
            w += 278u; /* measured ~27.8px per CJK glyph */
            p += 3;
        } else {
            w += 278u;
            p += 4;
        }
    }
    return w;
}
static void copy_spaces_to_px10(char **dst, unsigned *cur_px10, unsigned target_px10, char *end)
{
    if (*cur_px10 >= target_px10) return;
    unsigned gap = target_px10 - *cur_px10;
    unsigned n = (gap + 41u) / 83u; /* round to nearest 8.3px ASCII space */
    while (n > 0 && *dst < end) {
        *(*dst)++ = ' ';
        *cur_px10 += 83u;
        --n;
    }
}
static void copy_hex2(char **dst, unsigned val, char *end)
{
    static const char HEX[] = "0123456789ABCDEF";
    if (*dst < end) *(*dst)++ = HEX[(val >> 4) & 0xFu];
    if (*dst < end) *(*dst)++ = HEX[val & 0xFu];
}
extern void world_weapon_refresh_for_menu(void);
static void copy_gu_rare_label(char **dst, char *end)
{
    unsigned raw = world_aug_get_raw_mrare();
    int gr = world_aug_get_gu_rare();
    if (raw == 0x0Au) {
        copy_str(dst, "GU Rare X", end);
    } else if (raw == 0x09u) {
        copy_str(dst, "GU Rare 10", end);
    } else if (gr > 0) {
        copy_str(dst, "GU Rare ", end);
        copy_uint(dst, (unsigned)gr, end);
    } else {
        copy_str(dst, "太刀(mRare未确认)", end);
    }
}
static const char *augment_description(void)
{
    world_weapon_refresh_for_menu();
    char *p = desc_buf;
    char *end = desc_buf + sizeof(desc_buf) - 1;
    if (!world_aug_identity_valid()) {
        copy_str(&p, "武器无法识别\n请确认已装备太刀 (状态码:", end);
        copy_uint(&p, world_aug_get_last_wd_status(), end);
        copy_str(&p, ")", end);
        *p = '\0';
        return desc_buf;
    }
    if (!world_aug_tier_valid()) {
        int gr = world_aug_get_gu_rare();
        copy_str(&p, "已识别 ", end);
        copy_gu_rare_label(&p, end);
        if (gr >= 1 && gr <= 7) {
            copy_str(&p, "\n仅对Rare 8-X开放强化\nID:", end);
        } else {
            copy_str(&p, "\n客制强化暂未开放\nID:", end);
        }
        copy_uint(&p, world_aug_get_equip_id(), end);
        copy_str(&p, "  mRare:0x", end);
        copy_hex2(&p, world_aug_get_raw_mrare(), end);
        *p = '\0';
        return desc_buf;
    }
    /* Fixed left-edge column anchors matching Row 1 ("0->5" and "需要3槽"). */
    enum { COL2_PX10 = 3845, COL3_PX10 = 7311 };
    for (unsigned i = 0; i < AUG_KIND_COUNT; ++i) {
        unsigned kind = AUG_MENU_KIND[i];
        unsigned lv = world_aug_get_level(kind);
        if (lv > 4u) lv = 4u;
        unsigned cur_px10 = 0;

        /* Left column: cursor (both ~25-26px wide) + skill name + Roman numeral */
        char col1[48];
        char *c1 = col1, *c1_end = col1 + sizeof(col1) - 1;
        copy_str(&c1, i == aug_edit_row ? "> " : "   ", c1_end);
        copy_str(&c1, AUG_MENU_NAME[i], c1_end);
        copy_str(&c1, AUG_ROMAN[lv], c1_end);
        *c1 = '\0';
        copy_str(&p, col1, end);
        cur_px10 += utf8_px10_width(col1);

        /* Middle column: left-aligned directly under Row 1 "0->5" */
        const char *delta = kind == AUG_HEALTH && !world_h2_available() ? "暂未开放" : AUG_NEXT_DESC[i][lv];
        unsigned w2 = utf8_px10_width(delta);
        unsigned target_d = COL2_PX10;
        if (target_d < cur_px10 + 83u) target_d = cur_px10 + 83u;
        copy_spaces_to_px10(&p, &cur_px10, target_d, end);
        copy_str(&p, delta, end);
        cur_px10 += w2;

        /* Right column: left-aligned directly under Row 1 "需要3槽" */
        if (lv < 4u && (kind != AUG_HEALTH || world_h2_available())) {
            unsigned need = world_aug_slot_cost(kind, lv + 1u) - world_aug_slot_cost(kind, lv);
            char col3[24];
            char *c3 = col3, *c3_end = col3 + sizeof(col3) - 1;
            copy_str(&c3, "需要", c3_end);
            copy_uint(&c3, need, c3_end);
            copy_str(&c3, "槽", c3_end);
            *c3 = '\0';
            unsigned target_r = COL3_PX10;
            if (target_r < cur_px10 + 83u) target_r = cur_px10 + 83u;
            copy_spaces_to_px10(&p, &cur_px10, target_r, end);
            copy_str(&p, col3, end);
        }
        copy_str(&p, "\n", end);
    }
    copy_str(&p, "剩余可用槽数:", end);
    copy_uint(&p, world_aug_remaining_slots(), end);
    copy_str(&p, "  ", end);
    copy_gu_rare_label(&p, end);
    if (aug_slot_deny_notice)
        copy_str(&p, " (槽位不足)", end);
    copy_str(&p, "\n无属性请设属性0，否则混搭可能无效；客制仅本次保留。", end);
    *p = '\0';
    return desc_buf;
}
static const char *control_description(void)
{
    if (aug_edit_mode && world_style_selected())
        return augment_description();
    char *p = desc_buf;
    char *end = desc_buf + sizeof(desc_buf) - 1;
    if (!world_style_selected()) {
        copy_str(&p, "使用太刀时，可从攻击派生特殊纳刀与居合。\n装备世界风格后，按 X 切操作，按 L/R 翻至第2页客制。\n\n\n" WORLD_FOOTER, end);
    } else {
        copy_str(&p, world_split_controls() ? "当前操作：世界（X切GU，L/R第2页客制）\n\n" : "当前操作：GU（X切世界，L/R第2页客制）\n\n", end);
        copy_str(&p, WORLD_FOOTER, end);
    }
    *p = '\0';
    return desc_buf;
}
static void refresh_panel_text(Word down)
{
    if (aug_edit_mode && world_style_selected()) {
        set_text(down, 2, 2, "客制强化  (A升级 B降级 L/R返回第1页)");
    } else {
        set_text(down, 2, 2, "世界风格  by_幼刀CDD&阿彦少爷");
    }
    set_text(down, 3, 2, control_description());
}
#undef WORLD_FOOTER
static Word description(Word down, Word kind, Word row, Word page)
{
    if (!installed || !box_controller || down != word(box_controller, 8) ||
        kind != 0 || row != WORLD_ROW)
        return original_description(down, kind, row, page);
    /* Refresh the panel's native visibility and page state using a valid row.
     * The original has six-element description tables for this list. */
    (void)page;
    (void)current_page;
    Word result = original_description(down, kind, 0, aug_edit_mode ? 1 : 0);
    refresh_panel_text(down);
    return result;
}
static void extend_list(Word box, unsigned restore_selection)
{
    Word menu = word(box, 4), list = word(menu, 88);
    Word cursor = box + 12;
    unsigned row = *byte_at(cursor, 13);
    native(0x54edec, cursor, WORLD_ROW + 1, 1, 0);
    *byte_at(cursor, 13) = restore_selection && word(menu, 104) == 0 && world_style_selected()
        ? WORLD_ROW : row;
    native(0x5c5500, list, WORLD_ROW + 1, 0, 0);
    set_text(menu, WORLD_NODE, 2, world_name());
    label_current(menu);
    native(0x548e24, box, 0, 0, 0);
}
static Word open_menu(Word box, Word menu, Word down, Word flags)
{
    Word result = original_open(box, menu, down, flags);
    if (installed && menu && down && word(box, 128) == 1) {
        box_controller = box;
        extend_list(box, 1);
    }
    return result;
}
static void begin_confirmation(Word box)
{
    *byte_at(box, 120) = 0;
    *(Word *)(box + 128) = 2;
    native(0x54ecc0, box + 12, 0, 0, 0);
    native(0x54ecc0, box + 84, 0, 0, 0);
    native(0x54f260, 0, 1, 0, 0);
    native(0x54ecc0, box + 12, 1, 0, 0);
    native(0x54ecc0, box + 84, 1, 0, 0);
}
static Word box_tick(Word box, Word b, Word c, Word d)
{
    if (!installed || box != box_controller)
        return original_tick(box, b, c, d);
    unsigned state = word(box, 128), row = *byte_at(box, 25);
    unsigned world_row = row == WORLD_ROW;
    if (state == 1) {
#if ML_WORLD_COMBAT
        extern void ml_world_credit(void);
        if (world_row) ml_world_credit();
#endif
        Word pad = word(main_base, 0x188c670);
        unsigned can_aug = pad && world_row && world_style_selected() && word(word(box,4),104)==0;
        if (aug_edit_mode && !can_aug)
            aug_edit_mode = 0;
        if (can_aug && aug_edit_mode) {
            unsigned btn = word(pad, 27644);
            if (btn & 0x0010u) { /* D-Up: cycle inside Level-3 augment list only */
                aug_slot_deny_notice = 0u;
                aug_edit_row = (aug_edit_row + AUG_KIND_COUNT - 1u) % AUG_KIND_COUNT;
                refresh_panel_text(word(box, 8));
                native(0x54f260, 0, 1, 0, 0);
            } else if (btn & 0x0040u) { /* D-Down: cycle inside Level-3 augment list only */
                aug_slot_deny_notice = 0u;
                aug_edit_row = (aug_edit_row + 1u) % AUG_KIND_COUNT;
                refresh_panel_text(word(box, 8));
                native(0x54f260, 0, 1, 0, 0);
            } else if (btn & 0x2000u) { /* A: cycle selected skill 0 -> 1 -> 2 -> 3 -> 4 -> 0 */
                if (world_aug_binding_valid()) {
                    unsigned kind = AUG_MENU_KIND[aug_edit_row];
                    unsigned cur = world_aug_get_level(kind);
                    if(kind==AUG_HEALTH&&!cur&&!world_h2_available()){
                        aug_slot_deny_notice=0u;
                        refresh_panel_text(word(box,8));
                        native(0x54f260,0,1,0,0);
                        return 1;
                    }
                    unsigned next = kind == AUG_HEALTH && !world_h2_available() ? 0u : (cur + 1u) % 5u;
                    if (next == 0u) {
                        world_aug_try_set_level(kind, 0u);
                        aug_slot_deny_notice = 0u;
                    } else if (world_aug_try_set_level(kind, next)) {
                        aug_slot_deny_notice = 0u;
                    } else {
                        /* Insufficient slots: keep current level; only IV->0 wraps. */
                        aug_slot_deny_notice = 1u;
                    }
                    aug_refresh_enabled();
                    extern void ml_aug_log_set(unsigned kind, unsigned lv, unsigned rem);
                    ml_aug_log_set(kind, world_aug_get_level(kind), world_aug_remaining_slots());
                } else {
                    aug_slot_deny_notice = 0u;
                }
                refresh_panel_text(word(box, 8));
                native(0x54f260, 0, 1, 0, 0);
            } else if (btn & (0x0100u | 0x0200u)) { /* L / R: back to Page 1 */
                aug_slot_deny_notice = 0u;
                aug_edit_mode = 0;
                current_page = 0;
                original_description(word(box, 8), 0, 0, 0);
                refresh_panel_text(word(box, 8));
                native(0x54f260, 0, 1, 0, 0);
            } else if (btn & 0x4000u) { /* B: decrement selected skill (>0), else back to Page 1 */
                unsigned kind = AUG_MENU_KIND[aug_edit_row];
                unsigned cur = world_aug_binding_valid() ? world_aug_get_level(kind) : 0u;
                if (cur > 0u) {
                    if (world_aug_try_set_level(kind, kind == AUG_HEALTH && !world_h2_available() ? 0u : cur - 1u)) {
                        aug_slot_deny_notice = 0u;
                        aug_refresh_enabled();
                        extern void ml_aug_log_set(unsigned kind, unsigned lv, unsigned rem);
                        ml_aug_log_set(kind, world_aug_get_level(kind), world_aug_remaining_slots());
                    } else {
                        /* Decrement failed: re-read actual state before refreshing UI. */
                        aug_slot_deny_notice = 0u;
                        (void)world_aug_get_level(kind);
                        aug_refresh_enabled();
                    }
                } else {
                    aug_slot_deny_notice = 0u;
                    aug_edit_mode = 0;
                    current_page = 0;
                    original_description(word(box, 8), 0, 0, 0);
                }
                refresh_panel_text(word(box, 8));
                native(0x54f260, 0, 1, 0, 0);
            }
            return 1; /* Lock D-Pad & menu while in Level-3 augment mode */
        }
        if (can_aug && (word(pad, 27644) & 0x1000u)) {
            world_toggle_controls();
            refresh_panel_text(word(box, 8));
            native(0x54f260, 0, 1, 0, 0);
            return 1;
        }
        if (can_aug && (word(pad, 27644) & (0x0100u | 0x0200u))) {
            aug_edit_mode = 1;
            current_page = 1;
            original_description(word(box, 8), 0, 0, 1);
            refresh_panel_text(word(box, 8));
            native(0x54f260, 0, 1, 0, 0);
            return 1;
        }
        if (pad && (word(pad, 27644) & 0x2000u) &&
            (world_row || (row == 0 && world_style_selected()))) {
            if (world_row && world_style_selected() && word(word(box, 4), 104) == 0) {
                *byte_at(box, 25) = 0;
                return original_tick(box, b, c, d);
            }
            begin_confirmation(box);
            return 1;
        }
    }
    /* Only the cursor uses 6. GU's apply path indexes a six-row table and
     * passes the result to the equipment, arts and actor dispatch routines. */
    if (state == 3 && world_row)
        *byte_at(box, 25) = 0;
    Word result = original_tick(box, b, c, d);
    unsigned next = word(box, 128);
    if (state == 3 && next == 4)
        world_style_select(world_row);
    if (next == 1 && next != state)
        extend_list(box, 0);
    if (next == 5 && next != state)
        label_current(word(box, 4));
    if (!next) {
        box_controller = 0;
        aug_edit_mode = 0;
        current_page = 0;
    }
    return result;
}
static Word status_large(Word ui, Word record, Word detail, Word d)
{
    Word result = original_large(ui, record, detail, d);
    if (installed && is_world_choice(record)) {
        set_text(ui, 0x5c, 1, world_name());
        Word cursor = word(ui, 80);
        if (detail && cursor && *byte_at(cursor, 13) == 0) {
            set_text(ui, 0x14, 1, world_name());
            set_text(ui, 0x14, 2, "使用太刀时，可从攻击派生特殊纳刀与居合。");
        }
    }
    return result;
}
static Word status_small(Word ui, Word b, Word c, Word d)
{
    Word result = original_small(ui, b, c, d);
    if (installed && is_world_choice(word(ui, 76)))
        set_text(ui, 0x69, 2, world_name());
    return result;
}
static Word preview_bind(Word panel, Word slot, Word c, Word d)
{
    Word result = original_preview(panel, slot, c, d);
    preview_label = native(0x65cb3c, panel, 22, 0, 0);
    preview_slot = slot;
    /* My Set's expanded panel uses a formatted text line on child 21. */
    if (installed && word(panel, 840) && world_style_set_selected(slot)) {
        Word ui = native(0x65cb3c, panel, 21, 0, 0);
        if (ui && word(ui, 76) == panel + 3052 && *byte_at(panel + 3052, 1241) == 0)
            set_text(ui, 2, 3, world_name());
    }
    return result;
}
static Word preview_paint(Word ui, Word b, Word c, Word d)
{
    Word result = original_label(ui, b, c, d);
    if (installed && ui == preview_label && word(ui, 76) == 0 && world_style_set_selected(preview_slot))
        set_text(ui, 0, 3, world_name());
    return result;
}
static unsigned hook(unsigned offset, Call replacement, Call *original)
{
    forge_hook_create((void *)(main_base + offset), (void *)replacement, (void **)original);
    return *original != 0;
}
unsigned world_style_menu_install(uintptr_t base)
{
    if (installed) return 1;
    main_base = base;
    installed = hook(0x6394b8, description, &original_description)
        && hook(0x62fb78, status_large, &original_large)
        && hook(0x633450, status_small, &original_small)
        && hook(0x72d3d8, preview_bind, &original_preview)
        && hook(0x58a44c, preview_paint, &original_label)
        && hook(0x5490fc, box_tick, &original_tick)
        && hook(0x548b7c, open_menu, &original_open);
    return installed;
}
