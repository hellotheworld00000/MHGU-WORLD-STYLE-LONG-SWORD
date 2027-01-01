/* Included in the guarded native adapter. Private actions never enter GU's
 * stock weapon switch. Native hurt/scene requests retain their destination. */
static WState world;
#include "world_gauge_gain.h"
static unsigned world_normal_gauge_tenths;
static NativeCall world_original_gauge_gain;
/* Native base gains before the shared style multiplier. */
static unsigned world_basic_gain(void)
{
    if(world.move!=W_GROUND)return 0;
    switch(world.source){
    case 101:case 103:case 127:case 128:return 28;
    case 102:return 25;
    case 105:case 107:return 13;
    default:return 0;
    }
}
static u32 world_gauge_gain(void *a,u32 amount,u32 c,u32 d)
{
    int gain=(int)amount;
    unsigned own=local_guild(a)&&world.actor==(u32)(uptr)a&&world.epoch==byte(a,AREA)&&
        (int16_t)u16(a,HP)>0 && (world_basic_gain() || (!world.move && world_normal_gauge_action(u16(a,STATE),u16(a,ACTION))));
    unsigned before=own?word(a,0x2780):0;
    if(own&&before<100)gain=world_normal_gauge_gain(gain,&world_normal_gauge_tenths);
    u32 result=world_original_gauge_gain(a,(u32)gain,c,d);
    if(own){
        if(word(a,0x2780)>=100)world_normal_gauge_tenths=0;
        if((int)amount>0)log_event("world_normal_gain",(u32)(uptr)a,amount,(u32)gain,(before<<16)|word(a,0x2780));
    }
    return result;
}
static unsigned world_loop_actor,world_loop_epoch,world_loop_action,world_loop_facing;
static void world_loop_heading(void *a)
{
    if(!world_loop_actor)return;
    if(world_loop_actor!=(u32)(uptr)a||world_loop_epoch!=byte(a,AREA)||
       u16(a,STATE)!=16||u16(a,ACTION)!=world_loop_action||(int16_t)u16(a,HP)<=0||world.move){
        world_loop_actor=0;return;
    }
    put(a,HEADING,world_loop_facing);put(a,TARGET,world_loop_facing);
}
#include "world_blend.h"
static float world_entry_blend;
static void *world_run_actor;
static unsigned world_run_epoch,world_run_generation;
static void *world_idle_actor;static unsigned world_idle_motion,world_idle_epoch;
static float world_entry_start,world_entry_speed=1;
#if ML_WORLD_INPUT_VM && ML_WORLD_INPUT_TRACE
static unsigned world_input_trace_sample,world_input_trace_actor,world_input_trace_flags[5];
static void world_input_trace(void *a,const WObservation *o)
{
    if(world_input_trace_sample==sample_sequence&&world_input_trace_actor==(u32)(uptr)a)return;
    if(world_input_trace_actor!=(u32)(uptr)a){
        world_input_trace_actor=(u32)(uptr)a;
        for(unsigned i=0;i<5;++i)world_input_trace_flags[i]=0;
        log_event("world_input_vm",(u32)(uptr)a,1,0,0);
    }
    world_input_trace_sample=sample_sequence;
    const WCommands *c=&world.controls.commands;
    static const unsigned commands[]={25,32,39,53,60};
    unsigned source=w_source(o->base.motion);
    if((o->state==1||o->state==2)&&o->base.native_action<=5)source=1;
    const WEvent *e=w_event(source,o->base.animation_frame);
    for(unsigned i=0;i<5;++i){
        unsigned id=commands[i],word=id/32,bit=1u<<(id%32);
        unsigned flags=((c->raw[word]&bit)!=0)|(((c->observed[word]&bit)!=0)<<1)|
            (((c->buffered[word]&bit)!=0)<<2)|(((c->executable[word]&bit)!=0)<<3)|
            (((c->raw_executable[word]&bit)!=0)<<4);
        unsigned p=world_command_bits[id];unsigned permission=e?(e->input[(p-1)/32]>>((p-1)%32))&3:0;
        unsigned record=flags|(o->base.held<<8)|(permission<<16);
        if(record==world_input_trace_flags[i])continue;
        world_input_trace_flags[i]=record;
        log_event("world_input_command",(u32)(uptr)a,id|(source<<8),
            record,(u32)(o->base.animation_frame*1000));
    }
}
#endif
/* Preserve a native solo request until its raw key has matured AND source
 * TIML permits execution. The raw-key clock already ran during recovery. */
static struct {unsigned active,actor,epoch,motion,generation,action,flags,button,owner_action,owner_state;} world_r_gate;
#include "world_hits.h"
enum { MV_NATIVE, MV_STEP, MV_OVERHEAD, MV_AIR, MV_PAID, MV_FORESIGHT };
#include "world_mv_rows.h"
static void *(*world_original_hdp)(void *, unsigned);

static void *world_style_hdp(void *a, unsigned row)
{
    if ((row > 30 && row != 91 && row != 96 && row != 105) ||
        !local_guild(a) || u16(a, STATE) != 16)
        return world_original_hdp(a, row);
    void *resource = (void *)(uptr)word(a, 0x3198);
    void *table = resource ? (void *)(uptr)word(resource, 0x64) : 0;
    if (!table || word(table, 0) != 0x00504448 || word(table, 8) != WORLD_MV_ROWS)
        return world_original_hdp(a, row);
    unsigned action = u16(a, ACTION), route = MV_NATIVE;
    if (row >= 85) {
        if (a != (void *)(uptr)world.actor || !w_private(16, action))
            return world_original_hdp(a, row);
        if (row == 96 && world.move == W_FORESIGHT && world.foresight_gauge)
            route = MV_FORESIGHT;
        else if ((row == 91 || row == 105) && world.move == W_GROUND && world.spirit_paid)
            route = MV_PAID;
        else
            return world_original_hdp(a, row);
    } else if ((action >= 32 && action <= 47) || (action >= 63 && action <= 81)) {
        route = MV_AIR;
    } else if (w_guild_attack(action) || action == 31) {
        if (row == 1 || row == 3) {
            unsigned source = w_guild_source(16, action, u16(a, MOTION));
            if (source == 101) route = MV_STEP;
            else if (source == 102) route = MV_OVERHEAD;
        }
    } else {
        return world_original_hdp(a, row);
    }
    unsigned selected = row;
    for (unsigned i = 0; i < sizeof(world_mv_rows) / sizeof(*world_mv_rows); ++i) {
        if (world_mv_rows[i].row == row && world_mv_rows[i].route == route) {
            selected = world_mv_rows[i].clone;
            break;
        }
    }
    void *record = world_original_hdp(a, selected);
    static unsigned last_key;
    unsigned key = (selected << 16) | u16(a, MOTION);
    if (record && last_key != key) {
        last_key = key;
        log_event("world_mv", u16(a, MOTION), row, selected, u16(record, 4));
    }
    return record;
}
static unsigned world_bound,world_bound_actor,world_bound_action,world_last_sample;
static float world_regen,world_helm_regen,world_regen_fraction;
static float world_regen_hud_frame;
static void (*world_original_spirit_hud)(void *);
static void world_spirit_hud(void *hud)
{
    extern void ml_gauge_glow(unsigned);
    ml_gauge_glow(0);
    world_original_spirit_hud(hud);
    float remaining=world_regen>world_helm_regen?world_regen:world_helm_regen;
    if(remaining<=0)return;
    void *a=(void *)(uptr)world.actor;
    if(!local_guild(a)||byte(a,AREA)!=world.epoch||(int16_t)u16(a,HP)<=0)return;
    /* Sampled warm white peak and envelope in the World training recording. */
    float frame=world_regen_hud_frame;
    float strength=frame<20?0:frame<25?(frame-20)*0.14f:
        frame<35?0.7f+(frame-25)*0.03f:frame<55?(55-frame)*0.05f:0;
    unsigned gauge=word(a,0x2780);
    if(strength>0&&gauge<=100)ml_gauge_glow((gauge<<8)|(unsigned)(strength*255));

}
static void set_real(void *a,u32 at,float x){*(float *)((uptr)a+at)=x;}
static float world_regen_elapsed(float *remaining,float dt)
{
    float elapsed=*remaining<dt?*remaining:dt;
    *remaining-=elapsed;
    return elapsed;
}

/* Tick on the same simulation clock as the native spirit rank, including
 * damage reactions that do not dispatch the long sword action controller. */
static void world_regen_tick(void *a)
{
    if(world_regen<=0 && world_helm_regen<=0){world_regen_hud_frame=0;return;}
    if(world.actor!=(uptr)a || byte(a,AREA)!=world.epoch)return;
    float frames=real(a,0x1c),dt=frames/60.f;
    if(!(dt>0 && dt<.5f))return;
    world_regen_hud_frame+=frames;
    if(world_regen_hud_frame>=61.f)world_regen_hud_frame-=61.f;
    float used=world_regen_elapsed(&world_regen,dt);
    used+=world_regen_elapsed(&world_helm_regen,dt);
    world_regen_fraction+=used*(100.f/15.f);
    unsigned points=(unsigned)world_regen_fraction;
    if(!points)return;
    world_regen_fraction-=(float)points;
    unsigned gauge=word(a,0x2780),next=gauge+points;
    put(a,0x2780,next>100?100:next);
    if(next>=100)world_regen_fraction=0;
    if(gauge<100 && next>=100){
        typedef void (__attribute__((pcs("aapcs-vfp"))) *FullGauge)(void *,float);
        ((FullGauge)(main_base+0x119ee7c))(a,1800.f);
    }
}

/* ATTACK A3: only the already-proven local native record may reach here.
 * Native def94 stores level-specific base at record+150 (equip+14c).
 * e23c8 stores nominal at record+33e (equip+33a); e6890 copies to
 * active +320 and optionally secondary +328. Signed halfword bit patterns
 * packed high/low, not scaled, clamped, or interpreted as damage. */
typedef struct {u32 base_nominal,active_secondary;} WA3Raw;
static WA3Raw world_a3_raw(void *record)
{
    u32 base=u16(record,0x150),nominal=u16(record,0x33e);
    u32 active=u16(record,0x320),secondary=u16(record,0x328);
    WA3Raw out={(base<<16)|nominal,(active<<16)|secondary};
    return out;
}

/* Temporary read-only weapon identity / mRare diagnostic.
 * Runs from the guarded local-hunter update path; it never changes game or
 * augment state. Every snapshot is emitted only when one of its fields changes.
 */
static void world_weapon_diag_tick(void *a)
{
    enum {
        WD_NO_PLAYER_MANAGER = 1,
        WD_STATE_UNSUPPORTED = 2,
        WD_RECORD_MISMATCH = 3,
        WD_ITEM_MISMATCH = 4,
        WD_NOT_LONG_SWORD = 5,
        WD_NO_EQUIP_MANAGER = 6,
        WD_NO_SUBTABLE = 7,
        WD_BAD_TABLE = 8,
        WD_INDEX_RANGE = 9,
        WD_ADDRESS_OVERFLOW = 10,
        WD_BAD_VTABLE = 11,
        WD_NATIVE_LOOKUP_MISMATCH = 12,
        WD_SUCCESS = 13,
        WD_LOCAL_ACTOR_MISMATCH = 14
    };
    typedef void *(*WDiagLocalActor)(void *);
    typedef void *(*WDiagRecord)(void *);
    typedef void *(*WDiagEquipItem)(void *, unsigned);
    typedef void *(*WDiagWeaponLookup)(void *, void *);
    static u32 previous[20];
    static unsigned previous_valid, serial;
    static u32 last_sample_sequence=0xffffffffu;
    if(last_sample_sequence==sample_sequence)return;
    last_sample_sequence=sample_sequence;
    if(world_aug_consume_slot_deny_flag())
        log_event("aug_slot_deny",world_aug_get_weapon_key(),world_aug_remaining_slots(),world_aug_get_rare(),world_aug_binding_valid());
    u32 v[20]={0};
    v[1]=(u32)(uptr)a;

    void *player_mgr=*(void **)(main_base+0x1885b58);
    if(!player_mgr || ((uptr)player_mgr&3u)){
        v[0]=WD_NO_PLAYER_MANAGER;
        goto emit;
    }
    v[2]=(u32)(uptr)player_mgr;
    {
        void *local_actor=((WDiagLocalActor)(main_base+0x2772c4))(player_mgr);
        v[4]=(u32)(uptr)local_actor;
        if(!local_actor || local_actor!=a){
            static u32 last_skip_actor;
            world_aug_set_last_wd_status(WD_LOCAL_ACTOR_MISMATCH);
            world_aug_invalidate_binding();
            if(last_skip_actor!=(u32)(uptr)a){
                last_skip_actor=(u32)(uptr)a;
                log_event("aug_wd_skip",WD_LOCAL_ACTOR_MISMATCH,(u32)(uptr)a,(u32)(uptr)local_actor,sample_sequence);
            }
            return;
        }
    }
    v[3]=byte(player_mgr,0x9c5c);
    if(v[3]!=0){
        v[0]=WD_STATE_UNSUPPORTED;
        goto emit;
    }
    {
        void *expected_record=(void *)((uptr)player_mgr+0x7c);
        void *record=((WDiagRecord)(main_base+0x275a30))(player_mgr);
        v[5]=(u32)(uptr)record;
        if(record!=expected_record){
            v[0]=WD_RECORD_MISMATCH;
            goto emit;
        }
        if(((uptr)record&3u)!=0){
            v[0]=WD_RECORD_MISMATCH;
            goto emit;
        }
        void *expected_item=(void *)((uptr)record+0x18);
        void *item=((WDiagEquipItem)(main_base+0xdf814))((void *)((uptr)record+4u),0);
        v[6]=(u32)(uptr)item;
        if(item!=expected_item){
            v[0]=WD_ITEM_MISMATCH;
            goto emit;
        }
        v[7]=u16(item,4);
        v[8]=v[7]&0x1fu;
        v[9]=(v[7]>>5)&0x1fu;
        v[10]=u16(item,6);
        v[11]=u16(item,8);
    }
    if(v[8]!=0x0e){
        v[0]=WD_NOT_LONG_SWORD;
        goto emit;
    }
    {
        void *equip_mgr=*(void **)(main_base+0x1856b18);
        v[12]=(u32)(uptr)equip_mgr;
        if(!equip_mgr || ((uptr)equip_mgr&3u)){
            v[0]=WD_NO_EQUIP_MANAGER;
            goto emit;
        }
        void *subtable=*(void **)((uptr)equip_mgr+0x68);
        v[13]=(u32)(uptr)subtable;
        if(!subtable || ((uptr)subtable&3u)){
            v[0]=WD_NO_SUBTABLE;
            goto emit;
        }
        v[14]=word(subtable,0x64);
        void *base=(void *)(uptr)word(subtable,0x6c);
        v[15]=(u32)(uptr)base;
        if(v[14]==0 || !base || ((uptr)base&3u)){
            v[0]=WD_BAD_TABLE;
            goto emit;
        }
        if(v[10]>=v[14]){
            v[0]=WD_INDEX_RANGE;
            goto emit;
        }
        {
            uptr offset=(uptr)v[10]*0x28u;
            uptr max_addr=~(uptr)0;
            if((uptr)base>max_addr-offset-0x10u){
                v[0]=WD_ADDRESS_OVERFLOW;
                goto emit;
            }
            void *wep_obj=(void *)((uptr)base+offset);
            v[16]=(u32)(uptr)wep_obj;
            v[17]=word(wep_obj,0);
            if(v[17]!=(u32)(main_base+0x1739a4c)){
                v[0]=WD_BAD_VTABLE;
                goto emit;
            }
            void *native_obj=((WDiagWeaponLookup)(main_base+0x13f03c))(equip_mgr,(void *)(uptr)v[6]);
            v[18]=(u32)(uptr)native_obj;
            if(native_obj!=wep_obj){
                v[0]=WD_NATIVE_LOOKUP_MISMATCH;
                goto emit;
            }
            /* Re-read identity inputs to reject an equipment change mid-sample. */
            if(*(void **)(main_base+0x1885b58)!=player_mgr ||
               ((WDiagLocalActor)(main_base+0x2772c4))(player_mgr)!=a ||
               byte(player_mgr,0x9c5c)!=0 ||
               u16((void *)(uptr)v[6],4)!=(unsigned)v[7] ||
               u16((void *)(uptr)v[6],6)!=(unsigned)v[10] ||
               u16((void *)(uptr)v[6],8)!=(unsigned)v[11] ||
               *(void **)(main_base+0x1856b18)!=equip_mgr ||
               *(void **)((uptr)equip_mgr+0x68)!=subtable ||
               word(subtable,0x64)!=v[14] ||
               *(void **)((uptr)subtable+0x6c)!=base){
                v[0]=WD_ITEM_MISMATCH;
                goto emit;
            }
            v[0]=WD_SUCCESS;
            /* Raw mRare byte from cWeapon07BaseData+0x0F. */
            v[19]=byte(wep_obj,0x0f);
        }
    }
emit:
    world_aug_set_last_wd_status(v[0]);
    if(v[0]==WD_SUCCESS){
        unsigned ok=world_aug_set_weapon_identity(v[8],v[10],v[19]);
        if(!ok && world_aug_consume_pool_full_flag()){
            log_event("aug_pool_full",world_aug_make_weapon_key(v[8],v[10]),world_aug_pool_count(),world_aug_pool_full_count(),v[19]);
        }
    }else{
        /* True read failure: invalidate both identity and tier binding (pool preserved). */
        world_aug_invalidate_binding();
    }
    if(previous_valid){
        unsigned same=1;
        for(unsigned i=0;i<20;++i)if(previous[i]!=v[i]){same=0;break;}
        if(same)return;
    }
    for(unsigned i=0;i<20;++i)previous[i]=v[i];
    previous_valid=1;
    ++serial;
    log_event("aug_wdiag_ctx",serial,v[0],v[3],v[1]);
    log_event("aug_wdiag_record",serial,v[2],v[4],v[5]);
    log_event("aug_wdiag_item",serial,v[6],v[7],v[8]);
    log_event("aug_wdiag_ids",serial,v[9],v[10],v[11]);
    log_event("aug_wdiag_table",serial,v[12],v[13],v[14]);
    log_event("aug_wdiag_base",serial,v[15],v[16],v[17]);
    if(v[0]==WD_SUCCESS){
        /* DEF-B2: observe the native defense stat only in the existing
         * validated local identity snapshot; replace one redundant success
         * log, never change the snapshot budget, native values or binding.
         * Local state0 register sets actor+13c4=manager+7c (275c70/275e1c),
         * owner at record+50c (275d7c/26fd90); signed +34a feeds defense
         * formula in 175d1c,176574,179218. Do not use unknown records. */
        u32 reason=0u,raw_def=0u;
        uptr rp=(uptr)v[5],max_addr=~(uptr)0;
        if(!a||((uptr)a&3u)||(uptr)a>max_addr-0x13d0u||
           v[4]!=(u32)(uptr)a||word(a,0)!=main_base+VT||!(word(a,0x13cc)&1u)){
            reason=1u;
        }else if(!player_mgr||((uptr)player_mgr&3u)||
                 (uptr)player_mgr>max_addr-0x9c5du||
                 !rp||(rp&3u)||rp>max_addr-0x510u||
                 *(void **)(main_base+0x1885b58)!=player_mgr||
                 byte(player_mgr,0x9c5c)!=0u||rp!=(uptr)player_mgr+0x7cu){
            reason=2u;
        }else if((uptr)word(a,0x13c4)!=rp){
            reason=3u;
        }else if(word((void *)rp,0x50c)!=(u32)(uptr)a){
            reason=4u;
        }else{
            raw_def=(u32)(int32_t)(int16_t)u16((void *)rp,0x34a);
        }
        /* Same B2 success/dedupe gate, one additional identity row.
         * Read after proven owner and before any diagnostic logging. A
         * recalculation may later occur without identity change; the
         * existing C2 combat-precursor route samples freshness too. */
        WA3Raw attack={0u,0u};
        unsigned attack_ok=0u;
        if(reason==0u){
            __asm__ volatile("" ::: "memory");
            attack=world_a3_raw((void *)rp);
            /* Bound compiler scheduling to pre/read/post. This is not a
             * lock or a guarantee of cross-thread snapshot atomicity. */
            __asm__ volatile("" : "+r"(attack.base_nominal),"+r"(attack.active_secondary) :: "memory");
            attack_ok=*(void **)(main_base+0x1885b58)==player_mgr&&
               byte(player_mgr,0x9c5c)==0u&&
               word(a,0)==main_base+VT&&(word(a,0x13cc)&1u)&&
               (uptr)word(a,0x13c4)==rp&&word((void *)rp,0x50c)==(u32)(uptr)a&&
               u16((void *)rp,0x1c)==v[7]&&u16((void *)rp,0x1e)==v[10]&&
               u16((void *)rp,0x20)==v[11];
        }
        log_event("d8_defstat",serial,world_aug_make_weapon_key(v[8],v[10]),raw_def,reason);
        if(attack_ok)log_event("d7_atkstat",serial,world_aug_make_weapon_key(v[8],v[10]),
            attack.base_nominal,attack.active_secondary);
    }else{
        log_event("aug_wdiag_native",serial,v[18],v[16],v[18]==v[16]);
    }
    log_event("aug_wd_status",serial,v[0],world_aug_identity_valid(),world_aug_tier_valid());
    log_event("aug_wd_id",serial,v[8],v[10],(v[0]==WD_SUCCESS?v[19]:0u)|((u32)(world_aug_get_gu_rare()>=0?world_aug_get_gu_rare():0xFF)<<16));
    if(v[0]==WD_SUCCESS && !world_aug_tier_valid())
        log_event("aug_mrare_unmapped",world_aug_make_weapon_key(v[8],v[10]),v[19],(u32)world_aug_raw_mrare_to_gu_rare(v[19]),0u);
    log_event("aug_wdiag_result",serial,v[0]==WD_SUCCESS?v[19]:0,v[10],v[11]);
}
/* Safe read-only refresh invoked when StyleMenu Page 2 renders in Village/Hub.
 * Avoids relying solely on gu_adapter.c update() which may not tick in Item Box.
 */
void world_weapon_refresh_for_menu(void)
{
    typedef void *(*WDiagRecord)(void *);
    typedef void *(*WDiagEquipItem)(void *, unsigned);
    typedef void *(*WDiagWeaponLookup)(void *, void *);
    static u32 last_key, last_status, last_mrare;
    unsigned status=0, wtype=0, equip_id=0, mrare=0;
    void *player_mgr=*(void **)(main_base+0x1885b58);
    if(!player_mgr || ((uptr)player_mgr&3u)){status=1;goto done;}
    if(byte(player_mgr,0x9c5c)!=0){status=2;goto done;}
    {
        void *expected_record=(void *)((uptr)player_mgr+0x7c);
        void *record=((WDiagRecord)(main_base+0x275a30))(player_mgr);
        if(record!=expected_record || ((uptr)record&3u)!=0){status=3;goto done;}
        void *expected_item=(void *)((uptr)record+0x18);
        void *item=((WDiagEquipItem)(main_base+0xdf814))((void *)((uptr)record+4u),0);
        if(item!=expected_item){status=4;goto done;}
        u32 raw04=u16(item,4);
        wtype=raw04&0x1fu;
        equip_id=u16(item,6);
        if(wtype!=0x0e){status=5;goto done;}
        void *equip_mgr=*(void **)(main_base+0x1856b18);
        if(!equip_mgr || ((uptr)equip_mgr&3u)){status=6;goto done;}
        void *subtable=*(void **)((uptr)equip_mgr+0x68);
        if(!subtable || ((uptr)subtable&3u)){status=7;goto done;}
        u32 count=word(subtable,0x64);
        void *base=(void *)(uptr)word(subtable,0x6c);
        if(count==0 || !base || ((uptr)base&3u)){status=8;goto done;}
        if(equip_id>=count){status=9;goto done;}
        uptr offset=(uptr)equip_id*0x28u;
        uptr max_addr=~(uptr)0;
        if((uptr)base>max_addr-offset-0x10u){status=10;goto done;}
        void *wep_obj=(void *)((uptr)base+offset);
        if(word(wep_obj,0)!=(u32)(main_base+0x1739a4c)){status=11;goto done;}
        void *native_obj=((WDiagWeaponLookup)(main_base+0x13f03c))(equip_mgr,item);
        if(native_obj!=wep_obj){status=12;goto done;}
        if(*(void **)(main_base+0x1885b58)!=player_mgr || byte(player_mgr,0x9c5c)!=0 ||
           u16(item,4)!=raw04 || u16(item,6)!=equip_id ||
           *(void **)(main_base+0x1856b18)!=equip_mgr ||
           *(void **)((uptr)equip_mgr+0x68)!=subtable ||
           word(subtable,0x64)!=count || *(void **)((uptr)subtable+0x6c)!=base){status=4;goto done;}
        mrare=byte(wep_obj,0x0f);
        status=13;
    }
done:
    world_aug_set_last_wd_status(status);
    if(status==13){
        unsigned ok=world_aug_set_weapon_identity(wtype,equip_id,mrare);
        (void)ok;
    }else{
        world_aug_invalidate_binding();
    }
    {
        unsigned key=world_aug_make_weapon_key(wtype,equip_id);
        if(key!=last_key || status!=last_status || mrare!=last_mrare){
            last_key=key; last_status=status; last_mrare=mrare;
            log_event("aug_menu_wd",status,key,mrare,(world_aug_identity_valid()<<8)|world_aug_tier_valid());
            log_event("aug_menu_allow",world_aug_binding_valid(),world_aug_is_active(),(u32)(world_aug_get_gu_rare()>=0?world_aug_get_gu_rare():0xFF),world_aug_remaining_slots());
        }
    }
}
static void world_pending_timer(void *a);
static void world_h2_player_tick(void *a,uptr lr,unsigned native_local);
static void (*world_original_timers)(void *);
static void world_timers(void *a)
{
    unsigned keep_gauge=local_guild(a)&&(int16_t)u16(a,HP)>0;
    float decay=real(a,0x3328);
    /* Keep only the passive gauge countdown away from zero during this
     * native timer update. Its independent spirit/blade timers still tick. */
    if(keep_gauge)set_real(a,0x3328,6000.f);
    world_original_timers(a);
    if(keep_gauge)set_real(a,0x3328,decay);
    world_h2_player_tick(a,(uptr)__builtin_return_address(0),keep_gauge);
    if(keep_gauge){
        world_regen_tick(a);
        world_pending_timer(a);
    }
}
static int world_hit=-1;
static unsigned world_attack_id,world_attack_actor,world_attack_owned,world_contact_seen;
static unsigned world_counter_seen;
#include "world_physics.inc"
/* A4 exact physical consumer observation only; definitions follow the
 * proven local record helpers. */
typedef struct {u32 mode,key,revision;} WF1Scope;
typedef struct {u32 mode,key,revision,typed,item;} WF1Native;
typedef struct {u32 health,defense,element,revision,mode,key,typed,item;} WF1D;
extern unsigned world_h2_config_revision(void);
static unsigned world_f1_scope(WF1Scope *);
static unsigned world_f1_level(u32,unsigned);
static unsigned world_f1_native(void *,void *,unsigned,WF1Native *);
static unsigned world_aa1_ready(void);
static unsigned world_f1_same_scope(const WF1Scope *,const WF1Scope *);
static void world_f1_log(u32,u32,u32,u32,u32);
typedef struct {u32 level,tier,bonus,cost,revision,peer,mode;} WA4Scope;
static u32 world_a4_ready,world_aff_c3_ready,world_aff_c5_ready,world_aff_c5_base_ready;
typedef struct {void *actor,*mgr;u32 key,epoch,slot,rare,binding,item,aux,base;WA4Scope scope;u32 typed;} WA4Ctx;
typedef struct {WA4Ctx owner;u32 flags,serial,move,nominal,active;} WA4Scale;
static unsigned world_a4_context(void *,WA4Ctx *);
static unsigned world_a4_scale_begin(void *,uptr,WA4Scale *);
static void world_a4_scale_end(void *,uptr,const WA4Scale *,float);
typedef float (__attribute__((pcs("aapcs-vfp"))) *AttackScale)(void *);
static AttackScale world_original_attack_scale;
static float __attribute__((pcs("aapcs-vfp"))) world_attack_scale(void *collider)
{
    uptr lr=(uptr)__builtin_return_address(0);
    WA4Scale a4;
    unsigned a4_valid=world_a4_scale_begin(collider,lr,&a4);
    float scale=world_original_attack_scale(collider);
    if(a4_valid)world_a4_scale_end(collider,lr,&a4,scale);
    /* MHGU grants the long sword a 1.13x physical bonus while the spirit
     * gauge is full (满气). World has no such bonus: its damage only scales
     * with the blade level (白/黄/红). The helm breaker's delayed shells
     * skip this native scale, so the full-gauge bonus also skews the
     * thrust-vs-helm ratio (the B站 report's "尾刀比突刺低约1.1倍"). Remove
     * it for World-style so the numbers match MHW's blade-level-only model.
     * Gate on the owned weapon collider: delayed Sakura shells use their own
     * collider and must keep their fixed motion values untouched. */
    void *a=(void *)(uptr)world.actor;
    if(a && world.epoch==byte(a,AREA) && (uptr)collider==(uptr)a+0x3020 &&
       word(a,0x2780)>=100)
        scale*=1.0f/1.13f;
    if(world.move==W_FORESIGHT&&world_attack_owned&&world.foresight_gauge&&
       (world.counter_success||world_counter_seen)&&
       (uptr)collider==(uptr)world_attack_actor+0x3020&&u16(collider,0x34)==world_attack_id)
        scale*=1.3f; /* Source wp03_param offset1317, native physical scale. */
    return scale;
}
static u32 (*world_original_damage)(void *);
static u32 (*world_original_hp)(void *,int,void *,u32);
static float world_armor;
static unsigned world_damage_depth;
static unsigned world_super_depth;
static unsigned world_ground_gap_depth;
static u32 (*world_original_flinch_resist)(void *);
static u32 world_flinch_resist(void *a)
{
    /* GU 2ee508 asks this predicate only for its native light reactions.
     * Retain its subsequent KO, status and heavy-reaction decisions. */
    if(world_super_depth && a==(void *)(uptr)world.actor)return 1;
    /* Native 248 -> 107 re-arms the GU attack timer to 120 frames.
     * Mask only this timer for the current light-reaction query. Do not
     * consume it, suppress the separate 2834 timer, or bypass skill tests. */
    if(world_ground_gap_depth && a==(void *)(uptr)world.actor && real(a,0x2830)>0){
        volatile float *timer=(volatile float *)((uptr)a+0x2830);
        float saved=*timer;
        *timer=0;
        u32 result=world_original_flinch_resist(a);
        *timer=saved;
        return result;
    }
    return world_original_flinch_resist(a);
}
#if ML_WORLD_PRESENTATION
static void world_audio_epv(void *,unsigned,const float *);
static void world_audio_blade(void *,const float *);
#endif
#include "world_augment.h"
/* Legacy 0x285a98 native float getter (dispatch 2828ec index2/3).
 * A4 preserves its original value; this is not the verified raw input. */
typedef float (__attribute__((pcs("aapcs-vfp"))) *GetAttack)(void *);
static GetAttack world_original_get_attack;
static unsigned world_aug_atk_seen;
void ml_aug_log_set(unsigned kind, unsigned lv, unsigned rem)
{
    log_event("aug_set", kind, lv, rem, world_aug_get_rare());
}
/* DIAG1.1 read-only caller offset helper (never alters return values). */
static u32 world_diag_caller_off(void *ret_addr)
{
    uptr p = (uptr)ret_addr;
    if (p >= (uptr)main_base && p < (uptr)main_base + 0x2000000u)
        return (u32)(p - (uptr)main_base);
    return (u32)p;
}
static float __attribute__((pcs("aapcs-vfp"))) world_get_attack(void *actor)
{
    float value = world_original_get_attack(actor);
    if (world_aug_atk_seen < 4u) {
        ++world_aug_atk_seen;
        log_event("aug_atk_dbg", (u32)(uptr)actor, world.actor, world_aug_get_rare(), (u32)(value + 0.5f));
    }
    if (actor && world.actor == (u32)(uptr)actor) {
        static u32 d1_atk_last_off, d1_atk_last_val, d1_atk_last_flags, d1_atk_cnt;
        u32 off = world_diag_caller_off(__builtin_return_address(0));
        u32 val_i = (u32)(value > 0.f ? (value + 0.5f) : 0.f);
        u32 flags = ((world.move & 0xFFu) << 16) | ((world_style_selected() & 1u) << 9) |
            ((world_aug_is_active() & 1u) << 8) | ((u32)world_aug_bonus_attack() & 0xFFu);
        if (d1_atk_cnt < 32u && (off != d1_atk_last_off || val_i != d1_atk_last_val || flags != d1_atk_last_flags)) {
            d1_atk_last_off = off;
            d1_atk_last_val = val_i;
            d1_atk_last_flags = flags;
            ++d1_atk_cnt;
            log_event("d1_atk", off, val_i, word(actor, 0x2780), flags);
        }
    }
    return value;
}
/* PAUSED (WORLD_AUG_HEALTH_REGEN_ENABLED=0 in world_follow.inc). Lifesal heal entry. 0x2f0f04 is GU's native heal wrapper (the potion /
 * red-health recovery path): it fills red health before green, refreshes the
 * HP gauge UI and applies the native Recovery Up x1.25 itself. Therefore pass
 * the BASE (pre-skill) heal amount - world_aug_calc_heal returns that when its
 * recovery_up_active argument is 0. Returns 1 when the heal was applied. */
static unsigned world_aug_apply_heal(int heal)
{
    if (heal <= 0) return 0;
    void *a = (void *)(uptr)world.actor;
    if (!a || (int16_t)u16(a, HP) <= 0) return 0; /* player must be alive */
    if (!world_style_selected()) return 0;        /* World style only */
    unsigned before = u16(a, HP);
    unsigned char result = 0;
    ((unsigned (*)(void *, int, unsigned char *))(main_base + 0x2f0f04))(a, heal, &result);
    unsigned after = u16(a, HP);
    log_event("aug_heal", (unsigned)heal, before, after, (unsigned)result);
    return result;
}
/* Native Recovery Up (回复量UP) detection for the Forge UI. Skill 7 is the
 * Recovery Up skill in GU's skill table; the native heal wrapper 0x2f0f04
 * applies its x1.25 itself, so the augment does not double-apply it. */
unsigned ml_aug_recovery_up_auto(void)
{
    void *a = (void *)(uptr)world.actor;
    if (!a) return 0;
    return ((unsigned (*)(void *, unsigned))(main_base + 0x2864d4))(a, 7) > 0;
}
/* ---- Automatic Defense / Rarity detection via passive status hook ----
 * 0x2828cc(obj, index) is GU's integer status query that the status screen
 * itself calls (0x115d5c0: index 8 = panel Attack, 0x115d664: index 9 = panel
 * Defense, 0x115d59c/0x115d638: 0x1e/0x1f = branch flags). We NEVER call it
 * ourselves: the game always passes a valid object, so there is zero risk of
 * dereferencing a torn-down state pointer when exiting a quest.
 * Index 9 is where the Defense augment's flat +15/25/35/50 belongs. */
typedef int (*StatusIntFn)(void *, unsigned);
static StatusIntFn world_original_status_int;
static u32 world_aug_v_seen[2];      /* bitmap: log each index<64 once */

/* 0x2828cc(obj, index) is GU's integer status query called by the status
 * screen on the player status object (0x115d5c0: index 8 = panel Attack,
 * 0x115d664: index 9 = panel Defense). That same object's +0x3354 byte is
 * the equipped weapon's rarity (0x11d4914/0x11d4b4c: cmp r0, #0xa selects
 * the RARE 10 color). Both are read-only from the game-supplied obj, so we
 * never dereference a stale pointer and never call any state query ourselves. */
static unsigned world_aug_si_seen;
static int world_aug_status_int(void *obj, unsigned index)
{
    int v = world_original_status_int(obj, index);
    if (world_aug_si_seen < 6u) {
        ++world_aug_si_seen;
        log_event("aug_si_dbg", (u32)(uptr)obj, index, (u32)v, world_aug_get_rare());
    }
    if (!obj) return v;

    /* Note: obj+0x3354 returned 0xE0/0x11 in v1.4.9 log (not weapon rarity). */

    if (index < 64u) {
        u32 bit = 1u << (index & 31u);
        u32 *mask = &world_aug_v_seen[index >> 5];
        if (v != 0 && !(*mask & bit)) {
            *mask |= bit;
            log_event("aug_v", (u32)(uptr)obj, index, (unsigned)v, 0);
        }
    }

    /* DIAG1.1 read-only trace for status indices 8 (Attack) and 9 (Defense). */
    if (index == 8u || index == 9u) {
        static u32 d1_si_last_key, d1_si_cnt;
        u32 off = world_diag_caller_off(__builtin_return_address(0));
        u32 key = (off ^ (index << 24) ^ ((u32)v << 1));
        if (d1_si_cnt < 32u && key != d1_si_last_key) {
            d1_si_last_key = key;
            ++d1_si_cnt;
            log_event("d1_si", off, index, (u32)v,
                ((world_aug_is_active() & 1u) << 8) | (world_style_selected() & 1u));
        }
    }
    /* DEF-B1: flat native defense term unverified; disable experimental
     * panel-only addition to isolate probability reduction. */
    return v;
}
#include "world_detector.inc"
static u32 world_aug_rng_state;
static unsigned world_aug_next_rng_100(void *a,unsigned before)
{
    if(world_aug_rng_state==0u){
        u32 seed=0x9e3779b9u^(u32)(uptr)a^((u32)before<<7)^(world.slot*0x85ebca6bu)^(sample_sequence*0xc2b2ae35u);
        world_aug_rng_state=seed?seed:0x6d2b79f5u;
    }
    u32 x=world_aug_rng_state;
    x^=x<<13;
    x^=x>>17;
    x^=x<<5;
    world_aug_rng_state=x?x:0x6d2b79f5u;
    return world_aug_rng_state%100u;
}
/* F1 exact integration modes only. 1 all-five L1 Rare8, typed primary;
 * 2 H/A/F/D L1 E0 Rare8 E007C proven plain. No generalized subsets. */
/* Reject-only F1 snapshot, separate per intended mode and pre/live
 * WD13 phase; no extra native reads in the logger. */
static void world_f1_skip(u32 mode,u32 reason,u32 d0,u32 d1)
{
    if(mode&0x80000000u){
        if(!reason||reason>12u)return;
        u32 key=world_aug_get_weapon_key(),rev=world_h2_config_revision(),wd=world_aug_get_last_wd_status(),
            actor=(u32)(uptr)world.actor,live=wd==13u&&actor&&world_aug_identity_valid()&&world_aug_binding_valid();
        static u32 first_mix[2],last_mix[2][13],count_mix[2],seq_mix;
        u32 bit=1u<<reason,sig=mode^(key*0x9e3779b9u)^(rev*0x85ebca6bu)^actor^d0^(d1*0x27d4eb2du)^wd;
        if(!sig)sig=1u;
        if(__atomic_fetch_or(&first_mix[live],bit,__ATOMIC_RELAXED)&bit){
            if(__atomic_load_n(&count_mix[live],__ATOMIC_RELAXED)>=8u||
               __atomic_exchange_n(&last_mix[live][reason],sig,__ATOMIC_RELAXED)==sig||
               __atomic_fetch_add(&count_mix[live],1u,__ATOMIC_RELAXED)>=8u)return;
        }else __atomic_store_n(&last_mix[live][reason],sig,__ATOMIC_RELAXED);
        u32 n=__atomic_add_fetch(&seq_mix,1u,__ATOMIC_RELAXED);
        log_event("d17_mix_skip",n,mode,key,(reason<<16)|((wd&255u)<<8)|live);
        log_event("d17_mix_detail",n,rev,d0,d1);return;
    }
    if(mode<1u||mode>2u||!reason||reason>12u||
       world_aug_get_level(AUG_HEALTH)!=1u||world_aug_get_level(AUG_ATTACK)!=1u||
       world_aug_get_level(AUG_AFFINITY)!=1u||world_aug_get_level(AUG_DEFENSE)!=1u||
       world_aug_get_level(AUG_ELEMENT)!=(mode==1u?1u:0u))return;
    u32 key=world_aug_get_weapon_key(),rev=world_h2_config_revision(),
        wd=world_aug_get_last_wd_status(),actor=(u32)(uptr)world.actor,
        live=wd==13u&&actor&&world_aug_identity_valid()&&world_aug_binding_valid()?1u:0u;
    static u32 first[2][2],last[2][2][13],count[2][2],seq;
    u32 m=mode-1u,bit=1u<<reason;
    u32 sig=(key*0x9e3779b9u)^(rev*0x85ebca6bu)^actor^(world.epoch*0xc2b2ae35u)^d0^(d1*0x27d4eb2du)^wd;
    if(!sig)sig=1u;
    if(__atomic_fetch_or(&first[m][live],bit,__ATOMIC_RELAXED)&bit){
        if(__atomic_load_n(&count[m][live],__ATOMIC_RELAXED)>=8u||
           __atomic_exchange_n(&last[m][live][reason],sig,__ATOMIC_RELAXED)==sig||
           __atomic_fetch_add(&count[m][live],1u,__ATOMIC_RELAXED)>=8u)return;
    }else __atomic_store_n(&last[m][live][reason],sig,__ATOMIC_RELAXED);
    u32 n=__atomic_add_fetch(&seq,1u,__ATOMIC_RELAXED);
    log_event("d16_full_skip",n,key,rev,(mode<<24)|(reason<<16)|((wd&255u)<<8)|live);
    log_event("d16_full_detail",n,actor,d0,d1);
}
static unsigned world_f1_legacy_scope(WF1Scope *out)
{
    u32 rev=world_h2_config_revision(),e=world_aug_get_level(AUG_ELEMENT);
    if(e>1u||world_aug_get_level(AUG_HEALTH)!=1u||world_aug_get_level(AUG_ATTACK)!=1u||
       world_aug_get_level(AUG_AFFINITY)!=1u||world_aug_get_level(AUG_DEFENSE)!=1u)return 0u;
    u32 key=world_aug_get_weapon_key(),mode=e?1u:2u;
    if((key>>16)!=0xeu||(!e&&key!=0xe007cu)||world_aug_get_rare()!=0u||
       world_aug_get_raw_mrare()!=7u||world_aug_get_gu_rare()!=8||
       world_aug_map_mrare_to_tier(7u)!=0||!world_aug_identity_valid()||
       !world_aug_binding_valid()||!world_aug_is_active()){
        world_f1_skip(mode,1u,key,(world_aug_get_rare()<<16)|world_aug_get_raw_mrare());return 0u;
    }
    if(!world_aa1_ready()){world_f1_skip(mode,2u,0u,0u);return 0u;}
    if(!world_h2_available()){world_f1_skip(mode,2u,1u,0u);return 0u;}
    if(world_aug_max_slots(0u)!=10u||
       world_aug_slot_cost(AUG_HEALTH,1u)!=3u||world_aug_slot_cost(AUG_ATTACK,1u)!=3u||
       world_aug_slot_cost(AUG_AFFINITY,1u)!=2u||world_aug_slot_cost(AUG_DEFENSE,1u)!=1u||
       world_aug_slot_cost(AUG_ELEMENT,e)!=e||world_aug_used_slots()!=9u+e||
       world_aug_bonus_attack()!=5||world_aug_bonus_affinity()!=10||
       world_aug_bonus_defense()!=15||world_aug_bonus_element_true()!=(int)(3u*e)||
       world_h3_heal_permille(1u)!=75u){world_f1_skip(mode,3u,world_aug_used_slots(),9u+e);return 0u;}
    if(world_aug_get_level(AUG_HEALTH)!=1u||world_aug_get_level(AUG_ATTACK)!=1u||
       world_aug_get_level(AUG_AFFINITY)!=1u||world_aug_get_level(AUG_DEFENSE)!=1u||
       world_aug_get_level(AUG_ELEMENT)!=e||world_aug_get_rare()!=0u||
       world_aug_get_raw_mrare()!=7u||world_aug_get_gu_rare()!=8||
       world_aug_get_weapon_key()!=key||!world_aug_identity_valid()||!world_aug_binding_valid()||
       !world_aug_is_active()||!world_aa1_ready()||!world_h2_available()||
       world_aug_used_slots()!=9u+e||world_h2_config_revision()!=rev){
        world_f1_skip(mode,4u,rev,key);return 0u;
    }
    *out=(WF1Scope){mode,key,rev};return 1u;
}
/* F2: bit31 marks a generalized mixed profile. Full H/A/F/D/E vector
 * is encoded in five nibbles (H high, E low), exact native raw rarities
 * in bits20..23, and exact cost in bits24..27. Relevant readiness is
 * validated on every snapshot; tier and GU rarity are unique from raw.
 * Existing mode1/2 values and every existing mode equality stay intact. */
static unsigned world_f1_level(u32 mode,unsigned kind)
{
    if(mode&0x80000000u)return (mode>>(4u*(4u-kind)))&15u;
    return mode==1u?1u:mode==2u&&kind!=AUG_ELEMENT?1u:0u;
}
/* F4: all native single-primary elemental/status types in full F1/F2
 * and explicit status-qualified legacy DE. Mode2 stays strictly plain
 * via its native predicate. No status probability/zero-output changes. */
static unsigned world_f4_primary_type(u32 mode,u32 type)
{
    return (type>=1u&&type<=5u)||
        (type>=6u&&type<=9u&&(mode==1u||(mode&0x80000000u)));
}
static unsigned world_f4_context_type(u32 mode,u32 type,u32 raw_type_amount,u32 item)
{
    /* Only a validated DE status snapshot can extend mode0 beyond typed.
     * No raw/item signature exists for the untouched old typed path. */
    return world_f4_primary_type(mode,type)||
        (!mode&&type>=6u&&type<=9u&&item&&((raw_type_amount>>16)&255u)==type);
}
static unsigned world_f1_class(u32 mode)
{return mode&0x80000000u?3u:mode;}
static unsigned world_f1_tag(u32 mode,u32 peer)
{return mode?4u+world_f1_class(mode):peer;}
static unsigned world_f2_ready(u32 a,u32 f,u32 h)
{
    return (!a||__atomic_load_n(&world_a4_ready,__ATOMIC_ACQUIRE))&&
        (!f||(__atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)&&
              __atomic_load_n(&world_aff_c5_ready,__ATOMIC_ACQUIRE)&&
              __atomic_load_n(&world_aff_c5_base_ready,__ATOMIC_ACQUIRE)))&&
        (!h||world_h2_available());
}
static unsigned world_f2_snapshot(WF1Scope *out)
{
    static const u32 costs[5][5]={{0,3,5,7,9},{0,3,5,7,9},{0,2,4,6,8},{0,1,2,3,5},{0,1,3,5,7}};
    static const u32 def[5]={0,15,25,35,50},heal[5]={0,75,90,110,140},caps[3]={10,8,6};
    u32 lv[5],used=0u,v=0u;
    u32 rev=world_h2_config_revision(),key=world_aug_get_weapon_key(),tier=world_aug_get_rare(),raw=world_aug_get_raw_mrare();
    for(u32 i=0;i<5u;++i){
        lv[i]=world_aug_get_level(i);
        if(lv[i]>4u)return 0u;
        v=(v<<4)|lv[i];
        used+=costs[i][lv[i]];
    }
    u32 h=lv[AUG_HEALTH],a=lv[AUG_ATTACK],f=lv[AUG_AFFINITY],d=lv[AUG_DEFENSE],e=lv[AUG_ELEMENT];
    /* Do not fall through to F2 for any original solo, AA, HD or DE
     * configuration, even when its original eligibility fails. */
    if((!!h+!!a+!!f+!!d+!!e)<2||(!h&&!d&&!e)||(!a&&!f&&!e)||(!h&&!a&&!f))return 0u;
    /* Exact original F1 profiles never fall through the generic gate. */
    if(h==1u&&a==1u&&f==1u&&d==1u&&(e==1u||(!e&&key==0xe007cu)))return 0u;
    u32 mode=0x80000000u|((used&15u)<<24)|((raw&15u)<<20)|v;
    if((key>>16)!=0xeu||raw<7u||raw>10u||tier>2u||
       world_aug_map_mrare_to_tier(raw)!=(int)tier||world_aug_get_gu_rare()!=world_aug_raw_mrare_to_gu_rare(raw)||
       !world_aug_identity_valid()||!world_aug_binding_valid()||!world_aug_is_active()){world_f1_skip(mode,1u,key,(tier<<16)|raw);return 0u;}
    if(used>caps[tier]||world_aug_max_slots(tier)!=caps[tier]||world_aug_used_slots()!=used){world_f1_skip(mode,3u,world_aug_used_slots(),used);return 0u;}
    for(u32 i=0;i<5u;++i)if(world_aug_slot_cost(i,lv[i])!=costs[i][lv[i]]){world_f1_skip(mode,3u,i,lv[i]);return 0u;}
    if(!world_f2_ready(a,f,h)){world_f1_skip(mode,2u,0u,0u);return 0u;}
    if(world_aug_bonus_attack()!=(int)(5u*a)||
       world_aug_bonus_affinity()!=(int)(f?5u+5u*f:0u)||world_aug_bonus_defense()!=(int)def[d]||
       world_aug_bonus_element_true()!=(int)(3u*e)||world_h3_heal_permille(h)!=heal[h]){world_f1_skip(mode,3u,used,1u);return 0u;}
    for(u32 i=0;i<5u;++i)if(world_aug_get_level(i)!=lv[i]){world_f1_skip(mode,4u,i,lv[i]);return 0u;}
    if(world_aug_get_weapon_key()!=key||world_aug_get_rare()!=tier||world_aug_get_raw_mrare()!=raw||
       world_aug_get_gu_rare()!=world_aug_raw_mrare_to_gu_rare(raw)||!world_aug_identity_valid()||
       !world_aug_binding_valid()||!world_aug_is_active()||!world_f2_ready(a,f,h)||
       world_aug_used_slots()!=used||world_h2_config_revision()!=rev){world_f1_skip(mode,4u,rev,key);return 0u;}
    *out=(WF1Scope){mode,key,rev};return 1u;
}
static unsigned world_f1_scope(WF1Scope *out)
{
    u32 e=world_aug_get_level(AUG_ELEMENT);
    if(world_aug_get_level(AUG_HEALTH)==1u&&world_aug_get_level(AUG_ATTACK)==1u&&
       world_aug_get_level(AUG_AFFINITY)==1u&&world_aug_get_level(AUG_DEFENSE)==1u&&
       (e==1u||(!e&&world_aug_get_weapon_key()==0xe007cu)))
        return world_f1_legacy_scope(out);
    return world_f2_snapshot(out);
}
static unsigned world_f1_same_scope(const WF1Scope *a,const WF1Scope *b)
{return a->mode==b->mode&&a->key==b->key&&a->revision==b->revision;}
/* Existing bounded route emission only. Mode1=HAFDE11111, mode2=11110;
 * F3 exact route byte and original native event ordinal low24. */
static void world_f1_log(u32 key,u32 mode,u32 rev,u32 route,u32 event)
{
    if(mode&0x80000000u)log_event("d17_mix_scope",key,mode,rev,(route<<24)|(event&0xffffffu));
    else if(mode==1u||mode==2u)log_event("d16_full_scope",key,(mode<<24)|(mode==1u?0x11111u:0x11110u),
        rev,(route<<24)|(event&0xffffffu));
}
static unsigned world_h4_combo_local(void *actor,const WorldAugHD *scope);
static unsigned world_h5_typed_local(void *actor,const WorldAugHDE *scope,unsigned require_typed,WF1D *native);
/* Dispatch E0 to exact H4; E>0 to separate H0 DE scope. Neither path
 * changes health's own strict H4 predicate. */
static unsigned world_f1_elem_scope(WF1D *out)
{
    WF1Scope f;
    if(world_f1_scope(&f)&&world_f1_level(f.mode,AUG_ELEMENT)){*out=(WF1D){world_f1_level(f.mode,AUG_HEALTH),world_f1_level(f.mode,AUG_DEFENSE),world_f1_level(f.mode,AUG_ELEMENT),f.revision,f.mode,f.key,0u,0u};return 1u;}
    WorldAugHDE old;unsigned valid=world_h5_scope(&old);
    *out=(WF1D){old.health,old.defense,old.element,old.revision,0u,old.defense&&old.element?world_aug_get_weapon_key():0u,0u,0u};return valid;
}
static unsigned world_h5_def_scope(WF1D *out)
{
    WF1Scope f;
    if(world_f1_scope(&f)){*out=(WF1D){world_f1_level(f.mode,AUG_HEALTH),world_f1_level(f.mode,AUG_DEFENSE),world_f1_level(f.mode,AUG_ELEMENT),f.revision,f.mode,f.key,0u,0u};return 1u;}
    if(world_aug_get_level(AUG_ELEMENT))return world_f1_elem_scope(out);
    WorldAugHD hd;unsigned valid=world_h4_scope(&hd);
    *out=(WF1D){hd.health,hd.defense,0u,hd.revision,0u,0u,0u,0u};return valid;
}
static unsigned world_f1_d_same(const WF1D *a,const WF1D *b)
{
    return a->health==b->health&&a->defense==b->defense&&a->element==b->element&&
        a->revision==b->revision&&a->mode==b->mode&&a->key==b->key;
}
static unsigned world_h5_def_same_scope(const WF1D *expected)
{
    WF1D now;return world_h5_def_scope(&now)&&world_f1_d_same(&now,expected);
}
static unsigned world_f1_elem_same_scope(const WF1D *expected)
{
    WF1D now;return world_f1_elem_scope(&now)&&world_f1_d_same(&now,expected);
}
static unsigned world_h5_def_local(void *actor,WF1D *scope,unsigned require_typed)
{
    if(scope->mode){
        void *mgr=*(void **)(main_base+0x1885b58);
        uptr m=(uptr)mgr;
        WF1Native n;
        if(!mgr||(m&3u)||m>~(uptr)0-0x9c5du||
           !world_f1_native((void *)(m+0x80u),actor,require_typed,&n)||
           n.key!=scope->key||n.mode!=scope->mode||n.revision!=scope->revision||
           (scope->item&&(scope->item!=n.item||scope->typed!=n.typed)))return 0u;
        /* Item contains nonzero LS type bits even in plain mode2. */
        scope->typed=n.typed;scope->item=n.item;return 1u;
    }
    if(scope->element){
        WorldAugHDE old={scope->health,scope->defense,scope->element,scope->revision};
        return !scope->defense||world_h5_typed_local(actor,&old,require_typed,scope);
    }
    WorldAugHD hd={scope->health,scope->defense,scope->revision};
    return world_h4_combo_local(actor,&hd);
}
static u32 world_hp(void *a,int damage,void *result,u32 flags)
{
    int original=damage;unsigned before=u16(a,HP);
    unsigned local_negative=a==(void *)(uptr)world.actor&&original<0;
    void *ret=__builtin_return_address(0);
    u32 off=world_diag_caller_off(ret);
    unsigned known_call=local_negative&&(uptr)ret==(uptr)main_base+0x2f121cu;
    unsigned gate_bits=0u,roll=0xFFu,def_lv=0u;
    WF1D scope={0u};
    /* Preserve existing world_armor behavior. B1 tests only independent
     * probability reduction at the verified normal packet HP call. */
    if(world_damage_depth&&a==(void *)(uptr)world.actor&&world_armor>0&&damage<0)
        damage=damage<-1?damage/2:-1;
    if(known_call){
        unsigned scope_valid=world_h5_def_scope(&scope);
        def_lv=scope.defense;
        if(world_aug_is_active())gate_bits|=1u;
        if(world_style_selected())gate_bits|=2u;
        if(a&&((uptr)a&3u)==0u&&word(a,0)==main_base+VT&&(word(a,0x13cc)&1u)&&
           world.epoch==byte(a,AREA)&&(int16_t)before>0)gate_bits|=4u;
        if(scope_valid&&world_h5_def_local(a,&scope,1u))gate_bits|=8u;
        if(world_damage_depth==0u&&world_armor<=0.f&&damage==original)gate_bits|=16u;
        if(flags==2u&&original>=-32767)gate_bits|=32u;
        if(def_lv>=1u&&def_lv<=4u)gate_bits|=64u;
        if(gate_bits==0x7Fu){
            if(world_h5_def_same_scope(&scope)&&world_h5_def_local(a,&scope,1u)){
                roll=world_aug_next_rng_100(a,before);
                int candidate=world_aug_mitigate_damage(damage,roll);
                if(world_h5_def_same_scope(&scope)&&world_h5_def_local(a,&scope,1u)){
                    gate_bits|=128u;
                    damage=candidate;
                }else{gate_bits&=~8u;roll=0xffu;}
            }else gate_bits&=~8u;
        }
    }
    u32 value=world_original_hp(a,damage,result,flags);
    if(a==(void *)(uptr)world.actor&&original<0){
        static u32 d1_hp_dmg_cnt, d1_hp_other_cnt,d13_hp_count[5][5],d14_hp_count[5][5],f1_hp_count[3];
        unsigned emit_d1=0u;
        if(known_call&&scope.health<=4u&&scope.defense<=4u&&scope.element<=4u){
            u32 *count=scope.mode?&f1_hp_count[world_f1_class(scope.mode)-1u]:scope.element?&d14_hp_count[scope.element][scope.defense]:&d13_hp_count[scope.health][scope.defense];
            if(*count<24u){++*count;emit_d1=1u;}
        }else if(world_damage_depth>0u){
            if(d1_hp_dmg_cnt<24u){++d1_hp_dmg_cnt;emit_d1=1u;}
        }else{
            if(d1_hp_other_cnt<24u){++d1_hp_other_cnt;emit_d1=1u;}
        }
        unsigned after=u16(a,HP);
        if(emit_d1){
            if(known_call&&original>=-32768&&damage>=-32768&&damage<=32767){
                u32 signed_pair=((u32)(uint16_t)original<<16)|(u32)(uint16_t)damage;
                u32 hp_pair=(before<<16)|after;
                u32 meta=((flags&0xFFu)<<24)|((gate_bits&0xFFu)<<16)|((roll&0xFFu)<<8)|(def_lv&0xFFu);
                log_event("d8_def",off,signed_pair,hp_pair,meta);
                log_event("d13_def_scope",off,(scope.health<<16)|scope.defense,scope.revision,(scope.element<<16)|(roll<<8)|gate_bits);
                world_f1_log(scope.key,scope.mode,scope.revision,6u,gate_bits);
                if(!scope.mode&&scope.item)log_event("d19_de_scope",scope.key,scope.typed,scope.revision,(6u<<24)|gate_bits);
            }else{
                log_event("d1_hp",off,(u32)original,(u32)damage,
                    ((world_damage_depth&0xFFu)<<16)|((world_armor>0?1u:0u)<<8)|(world_aug_get_level(AUG_DEFENSE)&0xFFu));
            }
        }
        log_event("world_hp_hit",(u32)(uptr)a,(u32)original,(u32)damage,(before<<16)|after);
        if(damage!=original)
            log_event("aug_def_proc",(u32)original,(u32)damage,world_armor,world_aug_get_level(AUG_DEFENSE));
    }
    return value;
}
static u32 world_damage(void *a)
{
    /* Roars and other native packets can arrive outside the body query. */
    if(byte(a,0x31e0) && world_dive_protected(a)){
        *(unsigned char *)((uptr)a+0x31e0)=0;
        return world_original_damage(a);
    }
    if(!local_guild(a)||world.actor!=(u32)(uptr)a||world.epoch!=byte(a,AREA)||
       (int16_t)u16(a,HP)<=0)return world_original_damage(a);
    unsigned packet=byte(a,0x31e0),type=byte(a,0x3216);
    unsigned eligible=packet&&(int16_t)u16(a,0x321c)>=0&&world_counter_type(type);
    if(packet&&world.move)log_event("world_incoming",(u32)(uptr)a,world.source,(u32)real(a,FRAME),type|(eligible<<16));
    unsigned super=0,ground_resist=0,ground_source=0;
    if(eligible&&world.move&&world_bound&&u16(a,STATE)==16&&
       u16(a,ACTION)==w_action(world.move)&&u16(a,MOTION)==0x500+world.slot){
        float f=real(a,FRAME);const WEvent *e=w_event(world.source,f);
        /* Original PlMotionCommon::mFlag bit25 feeds player+8948 bit22.
         * Read the animation key at contact so recovery loses armor on time. */
        if(world.move==W_GROUND)ground_source=world.source;
        else super=e&&(e->common&0x02000000u);
        unsigned iai=(world.move==W_SMALL||world.move==W_BIG)&&e&&(e->common&0x04000000u);
        unsigned foresight=world.move==W_FORESIGHT&&world.foresight_gauge&&f>=0&&f<45;
        if(iai||foresight){
            *(unsigned char *)((uptr)a+0x31e0)=0;
        }
    }
    /* Native insertions use GU actions. Match both the action and its live
     * slot. Never transfer a departing private clip's flag to the next move. */
    if(eligible&&!world.move&&u16(a,STATE)==16){
        ground_source=w_ground_resist_source(u16(a,ACTION),u16(a,MOTION));
    }
    if(ground_source)ground_resist=w_ground_resists(ground_source,real(a,FRAME));
    unsigned ground_gap=ground_source&&!ground_resist&&real(a,FRAME)>=0;
    unsigned armored=eligible&&world_armor>0;
    /* Native collision37694c adds attack+56 to the pending signed halfword
     *3226. Damage2f38f8 feeds it to2f42d0 (KO accumulator2898, threshold50).
     * World PLP Hyper_Armor_Stun_Damage_Rate is0. Suppress only this packet;
     * do not clear existing KO buildup, its decay clock, or other statuses. */
    unsigned incoming_stun=u16(a,0x3226),stun_before=word(a,0x2898);
    if(armored||super)*(uint16_t *)((uptr)a+0x3226)=0;
    if(super)log_event("world_super_hit",(u32)(uptr)a,world.source,(u32)real(a,FRAME),type);
    /* Ground moves only opt into GU's light-reaction predicate. Leave HP,
     * KO, abnormal status and the counter armor timer alone. */
    if(ground_resist)log_event("world_ground_resist",(u32)(uptr)a,ground_source,(u32)real(a,FRAME),type);
    world_super_depth+=super+ground_resist;
    world_ground_gap_depth+=ground_gap;
    world_damage_depth+=armored;
    u32 result=world_original_damage(a);
    world_damage_depth-=armored;
    world_super_depth-=super+ground_resist;
    world_ground_gap_depth-=ground_gap;
    if(eligible&&incoming_stun)
        log_event("world_stun",(u32)(uptr)a,incoming_stun|(armored<<16)|(super<<17),stun_before,word(a,0x2898));
    return result;
}
static void world_close_hit(void *a)
{
    if(world_attack_owned&&world_attack_actor==(u32)(uptr)a&&u16(a,0x3054)==world_attack_id)
        *(unsigned char *)((uptr)a+0x3025)=0;
    world_attack_owned=0;world_hit=-1;world_contact_seen=0;
}
static unsigned world_contact(void *a)
{
    if(!world_attack_owned||world_attack_actor!=(u32)(uptr)a||u16(a,0x3054)!=world_attack_id||
       byte(a,0x30d4)!=1||!word(a,0x30cc))return 0;
    unsigned target=word(a,0x30d0);
    void *manager=(void *)(uptr)*(u32 *)(main_base+0x1851fe0);
    if(!target||!manager)return 0;
    /* Validate ownership through the live registry before following a pointer
     * retained by last frame's collision result. */
    for(unsigned i=0;i<10;++i)if(word(manager,0x1c+4*i)==target)
        return word((void *)(uptr)target,0x1428)!=0&&byte((void *)(uptr)target,AREA)==byte(a,AREA);
    return 0;
}
#if ML_WORLD_PRESENTATION
static void world_helm_impact(void *,const float *);
static void world_iai_slash(void *);
static void world_sfx_emit(void *,const float *,unsigned);
#endif
/* Optional H2: mandatory World/style installation must survive conflicts.
 * Captured entry words also protect against later replacement by another mod.
 * Only the exact user-supplied damage-display binary may be chained. */
static u32 world_h2_ready,world_h2_installed_words[3][2];
static const u32 world_h2_entries[3][3]={
    {0x9d6f8u,0xe92d4bf0u,0xed2d8b02u},
    {0x9d67cu,0xe92d4070u,0xe1a04000u},
    {0xaac54u,0xe92d41f0u,0xe24dd008u}
};
/* gu-native 1.2.1 actual user's exact attack_damage_display.nro:
 * NRO SHA256 4cdff133263f834a99b53ce740732b8fc4825cf2a578c9eeb17f23fb721ecf47.
 * This fixed observed address is deliberately not a generic detour whitelist.
 * Text has no relocations. Verify header, build ID, the immutable text,
 * and the existing plugin original pointer's native trampoline before
 * allowing the Forge standard full-entry chain. No direct detour call. */
static u32 world_h2_display_trampoline;
static unsigned world_h2_trampoline_matches(uptr ptr,u32 w0,u32 w1,u32 target)
{
    if(ptr<0x04c00000u||ptr>0x04cffff0u||(ptr&15u))return 0u;
    const volatile u32 *t=(const volatile u32 *)ptr;
    return t[0]==w0&&t[1]==w1&&t[2]==0xe51ff004u&&t[3]==target+8u;
}
static unsigned world_h2_display_matches(u32 first,u32 second)
{
    if(main_base!=0x00200000u||first!=0xe51ff004u||second!=0x03240cf4u)return 0u;
    const volatile u32 *base=(const volatile u32 *)(uptr)0x03240000u;
    static const u32 header[12]={0x304f524eu,0u,0x19000u,0u,0u,0xf000u,
        0xf000u,0x8000u,0x17000u,0x2000u,0x1000u,0u};
    static const u32 build[5]={0xf0da9671u,0xe12b17c4u,0xf22d918eu,0xb8e2222au,0x3c9f3e6cu};
    if(base[1]!=0xf000u)return 0u;
    for(unsigned i=0;i<12u;++i)if(base[4u+i]!=header[i])return 0u;
    for(unsigned i=0;i<5u;++i)if(base[16u+i]!=build[i])return 0u;
    if(base[0xf000u/4u]!=0x30444f4du)return 0u;
    /* The exact unrelocated code region (loader's text) is immutable.
     * FNV-1a + exact 160-bit build ID and explicit opcodes; not a
     * cryptographic security boundary. Different version => unavailable. */
    const volatile unsigned char *code=(const volatile unsigned char *)base;
    u32 hash=2166136261u;
    for(unsigned i=0x80u;i<0xf000u;++i)hash=(hash^code[i])*16777619u;
    if(hash!=0x7621b34cu||
       base[0xcf4u/4u]!=0xe92d4ff0u||base[0xd14u/4u]!=0xe79f5005u||
       base[0xd18u/4u]!=0xe12fff35u||base[0xd1cu/4u]!=0xe1a08000u||
       base[0xd3cu/4u]!=0xe1a00008u||base[0x10e8u/4u]!=0x000183a4u)return 0u;
    u32 trampoline=base[0x190c0u/4u];
    if(!world_h2_trampoline_matches(trampoline,world_h2_entries[0][1],
       world_h2_entries[0][2],(u32)(main_base+world_h2_entries[0][0])))return 0u;
    world_h2_display_trampoline=trampoline;
    return 1u;
}
static unsigned world_h2_display_original_stable(void)
{
    if(!world_h2_display_trampoline)return 1u;
    const volatile u32 *base=(const volatile u32 *)(uptr)0x03240000u;
    return base[0x190c0u/4u]==world_h2_display_trampoline&&
       world_h2_trampoline_matches(world_h2_display_trampoline,
         world_h2_entries[0][1],world_h2_entries[0][2],
         (u32)(main_base+world_h2_entries[0][0]));
}
unsigned world_h2_available(void)
{
    if(!__atomic_load_n(&world_h2_ready,__ATOMIC_ACQUIRE))return 0u;
    for(unsigned i=0;i<3u;++i){
        const volatile u32 *entry=(const volatile u32 *)(main_base+world_h2_entries[i][0]);
        u32 first=entry[0],second=entry[1];
        if(first!=world_h2_installed_words[i][0]||second!=world_h2_installed_words[i][1]){
            if(__atomic_exchange_n(&world_h2_ready,0u,__ATOMIC_ACQ_REL))
                log_event("d11_install",world_h2_entries[i][0],first,second,3u);
            return 0u;
        }
    }
    if(!world_h2_display_original_stable()){
        if(__atomic_exchange_n(&world_h2_ready,0u,__ATOMIC_ACQ_REL))
            log_event("d11_install",0x9d6f8u,world_h2_display_trampoline,0x190c0u,4u);
        return 0u;
    }
    return __atomic_load_n(&world_h2_ready,__ATOMIC_ACQUIRE);
}
#include "world_follow.inc"
#include "world_helm_path.inc"
#include "world_camera.inc"
static unsigned world_native_spirit(void *a)
{
    if(u16(a,STATE)!=16 || (int16_t)u16(a,HP)<=0)return 0;
    unsigned slot=u16(a,MOTION)-0x500;
    if(u16(a,ACTION)==20 && slot==126)return 104; /* Running spirit draw lead-in. */
    if((slot>=W_SLOT_SPIRIT_I && slot<=W_SLOT_SPIRIT_STEP)||slot==W_SLOT_SPIRIT_STEP_ALT)
        return w_source(0x500+slot);
    return 0;
}
/* Native poses share slots across actions. Resolve the actual handler as well
 * as the slot so an insertion never borrows the preceding swing's cue list. */
static unsigned world_native_basic_source(void *a)
{
    unsigned slot=u16(a,MOTION)-0x500, action=u16(a,ACTION);
    if((int16_t)u16(a,HP)<=0)return 0;
    if(u16(a,STATE)==1 && slot>=135 && slot<=138 && (action==6||action==13||action==14||action==27))
        return w_source(u16(a,MOTION));
    unsigned state=u16(a,STATE);
    if(world.move)return 0;
    if(state==1 && ((action==1 && slot==2)||(action==2 && slot==3)||(action==3 && slot==9)))return slot;
    if(state==2 && slot>=4 && slot<=9)return slot;
    if(state!=16)return 0;
    unsigned landing=w_guild_source(state,action,u16(a,MOTION));
    if(landing==149||landing==154)return landing;
    if(action==3 && (slot==115||slot==101))return slot;
    if((action==20||action==21) && slot==126)return 113;
    if(action==22 && slot==123)return 118;
    if(slot==114 && w_guild_attack(action))return 114;
    if(action==22 && (slot==105||slot==112))return 112;
    if((action==25||action==7||action==41) && slot==107)return 107;
    if(action==4 && slot==105)return 105;
    if(action==5 && slot==102)return 102;
    if(action==0 && slot==101)return 101;
    if(action==28 && slot==129)return 128;
    if(action==29 && slot==128)return 127;
    if(action==8 && slot==103)return 103;
    return 0;
}
#include "world_audio.inc"
#if ML_WORLD_PRESENTATION
#include "world_simple_fx.inc"
#else
#include "world_effects.inc"
#endif
static unsigned world_ready(void *a)
{
    void *r=(void *)(uptr)word(a,0xf04+20);
    void *bank=r?(void *)(uptr)word(r,0x64):0;
    void *h=(void *)(uptr)word(a,0x3198),*s=(void *)(uptr)word(a,0x319c);
    void *hdp=h?(void *)(uptr)word(h,0x64):0,*hts=s?(void *)(uptr)word(s,0x64):0;
    return bank&&word(bank,0)==0x00544d4c&&u16(bank,6)>246&&word(bank,8+246*4)&&
        hdp&&word(hdp,0)==0x00504448&&word(hdp,8)>=WORLD_HIT_COUNT&&
        hts&&word(hts,0)==0x00535448&&word(hts,8)>=WORLD_SHAPE_COUNT;
}
/* Native hunter time continues through damage reactions and stops with gameplay. */
static void world_pending_timer(void *a)
{
    if(world.actor!=(uptr)a || world.epoch!=byte(a,AREA))return;
    float dt=real(a,0x1c)/60.f;
    if(dt<=0 || dt>=.5f || !world_ready(a))return;
    /* A stagger can interrupt the landing pose before its normal F15 commit. */
    if(world_path.landed && !world_path.done && world_path.actor==(uptr)a &&
       world_path.area==byte(a,AREA) && (world.move!=W_LAND ||
       u16(a,STATE)!=16 || u16(a,ACTION)!=w_action(W_LAND)))
        world_path_finish(a);
    world_follow_tick(a,dt);
#if ML_WORLD_PRESENTATION
    world_helm_stroke_tick(a);
#endif
}
static const float world_back_roll_rate=1.0f;
static struct { void *actor; unsigned epoch, facing, sample; } world_back_roll_pending;
static void *world_back_roll_actor;
static unsigned world_back_roll_epoch,world_back_roll_action;

static void world_back_roll_arm(void *a,unsigned facing)
{
    world_back_roll_pending.actor=a;
    world_back_roll_pending.epoch=byte(a,AREA);
    world_back_roll_pending.facing=facing;
    world_back_roll_pending.sample=sample_sequence;
}
static unsigned world_back_roll_bind(void *a,unsigned motion)
{
    unsigned action=u16(a,ACTION);
    if(world_back_roll_pending.actor!=a||u16(a,STATE)!=1||
       !((action==6&&motion==28)||(action==13&&motion==5013)||(action==14&&motion==5012)))
        return 0;
    world_back_roll_pending.actor=0;
    if(world_back_roll_pending.epoch!=byte(a,AREA)||sample_sequence-world_back_roll_pending.sample>2)
        return 0;
    void *resource=(void *)(uptr)word(a,0xf04+20);
    void *bank=resource?(void *)(uptr)word(resource,0x64):0;
    if(!bank||u16(bank,6)<=WORLD_BACK_ROLL_SLOT||!word(bank,8+WORLD_BACK_ROLL_SLOT*4))
        return 0;
    unsigned facing=world_back_roll_pending.facing;
    put(a,HEADING,facing);
    put(a,TARGET,facing);
    world_back_roll_actor=a;
    world_back_roll_epoch=byte(a,AREA);
    world_back_roll_action=action;
    set_real(a,0x14b0,world_back_roll_rate);
    log_event("world_attack_roll",(u32)(uptr)a,facing,motion,WORLD_BACK_ROLL_SLOT);
    return 5000+WORLD_BACK_ROLL_SLOT;
}
static unsigned world_drawn_roll_bind(void *a,unsigned motion)
{
    if(u16(a,STATE)!=1 || !(byte(a,DRAWN)&1) || (word(a,AIR)&0x400))return 0;
    unsigned action=u16(a,ACTION),slot=0;
    /* Native 1:27 is the drawn recovery roll after knockback. Its facing
     * and displacement are selected by GU before binding the forward pose. */
    if((action==6 || action==27) && motion==28)slot=136;
    if(action==13 && motion==5013)slot=138;
    if(action==14 && motion==5012)slot=137;
    if(!slot || !world_ready(a))return 0;
    void *resource=(void *)(uptr)word(a,0xf04+20);
    void *bank=(void *)(uptr)word(resource,0x64);
    if(!word(bank,8+4*slot))return 0;
    log_event("world_drawn_roll",(u32)(uptr)a,action,motion,slot);
    return 5000+slot;
}
static void world_back_roll_end(void *a)
{
    if(world_back_roll_actor!=a)return;
    world_back_roll_actor=0;
    set_real(a,0x14b0,1);
    set_real(a,0x50c,1);
}

static void world_empty_gauge(void *a)
{
    put(a,0x2780,0);
    set_real(a,0x3334,0);
    world_normal_gauge_tenths=0;
    world_regen_fraction=0;
}

static void (*world_original_rank_change)(void *,int);
static void world_native_rank_change(void *a,int change)
{
    world_original_rank_change(a,change);
    /* The R chain keeps GU's roundslash handler. Clear the inner gauge on
     * its successful award, including a refresh at the red tier. */
    if(change>0 && local_guild(a) && u16(a,STATE)==16 && u16(a,ACTION)==30 &&
       u16(a,MOTION)==0x500+W_SLOT_ROUND)
        world_empty_gauge(a);
}

static void world_pay(void *a,WDecision d)
{
    if(d.rank_delta)((void (*)(void *,int))(main_base+0x119ed98))(a,d.rank_delta);
    /* Native gauge subtraction can refuse during GU's no-cost timer. Foresight
     * spends the whole source gauge, including its full-gauge glow timer. */
    if(d.gauge_clear)world_empty_gauge(a);
    if(d.gauge_delta){int next=(int)word(a,0x2780)+d.gauge_delta;put(a,0x2780,next<0?0:next>100?100:(unsigned)next);}
    if(d.gauge_fill)((void (*)(void *,int,int))(main_base+0x2a309c))(a,100,-1);
    if(d.regen_seconds)world_regen=(float)d.regen_seconds;
}
static void world_cleanup(void *a)
{
    world_close_hit(a);world_counter_seen=0;world_detector_clear();
    if(world_bound&&world_bound_actor==(u32)(uptr)a){
        set_real(a,0x50c,1);set_real(a,0x14b0,1);
        for(unsigned i=0;i<4;++i)put(a,0x1100+4*i,0);
    }
    world_bound=0;
}
static float world_motion_speed(void *a,const WEvent *e)
{
    float speed=w_float(world.source,W_FLOAT_SPEED,real(a,FRAME));
    /* Default to World's Quick Sheathe 3 during its flagged start phase:
     * 1 + (1.4 - 1) * wp03_param8b0(0.4). Do not stack GU's skill again. */
    if(world.move==W_SHEATHE&&(e->common2&0x80000u))speed*=1.16f;
    return speed;
}
static void world_hit_tick(void *a,const WEvent *e)
{
    unsigned helm=e->hit==82&&(world.move==W_DOWN||world.move==W_LAND);
    if(helm){
        if(world_attack_owned)world_close_hit(a);
        return;
    }
    /* Source COL lingering flag/e4 is a1.5-simulation-frame per-target
     * cooldown (12d71b2 ->12d5370 ->12dd59c). Fresh native IDs bypass GU's
     * once-per-swing ledger; the per-target query enforces that cooldown. */
    if(world_hit==e->hit)return;
    world_close_hit(a);world_hit=e->hit;
    if(e->hit<0)return;
    const WHit *hit=0;
    for(unsigned i=0;i<sizeof(world_hits)/sizeof(*world_hits);++i)
        if(world_hits[i].source==(unsigned)e->hit){hit=world_hits+i;break;}
    if(!hit)return;
    ((void (*)(void *,u32,u32,u32))(main_base+0x2b7240))(a,0,hit->hit,0);
    world_attack_id=u16(a,0x3054);world_attack_actor=(u32)(uptr)a;world_attack_owned=1;
    put(a,0x30a8,hit->shape);
#if ML_WORLD_PRESENTATION
    if(world.move==W_BIG)*(uint16_t *)((uptr)a+0x3072)=0;
#endif
    set_real(a,0x307c,0);set_real(a,0x3080,10000);
    if(world.move==W_THRUST||world.move==W_DOWN||world.move==W_LAND)
        put(a,0x3050,word(a,0x3050)|0x08000000u);
    log_event("world_hit_open",(u32)(uptr)a,e->hit,hit->hit,(u32)real(a,FRAME));
}
static void world_commit(void *a,WDecision d)
{
    unsigned owned_abort=d.kind==W_ABORT && world_bound && world_bound_actor==(u32)(uptr)a &&
        u16(a,STATE)==16 && u16(a,ACTION)==world_bound_action;
    unsigned gauge_before=word(a,0x2780);
    world_pay(a,d);
#if ML_WORLD_INPUT_VM
    if(d.kind==W_ENTER && d.move==W_GROUND && world.ground_node==1)
        log_event("world_spirit_charge",(u32)(uptr)a,gauge_before,word(a,0x2780),world.spirit_paid);
#endif
    if(d.kind==W_KEEP)return;
    iai_round_sheathe_owner=a;
    iai_round_sheathe_roles=d.kind==W_ENTER&&d.source==306&&w_source(u16(a,MOTION))==109?3u:0u;
    world_run_actor=0;
    world_idle_actor=0;
    if(d.kind==W_IDLE && world_bound && world_bound_actor==(u32)(uptr)a){
        world_idle_actor=a;world_idle_motion=u16(a,MOTION);world_idle_epoch=byte(a,AREA);
    }
    unsigned loop=d.kind==W_NATIVE&&
        ((d.native_action==25&&(u16(a,MOTION)==0x569||u16(a,MOTION)==0x570))||(d.native_action==4&&u16(a,MOTION)==0x56b));
    world_loop_actor=loop?(u32)(uptr)a:0;
    if(loop){world_loop_epoch=byte(a,AREA);world_loop_action=d.native_action;world_loop_facing=d.heading;}
    world_r_gate.active=0;
    if(d.kind!=W_ENTER||d.move<W_RISE||d.move>W_DOWN)world_physics_end(a);
    if(d.kind==W_ENTER){
#if ML_WORLD_PRESENTATION && WORLD_AUDIO_GROUND
        const float *point=(const float *)((uptr)a+0x40);
        if(
           (d.move==W_FORESIGHT && world.foresight_gauge) || (d.move==W_THRUST && world.rank))
            world_audio_epv(a,25505,point);
        if(d.move==W_BIG && world.rank)world_iai_draw_sound(a,50);
        if(d.move==W_THRUST)world_thrust_charge_played=world_thrust_release_played=0;
        if(d.move==W_RISE)world_audio_thrust_release(a,point);
        if(d.move==W_RISE)world_helm_wave_played=0;
#endif
#if ML_WORLD_PRESENTATION
        if(d.move==W_BIG)world_iai_contact=0;
#endif
        if(d.move==W_DOWN && d.manual_helm)world_path_manual_cut();
        if(d.move==W_RISE){
            world_path_begin(a);
            world_helm_tier=world.rank;
            world_helm_count=world_helm_hit_sample=world_helm_emitted=0;
            for(unsigned i=0;i<7;++i){world_follow[i].live=0;world_follow[i].remaining=0;}
            for(unsigned i=0;i<10;++i)world_primary_cooldown[i].target=0;
            world_rise_dx=real(a,0x3040)-real(a,0x40);
            world_rise_dz=real(a,0x3048)-real(a,0x48);
        }
        if(d.move==W_BIG){world_follow[7]=(WFollow){0};world_camera_begin(a);}
    }
    world_cleanup(a);ml_reset(&controller);
    ++submitting;
    if(d.kind==W_ENTER||d.kind==W_MOTION){
        log_event("world_source_transition",(u32)(uptr)a,w_source(u16(a,MOTION)),d.source,(u32)(real(a,FRAME)*1000));
        world_entry_blend=d.motion_contract?d.blend:world_iai_blend(d.source,w_source(u16(a,MOTION)),real(a,FRAME));
        world_entry_start=d.motion_contract?d.start:0;world_entry_speed=d.motion_contract?d.speed:1;
        put(a,HEADING,d.heading);put(a,TARGET,d.heading);
        if(d.kind==W_ENTER)virtual_request(a,16,w_action(d.move),0);
        log_event("world_enter",(u32)(uptr)a,d.move,d.source,d.slot);
    }else if(d.kind==W_NATIVE){
        log_event("world_native_follow",(u32)(uptr)a,d.native_action,u16(a,MOTION),(u32)real(a,FRAME));
        unsigned flags=d.native_action>=16?0x8000:0;
        if((d.native_action==16||d.native_action==17)&&(u16(a,MOTION)==0x569||u16(a,MOTION)==0x56b)){
            /* Preserve the observed native solo-R request's turn flags.
             *2ab670 consumes1000/8000 differently when adjusting heading. */
            flags=0x1000;
            log_event("world_chord_solo",(u32)(uptr)a,d.native_action,flags,0);
        }
        put(a,HEADING,d.heading);put(a,TARGET,d.heading);
        virtual_request(a,16,d.native_action,flags);
        world_loop_heading(a);
    }else if(d.kind==W_NATIVE_R){
        unsigned current=u16(a,ACTION),previous=u16(a,0x250c),gauge=word(a,0x2780),target=0;
        /* Native reference: I=16/17 powered/unpowered. SpiritStab22
         * resumes II24; upper25 from II18/19/23/24 resumes III27. Native
         * II costs15 and III costs20; selected native handlers own spending. */
        if(current==22)target=gauge>=15?24:0;
        else if(current==25&&(previous==18||previous==19||previous==23||previous==24))target=gauge>=20?27:0;
        else target=gauge>=15?16:17;
        log_event("world_chord_solo",(u32)(uptr)a,target,0x1000,gauge);
        if(target)virtual_request(a,16,target,0x1000);
    }else if(d.kind==W_RUN){
        world_run_actor=a;world_run_epoch=byte(a,AREA);world_run_generation=bind_generation;
        virtual_request(a,2,0,0);
    }else if(d.kind==W_ROLL){
        if(d.slot==WORLD_BACK_ROLL_SLOT)world_back_roll_arm(a,d.heading);
        put(a,HEADING,d.heading);put(a,TARGET,d.heading);
        virtual_request(a,1,d.native_action?d.native_action:6,12);
    }
    else if(d.kind==W_IDLE)((void (*)(void *,u32,u32,u32,u32,u32,u32))(main_base+0x2b6e94))(a,0,0,0,0,0,0);
    else if(owned_abort)virtual_request(a,1,0,0);
    --submitting;
}
/* Common roll action IDs refer to the native heading. Back rolls use the
 * imported roll pose even when the common action is a front or side roll. */
static unsigned world_roll_source(void *a)
{
    if(u16(a,STATE)!=1 || !(byte(a,DRAWN)&1))return 0;
    unsigned action=u16(a,ACTION),motion=u16(a,MOTION);
    if(action!=6 && action!=13 && action!=14 && action!=27)return 0;
    if(motion==WORLD_BACK_ROLL_MOTION)return 10;
    if((action==6 || action==27) && (motion==28 || motion==0x588))return 11;
    if(action==13 && (motion==0x50d || motion==0x58a))return 13;
    if(action==14 && (motion==0x50c || motion==0x589))return 12;
    return 0;
}
/* Node 52 is the roll-specific step into the overhead slash; 8 and 9
 * are direct edges to the left and right moving slashes. */
enum { ROLL_STEP=52, ROLL_FADE_L=8, ROLL_FADE_R=9 };
static struct {
    unsigned actor,epoch,generation,down,node;
    float confirm;
} roll_link;
static unsigned roll_stage(const WEvent *e,unsigned node)
{
    WInput input=node==ROLL_FADE_L?WI_FADE_LEFT:node==ROLL_FADE_R?WI_FADE_RIGHT:WI_X;
    return (e->input[input.word]>>input.shift)&3;
}
static WDecision world_roll_step(void *a,const WObservation *o)
{
    unsigned source=world_roll_source(a);
    if(!source || world.move || !o->grounded || !o->alive || !o->resources_ready ||
       world.actor!=o->base.actor || world.epoch!=o->base.epoch){
        roll_link.actor=0;
        return (WDecision){0};
    }
    if(roll_link.actor!=o->base.actor || roll_link.epoch!=o->base.epoch ||
       roll_link.generation!=o->base.bind_generation){
        roll_link.actor=o->base.actor;roll_link.epoch=o->base.epoch;
        roll_link.generation=o->base.bind_generation;roll_link.down=0;roll_link.node=0;
    }
    float frame=o->base.animation_frame;
    const WEvent *e=w_event(source,frame);
    if(!e)return (WDecision){0};
    unsigned keys=o->base.held, buttons=keys&(ML_X|ML_A), fresh=buttons&~roll_link.down;
    roll_link.down=buttons;
    if(keys&(ML_R|ML_Y|ML_ZR)){roll_link.node=0;return (WDecision){0};}
    int delta=ml_heading_delta(o->base.input_heading,o->base.heading);
    unsigned lateral=0;
    if(source!=11 && o->base.magnitude>=50){
        if(delta>=8192 && delta<=24576)lateral=ROLL_FADE_L;
        if(delta<=-8192 && delta>=-24576)lateral=ROLL_FADE_R;
    }
    if(fresh && buttons==(ML_X|ML_A)){
        roll_link.node=lateral && roll_stage(e,lateral)?lateral:0;
        roll_link.confirm=frame;
    }else if(fresh==ML_X && buttons==ML_X && roll_stage(e,ROLL_STEP)){
        roll_link.node=ROLL_STEP;
        /* On a lateral input, allow the second button of X+A to join. */
        roll_link.confirm=frame+(lateral?3.f:0.f);
    }
    if(roll_link.node){
        unsigned node=roll_link.node,stage=roll_stage(e,node);
        if(stage==3 && (frame>=roll_link.confirm || !buttons)){
            roll_link.node=0;
            log_event("world_roll_attack",source,(unsigned)(frame*100),node,o->base.bind_generation);
            return w_roll_attack(&world,o,source,node);
        }
        if(stage)return (WDecision){0};
        roll_link.node=0;
    }
    /* Movement commands 7/8 share TIML permission bits 2/3. Native
     * locomotion consumes the stick and handles turning and floor travel. */
    if(!buttons && !(keys&ML_B) && o->base.magnitude>=25 && ((e->input[0]>>2)&3)==3){
        log_event("world_roll_run",source,(unsigned)(frame*100),o->base.magnitude,o->base.bind_generation);
        return (WDecision){.kind=W_RUN};
    }
    return (WDecision){0};
}

static unsigned world_request(void *a,unsigned state,unsigned action,unsigned flags)
{
    MLObservation raw=observe(a,0);w_keys_tick(&world.keys,&raw);
    if(world.actor!=(u32)(uptr)a||world.epoch!=byte(a,AREA)||(int16_t)u16(a,HP)<=0)return 0;
    if(world_floor_depth&&world_air_owner(a)&&state==64&&action==33)return 1;
    /* GU has already queried the floor at the new X/Z. Its normal snap
     * ends at 30 units; extend only the bound Foresight's ordinary fall. */
    if(world_floor_depth&&world.move==W_FORESIGHT&&world_bound&&world_bound_actor==(u32)(uptr)a&&
       u16(a,STATE)==16&&u16(a,ACTION)==w_action(W_FORESIGHT)&&u16(a,MOTION)==0x500+world.slot&&
       state==4&&action==1){
        float floor=real(a,0x10f0),drop=real(a,0x44)-floor;
        if(drop>0&&drop<=120){
            set_real(a,0x44,floor);set_real(a,0x1014,0);
            *(unsigned char *)((uptr)a+0x2505)=0;
            log_event("world_step_down",(u32)(uptr)a,(u32)(drop*100),action,(u32)real(a,FRAME));return 1;
        }
    }
    if(world_damage_depth&&world_armor>0&&(int16_t)u16(a,HP)>0&&
       (state==4||state==8||state==64))return 1;
#if ML_WORLD_INPUT_VM
    if(!world.move && state==16 && action==41 && !(word(a,AIR)&0x400) &&
       world_roll_source(a) && world_ready(a))return 1;
    unsigned attack=state==16&&w_guild_attack(action);
    /* Native stick+B uses side rolls 13/14 before the combo VM runs. */
    unsigned roll=state==1&&(action==6||action==13||action==14);
    if(world.move){
        if((attack||roll||(state==1&&action==0)) &&
           u16(a,STATE)==16 && u16(a,ACTION)==w_action(world.move))return 1;
        world_physics_end(a);
        world_commit(a,w_leave(&world));world_cleanup(a);
        world.controls=(WControls){0};
        log_event("world_interrupt",(u32)(uptr)a,state,action,0);
        return 0;
    }
    if(world_r_gate.active&&(!attack||action!=world_r_gate.action))world_r_gate.active=0;
    if(!(attack||roll)||!(byte(a,DRAWN)&1)||
       (word(a,AIR)&0x400)||!world_ready(a))return 0;
    unsigned source=w_guild_source(u16(a,STATE),u16(a,ACTION),u16(a,MOTION));
    /* DIAGNOSTIC ONLY: record every native action-4 (thrust) request with
     * its full input context (source, current action/motion, held buttons
     * and the A-command state), so a replay log can tell a genuine A press
     * apart from GU's own buffered getup thrust. No gameplay change. */
    if(action==4){
        const WCommands *c=&world.controls.commands;
        unsigned a32=(w_command_has(c->raw,32))|(w_command_has(c->observed,32)<<1)|
            (w_command_has(c->buffered,32)<<2)|(w_command_has(c->executable,32)<<3);
        log_event("world_thrust_request",(u32)(uptr)a,source,
            ((u32)u16(a,ACTION)<<16)|u16(a,MOTION),(held<<16)|a32);
        /* DEBOUNCE: the raw-executable path can fire a thrust the instant A
         * is pressed, before the button matures through its wait window.
         * Require A to have matured (left `waiting`) so sub-threshold taps
         * are dropped. A held-and-matured A press is untouched. */
        const WButton *ab=&world.controls.buttons[1]; /* A */
        if(ab->waiting){
            log_event("world_thrust_debounce",(u32)(uptr)a,source,
                (u32)(ab->age*1000.f),a32);
            return 1;
        }
    }
    if(!source)return 0;
    if(roll && w_spirit_ground_roll(source,u16(a,ACTION),u16(a,0x250c)))return 1;
    if(attack && w_spirit_ground_main(source) &&
       ((action>=7 && action<=14) || (action>=18 && action<=30) || action==50))
        return 1;
    if(attack && source==107 && w_spirit_upper(u16(a,ACTION),u16(a,0x250c)) &&
       ((action>=8 && action<=19) || (action>=26 && action<=29)))return 1;
    if(attack && source==112 && ((action>=8 && action<=14) ||
       action==28 || action==29 || action==23 || action==24))return 1;
    /* The command graph resolves these drawn, grounded openers after chord confirmation. */
    if(source==1 && attack && (action==0 || action==4 || action==8) && !(held&(ML_Y|ML_ZR)))return 1;
    /* GU can offer III before the pad update or replay it after release.
     * The command VM alone dispatches solo R from these ordinary attacks. */
    if(attack&&(action==16||action==17||action==18||action==19||action==26||action==27)&&
       w_guild_spirit_opener(u16(a,ACTION),u16(a,MOTION),u16(a,0x250c)))return 1;
    unsigned partner=held&(ML_X|ML_A|ML_B|ML_Y|ML_ZR);
    const WEvent *event=w_event(source,source==1?0:real(a,FRAME));
    /* GU can offer the draw-upper before the command VM sees this pad
     * sample. The same thrust's X edge owns the native combo upper. */
    if(attack&&action==7&&((source==105&&u16(a,ACTION)==4)||(source==112&&u16(a,ACTION)==22))&&event&&
       ((event->input[WI_X.word]>>WI_X.shift)&3)&&
       ((held&ML_X)||w_command_has(world.controls.commands.buffered,25)||
        w_command_has(world.controls.commands.executable,25)))return 1;
    /* GU may submit a buffered solo after both physical buttons were
     * released, but before the World partner pulse or execute window.
     * Reserve only a chord actually collected on this same primary motion. */
    const WControls *controls=&world.controls;
    if(world_r_gate.active&&world_r_gate.actor==(u32)(uptr)a&&
       world_r_gate.generation==bind_generation&&world_r_gate.motion==u16(a,MOTION)&&
       world_r_gate.owner_action==u16(a,ACTION))return 1;
    if(event&&world.input_motion==u16(a,MOTION)&&!(held&(ML_Y|ML_ZR))){
        static const unsigned ids[]={53,60,24};
        for(unsigned i=0;i<(source==1?1u:3u);++i){
            unsigned id=ids[i];
            WInput input=i==0?WI_THRUST:i==1?WI_FORESIGHT:WI_SHEATHE;
            if(!(i==1?w_foresight_stage(source,event):((event->input[input.word]>>input.shift)&3)))continue;
            if(world.gu_chord_wait==id||w_command_has(controls->commands.buffered,id)||
               w_command_has(controls->commands.executable,id))return 1;
        }
    }
    /* A late native solo can be submitted on the leading physical edge.
     * In an open chord window keep that exact GU packet until the leading
     * button's World confirmation, or until its overlapping chord wins. */
    if(attack&&(u16(a,STATE)==16||source==1)&&event&&world.input_motion==u16(a,MOTION)&&
       (held==ML_R||held==ML_X||held==ML_A)){
        unsigned button=held==ML_R?2:held==ML_A?1:0;
        WInput input=held==ML_A?WI_FORESIGHT:WI_THRUST;
        unsigned open=(held==ML_A?(w_foresight_stage(source,event)&2):((event->input[input.word]>>input.shift)&2))||
            (held==ML_R&&(((event->input[WI_SHEATHE.word]>>WI_SHEATHE.shift)|
                           w_foresight_stage(source,event))&2));
        const WButton *key=controls->buttons+button;
        /* Idle has the global execute bit, not per-command TIML bits. */
        if(source==1)open=held==ML_R||held==ML_X;
        if(open&&!key->held&&(key->waiting||!key->raw)){
            world_r_gate.active=1;world_r_gate.actor=(u32)(uptr)a;world_r_gate.epoch=byte(a,AREA);
            world_r_gate.motion=u16(a,MOTION);world_r_gate.generation=bind_generation;
            world_r_gate.action=action;world_r_gate.flags=flags;world_r_gate.button=button;
            world_r_gate.owner_action=u16(a,ACTION);world_r_gate.owner_state=u16(a,STATE);return 1;
        }
    }
    if(source==110 && attack && (action==8||action==28||action==29) &&
       event && !(held&(ML_R|ML_B|ML_Y|ML_ZR)) &&
       (held&(ML_X|ML_A))==(ML_X|ML_A))return 1;
    if(!(held&ML_R))return 0;
    if(source==1)return partner==ML_X;
    WInput input;
    if(partner==ML_X)input=WI_THRUST;
    else if(partner==ML_A)input=WI_FORESIGHT;
    else if(partner==ML_B)input=WI_SHEATHE;
    else return 0;
    return event && (partner==ML_A?w_foresight_stage(source,event):((event->input[input.word]>>input.shift)&3));
#else
    if(world.move){
        if((state==1&&action<=14)||state==2||state==16)return 1;
        world_commit(a,w_leave(&world));world_cleanup(a);
        log_event("world_interrupt",(u32)(uptr)a,state,action,0);
    }
    unsigned source=w_source(u16(a,MOTION));
    const WEvent *event=w_event(source,real(a,FRAME));
    if(!world.move&&u16(a,STATE)==16&&state==16&&action==16&&
       (source==105||source==107)&&held&ML_A&&!(held&(ML_X|ML_B))&&event&&
       ((event->input[WI_FORESIGHT.word]>>WI_FORESIGHT.shift)&3)&&world_ready(a)){
        /* A native buffered R is still a real command if its tap ended
         * before this request. A held A upgrades it to the World chord. */
        world.queued=W_FORESIGHT;world.queued_mask=ML_R|ML_A;world.queued_source=source;
        world.queued_word=WI_FORESIGHT.word;world.queued_shift=WI_FORESIGHT.shift;
        world.queued_heading=u16(a,HEADING);
        return 1;
    }
    /* GU can publish its buffered X request after the raw tap has ended.
     * Its native permission is authoritative for this ordinary GU motion.
     * Redirect draw-upper7 to combo-upper25, preserving the native timing
     * and current facing rather than inserting draw prep116 / a re-aim. */
    if(!world.move&&source==105&&u16(a,STATE)==16&&u16(a,ACTION)==4&&
       state==16&&action==7&&world_ready(a)&&!(word(a,AIR)&0x400)){
        if(held&ML_R)return 1;
        world.queued=0;world.consumed|=ML_X;
        log_event("world_loop_native",(u32)(uptr)a,action,25,(u32)(real(a,FRAME)*1000));
        world_commit(a,(WDecision){.kind=W_NATIVE,.native_action=25,.heading=u16(a,HEADING)});
        return 1;
    }
    if(!world.move&&u16(a,STATE)==16&&state==16&&action>=16&&action<154&&
       source>=101&&source<=110&&source!=104&&source!=106&&source!=108&&
       world_ready(a)&&!(word(a,AIR)&0x400)&&event&&
       ((event->input[WI_R.word]>>WI_R.shift)&3)&&
       (held==ML_R||(world.queued==0x300&&world.queued_source==source)))return 1;
    if(world_r_gate.active&&world_r_gate.actor==(u32)(uptr)a&&world_r_gate.epoch==byte(a,AREA)&&
       world_r_gate.motion==u16(a,MOTION)&&world_r_gate.generation==bind_generation&&
       state==16&&action==world_r_gate.action)return 1;
    if(!world.move&&u16(a,STATE)==16&&source&&event&&world_ready(a)&&
       !(word(a,AIR)&0x400)&&state==16&&action>=16&&action<154&&
       held==ML_R&&((event->input[WI_FORESIGHT.word]>>WI_FORESIGHT.shift)&3)&&
       (!(world.keys.ready&ML_R)||((event->input[WI_R.word]>>WI_R.shift)&3)!=3)){
        if(!world_r_gate.active){
            world_r_gate.active=1;world_r_gate.actor=(u32)(uptr)a;world_r_gate.epoch=byte(a,AREA);
            world_r_gate.motion=u16(a,MOTION);world_r_gate.generation=bind_generation;
            world_r_gate.action=action;world_r_gate.flags=flags;
            log_event("world_chord_wait",(u32)(uptr)a,action,u16(a,MOTION),(u32)real(a,FRAME));
        }
        return 1;
    }
    if(!world.move&&u16(a,STATE)==16&&state==16&&action<154&&
       !(held&(ML_R|ML_B|ML_Y))&&(held&(ML_X|ML_A))!=(ML_X|ML_A)&&
       ((source==105&&(held&ML_X))||(source==107&&(held&ML_A))))return 1;
    /* Native R can submit spirit-I before the common update when gauge>0.
     * Reserve the neutral R+X gesture at that request boundary as well. */
    if((held&(ML_R|ML_X))==(ML_R|ML_X)&&!(held&(ML_A|ML_B))&&
       (byte(a,DRAWN)&1)&&!(word(a,AIR)&0x400)&&world_ready(a)&&
       (u16(a,STATE)==1||u16(a,STATE)==2)&&u16(a,ACTION)<=5&&state==16)return 1;
    /* Reserve only a recognized source combo; native X+A fade stays native. */
    unsigned selection=(held&ML_R)&&((held&(ML_X|ML_A|ML_B))!=0);
    if(selection&&w_source(u16(a,MOTION))&&u16(a,STATE)==16&&
       ((state==16&&action<154)||(state==1&&(action==0||action==6))))return 1;
    return 0;
#endif
}
#if ML_WORLD_INPUT_VM
static unsigned world_try_hunter_art(void *a,const WObservation *o)
{
    if(!world_bound||!o->alive||!o->grounded||
       o->base.native_action!=w_action(world.move)||o->base.motion!=0x500+world.slot||
       !w_private(o->state,o->base.native_action)||word(a,0x24a8))return 0;

    const WEvent *e=w_event(world.source,o->base.animation_frame);
    if(!e||e->hit>=0)return 0;
    unsigned roll=(e->input[WI_ROLL.word]>>WI_ROLL.shift)&3;
    unsigned spirit=(e->input[WI_R.word]>>WI_R.shift)&3;
    unsigned recovery=world.move==W_GROUND?roll==3:
        world.move==W_FORESIGHT?(roll||spirit==3):
        (world.move==W_THRUST||world.move==W_LAND||world.move==W_SMALL||world.move==W_BIG)&&roll;
    if(!recovery)return 0;

    /* Supply the ordinary GU Hunter Art command to its own evaluator during
     * private recovery. 0x8010/0xf1, predicate 19, is the shared stock entry.
     * The evaluator resolves the equipped slot and handles its native costs. */
    u32 command[31]={0};
    command[25]=0x00f18010u;command[26]=0x00130000u;
    u32 row[]={0,1,(u32)(uptr)command,0,0,0};
    u32 entry=(u32)(uptr)row;
    u32 table[]={0,0,1,0,0,(u32)(uptr)&entry};
    unsigned char *latched=(unsigned char *)((uptr)a+0x24b0);
    unsigned saved=*latched,source=world.source;
    *latched=0;put(a,0x24a8,(u32)(uptr)table);
    ((u32 (*)(void *))(main_base+0x2e9d54))(a);
    if(word(a,0x24a8)==(u32)(uptr)table){
        put(a,0x24a8,0);*latched=saved;
    }
    if(u16(a,STATE)==16&&u16(a,ACTION)==o->base.native_action)return 0;
    log_event("world_hunter_art",o->base.actor,source,(u32)(o->base.animation_frame*1000),
        (u16(a,STATE)<<16)|u16(a,ACTION));
    return 1;
}
#endif
static unsigned world_bind_pending(void *a,unsigned magnitude)
{
    if(!world.move||world_bound||u16(a,ACTION)!=w_action(world.move))return 0;
    ((void (*)(void *,u32,u32,u32))(main_base+0x282fd8))(a,0,0,0);
    *(unsigned char *)((uptr)a+5)=1;
    /* GU53a1dc adds two frames to positive blends and otherwise sets
     * internal10000 (root motion during interpolation). Flag80 avoids
     * that stock root mode; flag1 lets native280c1c advance the action
     * clock while poses blend (default GU freezes it until blend ends).
     * Keep the source duration, frame0 and unmodified event clock. */
    world_fade_bind(a,world.move==W_GROUND?world.source:0,0x500u+world.slot);
    original_layer(a,0,5000+world.slot,world_entry_blend>0?0x81:0,
                   world_entry_blend>2?world_entry_blend-2:0,world_entry_start,world_entry_speed);
    log_event("world_blend",(u32)(uptr)a,world.source,(u32)world_entry_blend,(u32)real(a,0x4f4));
    /* Stock common action1:2 uses vtable46c / 2a2560(a,0) to sheath.
     * Keep its packed flags intact while playing source cIaigiriWpOff312. */
    if(world.move==W_SHEATHE_END)
        ((void (*)(void *,unsigned))(main_base+0x2a2560))(a,0);
    world_physics_begin(a,world.move,magnitude);
    world_bound=1;world_bound_action=w_action(world.move);world_bound_actor=(u32)(uptr)a;
#if ML_WORLD_AUDIO_PROBE || ML_WORLD_PRESENTATION
    world_audio_begin(a);
#if ML_WORLD_PRESENTATION && WORLD_AUDIO_GROUND
    /* Small Iai -> R starts in clip 363, then joins Spirit I at F42. */
    if(world.move==W_GROUND && world.source==363 && world.spirit_paid)
        world_audio_epv(a,25505,(const float *)((uptr)a+0x40));
#endif
#if ML_WORLD_PRESENTATION && WORLD_AUDIO_GROUND
    if(world.move==W_LAND)
        world_audio_helm_land(a,real(a,FRAME),world_helm_count?world_helm_sound_point:0);
#endif
#endif
    world_fx_begin(a);
    world_detector_begin(a);
    log_event("world_bound",(u32)(uptr)a,world.move,u16(a,MOTION),word(a,0x1c));
    if(world.move==W_GROUND)log_event("world_ground_phase",(u32)(uptr)a,world.source,
        world.ground_node,(u32)(real(a,FRAME)*1000));
    return 1;
}
/* Native animation commands and private source clips use the same angle
 * profiles. Keep a separate turn clock for the native actor's current pose. */
static unsigned world_native_rotation(void *a,const WObservation *o,unsigned *heading)
{
    static WState turn;
    static unsigned generation;
    unsigned motion=o->base.motion;
    unsigned spirit=world_native_spirit(a);
    unsigned source=spirit?spirit:world_native_basic_source(a);
    if(world.move || !o->alive || o->state!=16 || motion==0x57e ||
       !(source==101||source==102||source==104||source==105||source==106||source==107||
         source==108||source==109||source==110||source==112)){
        turn.move=0;return 0;
    }
    if(!turn.move||turn.actor!=o->base.actor||turn.epoch!=o->base.epoch||
       generation!=o->base.bind_generation||source!=turn.source){
        turn=(WState){.actor=o->base.actor,.epoch=o->base.epoch,.move=W_GROUND,
                      .source=source,.slot=motion-0x500,.heading=o->base.heading};
        generation=o->base.bind_generation;
        /* The second bind of a running draw or sheathing roundslash is
         * a continuation. Its frame-zero turn was not requested again. */
        if(o->base.animation_frame>=24.f)turn.turn_seen=1;
    }
    unsigned rotated=w_rotation(&turn,o,heading);
    if(rotated && world_loop_actor==(u32)(uptr)a)world_loop_facing=*heading;
    return rotated;
}
static unsigned world_update(void *a,const MLObservation *b)
{
    if(run_sheath_owner==a){
        if(!run_sheath_active(a)||u16(a,MOTION)!=0x500+RUN_SHEATH_BODY){
            run_sheath_owner=0;
        }else if(real(a,FRAME)>=100.f ||
                 (u16(a,STATE)==2 && (b->native_action==2 || b->native_action==FLEE_ACTION) && real(a,FRAME)>=64.f)){
            /* The blade is on the back by frame 50. Match the legs of the
             * sprint cycle before handing the base layer back to locomotion. */
            float phase=0.f;
            if(b->native_action==2){
                phase=(real(a,FRAME)-60.f)*1.25f;
                if(phase>=50.f)phase-=50.f;
            }
            run_sheath_owner=0;
            original_layer(a,0,b->native_action==FLEE_ACTION?FLEE_MOTION:4,0x81,8.f,phase,1);
        }else{
            if(u16(a,STATE)==1 && b->native_action==3){
                ++submitting;virtual_request(a,2,1,0);--submitting;
                log_event("world_running_sheath",(uptr)a,u16(a,MOTION),u16(a,0x5f4),b->magnitude);
                return 1;
            }
        }
    }
    if(u16(a,STATE)==1 && !b->native_action && b->motion==0x501 && (byte(a,DRAWN)&1)){
        if(world_idle_pose_owner!=a && world_ready(a))
            world_native_layer(a,5001,0x81,6.f,b->animation_frame,1.f);
    }else if(world_idle_pose_owner==a)world_idle_pose_owner=0;
    if(world_back_roll_actor==a){
        if(u16(a,STATE)==1&&b->native_action==world_back_roll_action&&b->motion==WORLD_BACK_ROLL_MOTION&&
           world_back_roll_epoch==byte(a,AREA)){
            set_real(a,0x14b0,world_back_roll_rate);
            set_real(a,0x50c,world_back_roll_rate);
        }else world_back_roll_end(a);
    }
    world_loop_heading(a);
#if ML_WORLD_AUDIO_PROBE || ML_WORLD_PRESENTATION
    world_audio_tick(a);
#endif
    world_fx_tick(a);
    WObservation o={.base=*b,.state=u16(a,STATE),.previous_weapon_action=u16(a,0x250c),.drawn=byte(a,DRAWN)&1,
        .alive=(int16_t)u16(a,HP)>0,.grounded=!(word(a,AIR)&0x400),
        .rank=((unsigned (*)(void *))(main_base+0x119ed80))(a),.resources_ready=world_ready(a)};
    o.contact=world_contact(a);o.counter=world_counter_seen;
    o.contact_pause=real(a,0x27ac)>0||real(a,0x27b0)>0;
    /* These aerial actions use floor contact in place of the AIR ground bit. */
    unsigned aerial_spirit=o.state==16&&
        (b->motion==0x598||(b->native_action>=72&&b->native_action<=75&&
                           b->motion>=0x599&&b->motion<=0x59c));
    if(world_air_owner(a)||aerial_spirit)
        o.grounded=real(a,0x44)<=real(a,0x10f0)+1&&real(a,0x1014)<=0;
    /* GU 119e938 normally polls vtable+26c for the current contact.
     * The private ground driver replaces that update. Respect the native
     * sharpness / hitzone / Mind's Eye result while the hit record is live.
     * Stock LS requests 16:15 with 4000, which plays slot 221. */
    if(o.contact && o.alive && o.grounded && o.state==16 && world_bound &&
       world.actor==(u32)(uptr)a && world.epoch==o.base.epoch &&
       world.move==W_GROUND && world.source==101 && world_hit==44 &&
       b->native_action==w_action(W_GROUND) && b->motion==0x500+world.slot &&
       byte(a,0x3025) && byte(a,0x3026)!=0xff){
        unsigned result=((unsigned (*)(void *))(main_base+0x2a87a8))(a);
        log_event("world_step_edge",world.source,byte(a,0x3026),result,(u32)real(a,FRAME));
        if(result==0 && ((unsigned (*)(void *))(main_base+0x27bcd0))(a)){
            world_commit(a,w_leave(&world));
            world.controls=(WControls){0};
            ++submitting;virtual_request(a,16,15,0x4000);--submitting;
            log_event("world_step_rebound",u16(a,STATE),u16(a,ACTION),u16(a,MOTION),word(a,0x13f0));
            return 1;
        }
    }
    if(o.contact&&!world_contact_seen){world_contact_seen=1;
        unsigned gain=world_basic_gain();
        /* w03_00 #170 -> COL key 65 -> ATK 27 +176 = 0.10.
         * Credit the confirmed sword hit once, before the jump. This is
         * already in gauge points; do not apply the basic swing bonus. */
        if(o.alive&&world.actor==(u32)(uptr)a&&world.epoch==o.base.epoch&&
           world.move==W_THRUST&&world.source==170&&world_hit==65&&world_bound&&
           o.state==16&&b->native_action==w_action(W_THRUST)&&b->motion==0x500+world.slot){
            unsigned before=word(a,0x2780);
            if(before<100)world_original_gauge_gain(a,10,0,0);
            o.base.gauge=word(a,0x2780);
            if(o.base.gauge>=100)world_normal_gauge_tenths=0;
            log_event("world_thrust_gain",(u32)(uptr)a,before,o.base.gauge,world_hit);
        }
        if(o.alive && gain)world_gauge_gain(a,gain,0,0);
        {
            static unsigned aug_contact_dbg;
            static u32 aug_probe_actor;
            if (aug_probe_actor != (u32)(uptr)a) {
                aug_probe_actor = (u32)(uptr)a;
                log_event("aug_probe_a", (u32)(uptr)a,
                    (u16(a, 0x3352) << 16) | u16(a, 0x3350),
                    world_aug_get_weapon_key(),
                    world_aug_get_rare());
            }
            if (aug_contact_dbg < 20u) {
                ++aug_contact_dbg;
                unsigned lv_pack =
                    (world_aug_get_level(AUG_ATTACK) & 0xFu) |
                    ((world_aug_get_level(AUG_AFFINITY) & 0xFu) << 4) |
                    ((world_aug_get_level(AUG_DEFENSE) & 0xFu) << 8) |
                    ((world_aug_get_level(AUG_HEALTH) & 0xFu) << 12) |
                    ((world_aug_get_level(AUG_ELEMENT) & 0xFu) << 16);
                log_event("aug_stat",
                    (world_aug_get_rare() << 16) | (world_aug_is_active() << 8) | world_style_selected(),
                    lv_pack,
                    (u32)(uptr)a,
                    word(a, 0x30d0));
            }
        }
        log_event("world_contact",(u32)(uptr)a,world.source,word(a,0x30d0),word(a,0x30cc));}
    if(world.actor!=(u32)(uptr)a||world.epoch!=o.base.epoch){
        world_normal_gauge_tenths=0;
        world_physics_end(a);world_cleanup(a);world_regen=world_helm_regen=world_regen_fraction=world_armor=0;
        world_follow_clear();
    }
    if(world_last_sample!=sample_sequence){
        world_last_sample=sample_sequence;float dt=o.base.simulation_delta/60.0f;
        /* Advance the augment logic clock once per simulation frame so the
         * 0.2s lifesteal cooldown (12 frames @ 60fps) stays accurate. */
        world_aug_tick_frame();
        if(dt>0&&dt<.5f){
            world_detector_tick(a,dt);
            if(world_armor>0)world_armor-=dt;
        }
        if(!o.alive||!o.resources_ready){world_normal_gauge_tenths=0;world_regen=world_helm_regen=world_armor=0;world_follow_clear();}
    }
    if(world_bind_pending(a,o.base.magnitude))o.base=observe(a,1);
    unsigned heading;
    if(world_native_rotation(a,&o,&heading)||w_rotation(&world,&o,&heading)){
        put(a,HEADING,heading);put(a,TARGET,heading);o.base.heading=heading;
    }
    if(world.move==W_BIG&&world_bound&&u16(a,MOTION)==0x500+world.slot){
        /* World's animated root turns the actor, not just the skeleton's
         * extraction space. Keep the entry aim separate from that half turn.
         * Native GU pose and floor/collision evaluation remain authoritative. */
        unsigned facing=(world.heading+w_root_heading(world.source,real(a,FRAME)))&65535u;
        put(a,HEADING,facing);put(a,TARGET,facing);o.base.heading=facing;
    }
#if ML_WORLD_INPUT_VM
    if(world_try_hunter_art(a,&o))return 1;
#endif
    unsigned previous_source=w_source(o.base.motion);
    unsigned iais_waiting=0;
#if ML_WORLD_INPUT_VM
    if(previous_source==306){
        const WCommands *commands=&world.controls.commands;
        iais_waiting=(w_command_has(commands->buffered,25)||w_command_has(commands->executable,25))|
            ((w_command_has(commands->buffered,39)||w_command_has(commands->executable,39))<<1);
    }
#endif
    WDecision d=world_roll_step(a,&o);
    if(d.kind==W_ENTER)world_r_gate.active=0;
    else if(d.kind==W_KEEP)d=w_step(&world,&o);
#if ML_WORLD_INPUT_VM && ML_WORLD_INPUT_TRACE
    world_input_trace(a,&o);
#endif
    /* A native request changes action before the outgoing motion is unbound.
     * Let GU run the accepted action's first update instead of reissuing it
     * from the previous motion's still-open input window. */
    if(d.kind==W_NATIVE && o.state==16 && o.base.native_action==d.native_action)
        d=(WDecision){0};
    world_commit(a,d);w_input_finish(&world,&o,d);
    unsigned ground_link=(d.kind==W_ENTER||d.kind==W_MOTION) && d.move==W_GROUND &&
        (d.source==119||d.source==107||d.source==125||
         (d.source==102&&previous_source==125)||
         (d.source==103&&previous_source==110));
    if(d.kind==W_ENTER||ground_link){
        unsigned sheathe=(previous_source==105||previous_source==174)&&d.move==W_SHEATHE;
        unsigned iai=(d.move==W_SMALL&&(iais_waiting&1))||(d.move==W_BIG&&(iais_waiting&2));
        unsigned dive=previous_source==172&&d.move==W_DOWN&&o.base.animation_frame<60;
        if((sheathe||iai||dive||ground_link)&&world_bind_pending(a,o.base.magnitude)){
            log_event("world_input_bind",o.base.actor,previous_source,
                      (u32)(o.base.animation_frame*1000),(u32)(real(a,FRAME)*1000));
            o.base=observe(a,1);
            if((sheathe||ground_link)&&w_rotation(&world,&o,&heading)){
                put(a,HEADING,heading);put(a,TARGET,heading);
            }
        }
    }
    if(world_r_gate.active){
        unsigned valid=world_r_gate.actor==(u32)(uptr)a&&world_r_gate.epoch==byte(a,AREA)&&
            o.alive&&o.drawn&&o.grounded&&o.resources_ready&&!world.move&&
            u16(a,MOTION)==world_r_gate.motion&&bind_generation==world_r_gate.generation;
#if ML_WORLD_INPUT_VM
        if(!valid||u16(a,STATE)!=world_r_gate.owner_state||u16(a,ACTION)!=world_r_gate.owner_action)world_r_gate.active=0;
        else if(!world.controls.buttons[world_r_gate.button].waiting&&!world.gu_chord_wait){
            unsigned action=world_r_gate.action,flags=world_r_gate.flags;world_r_gate.active=0;
            ++submitting;virtual_request(a,16,action,flags);--submitting;
            return 1;
        }
#else
        if(!valid||u16(a,STATE)!=16||(held&(ML_A|ML_X|ML_B|ML_Y))||world.queued){
            world_r_gate.active=0;
        }else{
            const WEvent *solo=w_event(w_source(u16(a,MOTION)),real(a,FRAME));
            unsigned stage=solo?(solo->input[WI_R.word]>>WI_R.shift)&3:0;
            if(!stage)world_r_gate.active=0;
            else if((world.keys.ready&ML_R)&&stage==3){
                unsigned action=world_r_gate.action,flags=world_r_gate.flags;world_r_gate.active=0;
                ++submitting;virtual_request(a,16,action,flags);--submitting;
                log_event("world_chord_solo",(u32)(uptr)a,action,flags,0);
                return 1;
            }
        }
 #endif
    }
    if(world.move&&world_bound&&u16(a,MOTION)==0x500+world.slot){
        const WEvent *e=w_event(world.source,real(a,FRAME));
        if(e){float speed=world_motion_speed(a,e);set_real(a,0x50c,speed);set_real(a,0x14b0,speed);world_hit_tick(a,e);}
        world_physics_tick(a);
        if(world.move==W_SHEATHE&&real(a,FRAME)>=w_clip(world.source)->length-1){
            set_real(a,0x50c,0);set_real(a,0x14b0,0);
        }
    }
    return world.move||d.kind==W_ENTER||d.kind==W_NATIVE||d.kind==W_NATIVE_R||d.kind==W_ROLL||d.kind==W_RUN||d.kind==W_IDLE;
}
#include "world_damage_compat.h"

/* === Batch 3.12 v3 TEMPORARY READ-ONLY AFFINITY ENTRY PROBE (NO GAME WRITE) ===
 * Fixes vs v2:
 *  - Replaces .word d312_*_ret (R_ARM_ABS32 in R+X .text) with PC-relative
 *    PIC offset: .word d312_*_ret - (label + 8) (link-time R_ARM_REL32, zero
 *    runtime relocation in read-only .text).
 *  - Preserves vpush/vpop {d0-d15} (-mfpu=vfpv3-d16), r10 anchor (-fPIC safe),
 *    msr apsr_nzcvqg, FPSCR save/restore, and fail-closed d312_not_installed.
 */
static volatile u32 d312_gate_cnt = 0;
static volatile u32 d312_eval_cnt = 0;
static volatile uptr d312_gate_ret = 0; /* main_base + 0x171840 */
static volatile uptr d312_eval_ret = 0; /* main_base + 0x17184c */

__attribute__((used)) static void world_d312_log_aff(uptr attack, u32 raw_r0, u32 site) {
    if (!attack || (attack & 3u)) return;
    u32 flags30 = *(const u32 *)(attack + 0x30);
    u32 mem32   = *(const uint8_t  *)(attack + 0x32);
    int aff90   = *(const int16_t *)(attack + 0x90);
    u32 roll92  = *(const uint16_t *)(attack + 0x92);
    u32 pack_b  = ((mem32 & 0xFFu) << 24) |
                  ((raw_r0 & 0xFFu) << 16) |
                  ((raw_r0 & 0x2u) << 8) |
                  (roll92 % 100u);
    if (site == 0u) {
        u32 idx = __atomic_fetch_add(&d312_gate_cnt, 1u, __ATOMIC_RELAXED);
        if (idx < 64u) {
            log_event("d312_aff_g", idx + 1u, pack_b,
                      ((u32)roll92 << 16) | (u32)(aff90 & 0xFFFF), flags30);
        }
    } else {
        u32 idx = __atomic_fetch_add(&d312_eval_cnt, 1u, __ATOMIC_RELAXED);
        if (idx < 64u) {
            log_event("d312_aff_e", idx + 1u, (u32)aff90,
                      ((u32)roll92 << 16) | (roll92 % 100u), flags30);
        }
    }
}

__attribute__((naked)) static void world_d312_gate_stub(void) {
    __asm__ volatile(
        "sub     sp, sp, #4\n"
        "push    {r0-r12, lr}\n"
        "mrs     r4, apsr\n"
        "vmrs    r5, fpscr\n"
        "push    {r4, r5}\n"
        "mov     r8, r0\n"
        "mov     r10, sp\n"
        "bic     sp, sp, #7\n"
        "vpush   {d0-d15}\n"
        "mov     r0, r6\n"
        "mov     r1, r8\n"
        "mov     r2, #0\n"
        "bl      world_d312_log_aff\n"
        "ldr     r12, 1f\n"
        "2:\n"
        "add     r12, pc, r12\n"
        "ldr     r12, [r12]\n"
        "str     r12, [r10, #64]\n"
        "vpop    {d0-d15}\n"
        "mov     sp, r10\n"
        "pop     {r4, r5}\n"
        "vmsr    fpscr, r5\n"
        "msr     apsr_nzcvqg, r4\n"
        "pop     {r0-r12, lr}\n"
        "tst     r0, #2\n"
        "pop     {pc}\n"
        ".align 2\n"
        "1: .word d312_gate_ret - (2b + 8)\n"
    );
}

__attribute__((naked)) static void world_d312_eval_stub(void) {
    __asm__ volatile(
        "sub     sp, sp, #4\n"
        "push    {r0-r12, lr}\n"
        "mrs     r4, apsr\n"
        "vmrs    r5, fpscr\n"
        "push    {r4, r5}\n"
        "mov     r8, r0\n"
        "mov     r10, sp\n"
        "bic     sp, sp, #7\n"
        "vpush   {d0-d15}\n"
        "mov     r0, r6\n"
        "mov     r1, r8\n"
        "mov     r2, #1\n"
        "bl      world_d312_log_aff\n"
        "ldr     r12, 3f\n"
        "4:\n"
        "add     r12, pc, r12\n"
        "ldr     r12, [r12]\n"
        "str     r12, [r10, #64]\n"
        "vpop    {d0-d15}\n"
        "mov     sp, r10\n"
        "pop     {r4, r5}\n"
        "vmsr    fpscr, r5\n"
        "msr     apsr_nzcvqg, r4\n"
        "pop     {r0-r12, lr}\n"
        "ldrsh   r0, [r6, #0x90]\n"
        "pop     {pc}\n"
        ".align 2\n"
        "3: .word d312_eval_ret - (4b + 8)\n"
    );
}

static void world_d312_prepare_mid_probes(uptr base) {
    const u32 w_gate = *(const u32 *)(base + 0x17183cu);
    const u32 w_eval = *(const u32 *)(base + 0x171848u);
    if (w_gate != 0xe3100002u || w_eval != 0xe1d609f0u) {
        log_event("d312_refused", w_gate, w_eval, 0xe3100002u, 0xe1d609f0u);
        return;
    }
    d312_gate_ret = base + 0x171840u;
    d312_eval_ret = base + 0x17184cu;
    if (!d312_gate_ret || !d312_eval_ret) {
        log_event("d312_refused", 0u, 0u, 0x171840u, 0x17184cu);
        return;
    }
    /* Fail-closed: do NOT claim installed until wired to a verified 4-byte mid-function patcher */
    log_event("d312_not_installed", (u32)(uptr)world_d312_gate_stub,
              (u32)(uptr)world_d312_eval_stub, (u32)d312_gate_ret, (u32)d312_eval_ret);
}
/* === END Batch 3.12 v3 TEMPORARY READ-ONLY PROBE === */

/* DEF-B4: add the fixed term only to a fresh native DEF producer result.
 * e21e0 BL e2f50, e21e4 overwrites r0 (preserve original return anyway).
 * B3 proved local native recalculation during Lv0 -> Lv4 -> Lv0.
 * No saved adjustment, forced refresh, common getter or damage scaling. */
typedef u32 (*WorldDefProducer)(void *,void *,void *,u32);
static WorldDefProducer world_original_def_producer;
static unsigned world_def_producer_local(void *equip,void *mgr)
{
    uptr m=(uptr)mgr,max=~(uptr)0;
    return mgr&&(m&3u)==0u&&m<=max-0x9c5du&&
        (uptr)equip==m+0x80u&&byte(mgr,0x9c5c)==0u;
}
static u32 world_def_native_key(void *equip)
{
    return world_aug_make_weapon_key(u16(equip,0x18)&0x1fu,u16(equip,0x1a));
}
static unsigned world_def_actor_current(void *equip,void *actor)
{
    uptr a=(uptr)actor,max=~(uptr)0;
    /* Do not dereference a native actor until non-null, aligned, world actor
     * and record owner scalar equality have both been established. */
    return actor&&!(a&3u)&&a<=max-0x13d8u&&a==(uptr)world.actor&&
        word(equip,0x508)==(u32)a&&word(actor,0)==main_base+VT&&
        (word(actor,0x13cc)&1u)&&word(actor,0x13c4)==(u32)((uptr)equip-4u)&&
        world.epoch==byte(actor,AREA)&&(int16_t)u16(actor,HP)>0;
}
/* F1 raw type/amount e0b54 indices3/5 before e2db4; indices4/6
 * secondary. Native skills may alter derived amount; type must match.
 * Never require cleared nominal cache before attack producer. */
static unsigned world_f1_native(void *equip,void *actor,unsigned post,WF1Native *out)
{
    WF1Scope before,after;
    void *mgr=*(void **)(main_base+0x1885b58);
    if(!world_f1_scope(&before))return 0u;
    if(!world_def_producer_local(equip,mgr)){
        world_f1_skip(before.mode,5u,(u32)(uptr)equip,(u32)(uptr)mgr);return 0u;
    }
    if(!world_def_actor_current(equip,actor)){world_f1_skip(before.mode,6u,(u32)(uptr)actor,0u);return 0u;}
    if(!world_style_selected()||world_aug_get_last_wd_status()!=13u){
        world_f1_skip(before.mode,7u,0u,0u);return 0u;
    }
    u32 key=world_def_native_key(equip),slot=byte(actor,0x1051),epoch=world.epoch;
    u32 item=u16(equip,0x18),aux=u16(equip,0x1c),base=u16(equip,0x14c);
    if(key!=before.key||slot>=4u||word(mgr,0x1cu+4u*slot)!=(u32)(uptr)actor||
       !base||base>1600u||(word(actor,0x13cc)&8u)||u16(equip,0x352)||u16(equip,0x324)){
        world_f1_skip(before.mode,8u,key,(slot<<16)|base);return 0u;
    }
    for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i)){
        world_f1_skip(before.mode,11u,slot,i);return 0u;
    }
    u32 type=u16(equip,0x152),amount=u16(equip,0x156),derived=0u;
    unsigned typed=world_f4_primary_type(before.mode,type)&&amount>=1u&&amount<=128u;
    unsigned plain=!type&&!amount;
    if(u16(equip,0x154)||u16(equip,0x158)||
       (before.mode==2u?!plain:world_f1_level(before.mode,AUG_ELEMENT)?!typed:!plain&&!typed)){
        world_f1_skip(before.mode,9u,(type<<16)|amount,0u);return 0u;
    }
    if(post){
        derived=u16(equip,0x342);
        u32 derived_type=u16(equip,0x33e),active=u16(equip,0x320);
        if(derived_type!=type||active!=derived||
           u16(equip,0x340)||u16(equip,0x344)||u16(equip,0x322)||
           (type?(!derived||derived>128u):derived!=0u)){
            world_f1_skip(before.mode,10u,(derived_type<<16)|derived,active);return 0u;
        }
    }
    if(*(void **)(main_base+0x1885b58)!=mgr||!world_def_producer_local(equip,mgr)||
       !world_def_actor_current(equip,actor)||!world_style_selected()||
       world_aug_get_last_wd_status()!=13u||world.epoch!=epoch||world_def_native_key(equip)!=key||
       byte(actor,0x1051)!=slot||word(mgr,0x1cu+4u*slot)!=(u32)(uptr)actor||
       u16(equip,0x18)!=item||u16(equip,0x1c)!=aux||u16(equip,0x14c)!=base||
       (word(actor,0x13cc)&8u)||u16(equip,0x352)||u16(equip,0x324)||
       u16(equip,0x152)!=type||u16(equip,0x156)!=amount||u16(equip,0x154)||u16(equip,0x158)){
        world_f1_skip(before.mode,12u,key,epoch);return 0u;
    }
    for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i)){
        world_f1_skip(before.mode,11u,slot,i);return 0u;
    }
    if(post&&(u16(equip,0x33e)!=type||u16(equip,0x342)!=derived||u16(equip,0x320)!=derived||
       u16(equip,0x340)||u16(equip,0x344)||u16(equip,0x322))){
        world_f1_skip(before.mode,12u,key,epoch);return 0u;
    }
    if(!world_f1_scope(&after)||!world_f1_same_scope(&before,&after)){
        world_f1_skip(before.mode,12u,key,epoch);return 0u;
    }
    *out=(WF1Native){before.mode,key,before.revision,(type<<16)|amount,(item<<16)|aux};return 1u;
}
static unsigned world_def_fixed_bonus(unsigned level)
{
    /* Match the existing AUG_DEF[5] table, and bound the selector even if
     * configuration is malformed; no indexing by unvalidated level. */
    switch(level){case 1:return 15u;case 2:return 25u;case 3:return 35u;case 4:return 50u;default:return 0u;}
}
/* Same verified native local record as E2/E3, plus H4 solo slot.
 * B4's original producer may start with cleared temporary elemental
 * cache: pre-call proves config/owner/key/solo only. After original and
 * final check require exact nonzero typed primary and absent secondary. */
/* Additional explicit config guard for newly admitted legacy DE status.
 * Keep original typed DE allocation/context behavior otherwise intact. */
static unsigned world_f4_de_status_config(const WF1D *n)
{
    static const u32 dc[5]={0,1,2,3,5},ec[5]={0,1,3,5,7},def[5]={0,15,25,35,50},cap[3]={10,8,6};
    u32 d=n->defense,e=n->element,tier=world_aug_get_rare(),raw=world_aug_get_raw_mrare();
    if(n->mode||n->health||!d||d>4u||!e||e>4u||tier>2u||raw<7u||raw>10u||
       world_aug_map_mrare_to_tier(raw)!=(int)tier||world_aug_get_gu_rare()!=world_aug_raw_mrare_to_gu_rare(raw)||
       !world_aug_identity_valid()||!world_aug_binding_valid()||!world_aug_is_active()||
       world_aug_get_last_wd_status()!=13u||world_aug_get_weapon_key()!=n->key||
       world_aug_max_slots(tier)!=cap[tier]||dc[d]+ec[e]>cap[tier]||
       world_aug_used_slots()!=dc[d]+ec[e]||world_aug_slot_cost(AUG_DEFENSE,d)!=dc[d]||
       world_aug_slot_cost(AUG_ELEMENT,e)!=ec[e]||world_aug_bonus_defense()!=(int)def[d]||
       world_aug_bonus_element_true()!=(int)(3u*e))return 0u;
    return world_aug_get_rare()==tier&&world_aug_get_raw_mrare()==raw&&world_h2_config_revision()==n->revision;
}
static unsigned world_h5_typed_local(void *actor,const WorldAugHDE *scope,unsigned require_typed,WF1D *native)
{
    if(scope->health||!scope->defense||!scope->element||!world_h5_same_scope(scope)||
       !world_style_selected())return 0u;
    void *mgr=*(void **)(main_base+0x1885b58);
    if(!mgr)return 0u;
    uptr m=(uptr)mgr,max=~(uptr)0;
    if((m&3u)||m>max-0x9c5du)return 0u;
    void *equip=(void *)(m+0x80u);
    if(!world_def_producer_local(equip,mgr)||!world_def_actor_current(equip,actor))return 0u;
    u32 key=world_def_native_key(equip),slot=byte(actor,0x1051u);
    if((key>>16)!=0x0eu||key!=world_aug_get_weapon_key()||key!=native->key||slot>=4u||
       word(mgr,0x1cu+4u*slot)!=(u32)(uptr)actor)return 0u;
    for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i))return 0u;
    /* The old typed path has no raw/status signature. A raw status6..9
     * enters this separately qualified branch before native recalc and
     * can never fall back to typed if its native identity/fields fail. */
    u32 raw_type=u16(equip,0x152u),raw_amount=0u,item=0u,aux=0u;
    unsigned status=raw_type>=6u&&raw_type<=9u;u32 raw_base=0u,raw_rare=0u;
    if(status){
        if(!world_f4_de_status_config(native))return 0u;
        raw_base=u16(equip,0x14cu);raw_rare=world_aug_get_raw_mrare();
        raw_amount=u16(equip,0x156u);item=u16(equip,0x18u);aux=u16(equip,0x1cu);
        if(!raw_base||raw_base>1600u||(word(actor,0x13cc)&8u)||u16(equip,0x352u)||u16(equip,0x324u)||
           !raw_amount||raw_amount>128u||u16(equip,0x154u)||u16(equip,0x158u)||
           (item&0x1fu)!=0xeu||
           (native->item&&(native->item!=((item<<16)|aux)||native->typed!=((raw_rare<<24)|(raw_type<<16)|raw_amount))))return 0u;
    }else if(native->item)return 0u;
    u32 type=0u,base=0u,active=0u;
    if(require_typed){
        type=u16(equip,0x33eu);base=u16(equip,0x342u);active=u16(equip,0x320u);
        if((status?type!=raw_type:(type<1u||type>5u))||!base||base>128u||active!=base||
           u16(equip,0x340u)||u16(equip,0x344u)||u16(equip,0x322u))return 0u;
    }
    if(!world_h5_same_scope(scope)||*(void **)(main_base+0x1885b58)!=mgr||
       !world_def_producer_local(equip,mgr)||!world_def_actor_current(equip,actor)||
       world_def_native_key(equip)!=key||world_aug_get_weapon_key()!=key||byte(actor,0x1051u)!=slot||
       word(mgr,0x1cu+4u*slot)!=(u32)(uptr)actor)return 0u;
    for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i))return 0u;
    if(require_typed&&(u16(equip,0x33eu)!=type||u16(equip,0x342u)!=base||
       u16(equip,0x320u)!=active||u16(equip,0x340u)||u16(equip,0x344u)||
       u16(equip,0x322u)))return 0u;
    if(u16(equip,0x152u)!=raw_type)return 0u;
    if(status&&(!world_f4_de_status_config(native)||world_aug_get_raw_mrare()!=raw_rare||
       u16(equip,0x14cu)!=raw_base||(word(actor,0x13cc)&8u)||u16(equip,0x352u)||u16(equip,0x324u)||
       u16(equip,0x156u)!=raw_amount||
       u16(equip,0x154u)||u16(equip,0x158u)||u16(equip,0x18u)!=item||u16(equip,0x1cu)!=aux))return 0u;
    if(!world_h5_same_scope(scope)||world_aug_get_weapon_key()!=key)return 0u;
    if(status){native->typed=(raw_rare<<24)|(raw_type<<16)|raw_amount;native->item=(item<<16)|aux;}
    return 1u;
}
static u32 world_def_meta(void *equip,void *actor,u32 key,WF1D *scope,unsigned require_typed)
{
    unsigned valid=world_h5_def_scope(scope);
    u32 meta=scope->defense&0xffu;
    if(world_aug_binding_valid())meta|=1u<<8;
    if(world_aug_is_active())meta|=1u<<9;
    if(world_style_selected())meta|=1u<<10;
    if(key&&key==world_aug_get_weapon_key())meta|=1u<<11;
    if(actor)meta|=1u<<12;
    if(actor&&(uptr)actor==(uptr)world.actor)meta|=1u<<13;
    if(actor&&word(equip,0x508)==(u32)(uptr)actor)meta|=1u<<14;
    if(valid&&world_h5_def_local(actor,scope,require_typed))meta|=1u<<15;
    return meta;
}
static u32 world_def_producer(void *equip,void *actor,void *aux,u32 arg)
{
    uptr lr=(uptr)__builtin_return_address(0);
    void *mgr=0;
    unsigned local=0,own_before=0,epoch_before=0;
    u32 before=0,key_before=0,meta_before=0;
    WF1D scope_before={0u};
    if(lr==main_base+0xe21e4u){
        mgr=*(void **)(main_base+0x1885b58);
        local=world_def_producer_local(equip,mgr);
        if(local){
            before=u16(equip,0x346);
            key_before=world_def_native_key(equip);
            own_before=world_def_actor_current(equip,actor);
            if(own_before){epoch_before=world.epoch;meta_before=world_def_meta(equip,actor,key_before,&scope_before,0u);}
        }
    }
    u32 result=world_original_def_producer(equip,actor,aux,arg);
    if(!local||*(void **)(main_base+0x1885b58)!=mgr||
       !world_def_producer_local(equip,mgr))return result;
    u32 key=world_def_native_key(equip),base=u16(equip,0x346),out=base;
    WF1D scope,scope_final;
    u32 meta=world_def_meta(equip,actor,key,&scope,1u),lv=meta&0xffu;
    /* Only post-native cache is authoritative for this recalculation. */
    u32 typed=scope.element&&scope.defense?u16(equip,0x33eu):0u;
    u32 amount=scope.element&&scope.defense?u16(equip,0x342u):0u;
    unsigned bonus=world_def_fixed_bonus(lv),reason=0;
    /* Native e367c writes equip+346 (record+34a), after all native stat
     * math. Vanilla comparison metadata +3c8 is intentionally preserved.
     * Every rejected case leaves the fresh original result untouched. */
    if(!bonus)reason=1u;
    else if((meta&0xff00u)!=0xff00u||(key>>16)!=0x0eu||key!=key_before||
            (scope.element&&scope.defense&&(!world_f4_context_type(scope.mode,typed,scope.typed,scope.item)||!amount||amount>128u||
              u16(equip,0x320u)!=amount||u16(equip,0x340u)||u16(equip,0x344u)||u16(equip,0x322u))))reason=2u;
    else if(!own_before||world.epoch!=epoch_before||!world_def_actor_current(equip,actor))reason=3u;
    else if(before!=0u||base==0u||base>32767u-bonus)reason=4u;
    else if(meta_before!=meta||scope_before.health!=scope.health||scope_before.defense!=scope.defense||scope_before.element!=scope.element||
            scope_before.revision!=scope.revision||scope_before.mode!=scope.mode||scope_before.key!=scope.key||scope_before.typed!=scope.typed||scope_before.item!=scope.item||!world_h5_def_same_scope(&scope)||
            *(void **)(main_base+0x1885b58)!=mgr||!world_def_producer_local(equip,mgr)||
            world_def_native_key(equip)!=key||u16(equip,0x346)!=base||
            world_def_meta(equip,actor,key,&scope_final,1u)!=meta||scope_final.health!=scope.health||
            scope_final.defense!=scope.defense||scope_final.element!=scope.element||scope_final.revision!=scope.revision||scope_final.mode!=scope.mode||scope_final.key!=scope.key||scope_final.typed!=scope.typed||scope_final.item!=scope.item||world.epoch!=epoch_before||
            !world_def_actor_current(equip,actor)||
            (scope.element&&scope.defense&&(u16(equip,0x33eu)!=typed||
              u16(equip,0x342u)!=amount||u16(equip,0x320u)!=amount||
              u16(equip,0x340u)||u16(equip,0x344u)||u16(equip,0x322u)))||
            !world_h5_def_same_scope(&scope))reason=5u;
    else{
        /* A single aligned native halfword store. No RMW of old boosted
         * cache, no persistent shadow/base or write at Lv0. */
        *(volatile uint16_t *)((uptr)equip+0x346u)=(uint16_t)(base+bonus);
        out=*(const volatile uint16_t *)((uptr)equip+0x346u);
        if(out!=base+bonus)reason=6u;
    }
    /* New write path is INDEPENDENT of logging; no budget can disable it.
     * F0 native key; F1 entry cache/base; F2 readback/meta; F3 reason/ordinal.
     * 0 applied, 1 level 0/invalid, 2 binding/key gate, 3 actor/epoch,
     * 4 freshness/range, 5 final revalidation, 6 readback mismatch (no retry). */
    static u32 count,last_signature,call_ordinal,priority_mask,combo_priority_mask;
    u32 pair=(before<<16)|base,outmeta=(out<<16)|meta;
    u32 now=__atomic_add_fetch(&call_ordinal,1u,__ATOMIC_RELAXED),ap=(u32)(uptr)actor;
    /* Reserve one independent row for each first successful nonzero level,
     * plus the first validated Lv0 reset after an application. */
    u32 priority=0u;
    if(!reason&&scope.mode)priority=1u<<(25u+world_f1_class(scope.mode));
    else if(!reason&&lv>=1u&&lv<=4u&&scope.health<=4u&&scope.element<=4u)
        priority=1u<<((scope.element?scope.element:scope.health)*5u+lv);
    else if(meta==0xfd00u&&meta_before==meta&&scope.health==0u&&scope.defense==0u&&scope.element==0u&&
            scope_before.revision==scope.revision&&before==0u&&base>0u&&base<=32767u&&
            key==key_before&&(key>>16)==0x0eu&&own_before&&world.epoch==epoch_before&&
            world_def_actor_current(equip,actor)&&
            ((__atomic_load_n(&priority_mask,__ATOMIC_RELAXED)|__atomic_load_n(&combo_priority_mask,__ATOMIC_RELAXED))&0x1dffffffu))priority=1u<<25;
    u32 *priorities=scope.element?&combo_priority_mask:&priority_mask;
    if(priority&&!(__atomic_fetch_or(priorities,priority,__ATOMIC_RELAXED)&priority)){
        log_event("d8_defflat",key,pair,outmeta,(reason<<24)|(now&0x00ffffffu));
        log_event("d13_flat_scope",now&0x00ffffffu,(scope.health<<16)|scope.defense,scope.revision,(scope.element<<16)|reason);
        world_f1_log(key,scope.mode,scope.revision,7u,now);
        if(!scope.mode&&scope.item)log_event("d19_de_scope",key,scope.typed,scope.revision,(7u<<24)|(now&0xffffffu));
        return result;
    }
    if(__atomic_load_n(&count,__ATOMIC_RELAXED)>=96u)return result;
    u32 signature=(key*0x9e3779b9u)^pair^(outmeta*0x85ebca6bu)^ap^(reason<<24)^(now>>11)^(scope.health*0xc2b2ae35u)^scope.revision^(scope.element*0x27d4eb2du);
    if(!signature)signature=1u;
    if(__atomic_exchange_n(&last_signature,signature,__ATOMIC_RELAXED)==signature)return result;
    if(__atomic_fetch_add(&count,1u,__ATOMIC_RELAXED)<96u){
        log_event("d8_defflat",key,pair,outmeta,(reason<<24)|(now&0x00ffffffu));
        log_event("d13_flat_scope",now&0x00ffffffu,(scope.health<<16)|scope.defense,scope.revision,(scope.element<<16)|reason);
        world_f1_log(key,scope.mode,scope.revision,7u,now);
        if(!scope.mode&&scope.item)log_event("d19_de_scope",key,scope.typed,scope.revision,(7u<<24)|(now&0xffffffu));
    }
    return result;
}

/* TASK-009 E2: add only to the exact native caller's current stack
 * amount, after original. 2b784c BL 2acfb8, LR 2b7850, flags SP+16
 * and amount SP+14; caller copies to collider+48/4c/50. No saved
 * state, no equip/collider/flags/RNG writes, no other native calls. */
typedef u32 (*WorldElementOutput)(void *,void *,void *,u32,u32,u32,u32);
static WorldElementOutput world_original_element_output;
typedef struct {void *mgr;u32 key,epoch,lv,tier,type,base,active,defense,revision,mode,typed,item;} WElemCtx;
static unsigned world_element_context(void *actor,u32 selector,WElemCtx *c)
{
    void *mgr=*(void **)(main_base+0x1885b58);
    uptr m=(uptr)mgr,max=~(uptr)0;
    if(!mgr||(m&3u)||m>max-0x9c5du||selector>1u)return 0;
    void *equip=(void *)(m+0x80u);
    if(!world_def_producer_local(equip,mgr)||!world_def_actor_current(equip,actor))return 0;
    u32 key=world_def_native_key(equip);
    if((key>>16)!=0x0eu||!world_aug_binding_valid()||
       key!=world_aug_get_weapon_key()||!world_style_selected())return 0;
    WF1D scope;
    if(!world_f1_elem_scope(&scope))return 0;
    u32 lv=scope.element,tier=world_aug_get_rare();
    if(lv&&(scope.defense||scope.mode)&&(selector!=0u||!world_h5_def_local(actor,&scope,1u)))return 0;
    u32 off=selector*2u;
    c->mgr=mgr;c->key=key;c->epoch=world.epoch;c->lv=lv;c->tier=tier;
    c->type=u16(equip,0x33eu+off);c->base=u16(equip,0x342u+off);
    c->active=u16(equip,0x320u+off);c->defense=scope.defense;c->revision=scope.revision;c->mode=scope.mode;c->typed=scope.typed;c->item=scope.item;
    if(lv&&(scope.defense||scope.mode)&&(!world_f4_context_type(scope.mode,c->type,scope.typed,scope.item)||!c->base||c->base>128u||
       c->active!=c->base||u16(equip,0x340u)||u16(equip,0x344u)||u16(equip,0x322u)))return 0u;
    return *(void **)(main_base+0x1885b58)==mgr&&world_def_producer_local(equip,mgr)&&
        world_def_actor_current(equip,actor)&&world_def_native_key(equip)==key&&
        key==world_aug_get_weapon_key()&&world.epoch==c->epoch&&
        world_f1_elem_same_scope(&scope)&&(!(scope.mode||scope.item)||world_h5_def_local(actor,&scope,1u));
}
static unsigned world_element_same(const WElemCtx *a,const WElemCtx *b)
{
    return a->mgr==b->mgr&&a->key==b->key&&a->epoch==b->epoch&&a->lv==b->lv&&
        a->tier==b->tier&&a->type==b->type&&a->base==b->base&&a->active==b->active&&
        a->defense==b->defense&&a->revision==b->revision&&a->mode==b->mode&&a->typed==b->typed&&a->item==b->item;
}
static u32 world_element_type_flag(u32 type)
{
    switch(type){
    case 1:return 0x10u;case 2:return 0x20u;case 3:return 0x40u;
    case 4:return 0x80u;case 5:return 0x200u;case 6:return 2u;
    case 7:return 4u;case 8:return 1u;case 9:return 0x20000u;
    default:return 0u;
    }
}
static u32 world_element_output(void *actor,void *flag_out,void *amount_out,
                                u32 selector,u32 a4,u32 a5,u32 a6)
{
    uptr lr=(uptr)__builtin_return_address(0);
    uptr fp=(uptr)flag_out,ap=(uptr)amount_out,max=~(uptr)0;
    unsigned exact=lr==main_base+0x2b7850u&&selector<=1u&&!a4&&!a5&&!a6&&
        fp&&ap&&!(fp&7u)&&!(ap&1u)&&fp<=max-7u&&ap<=max-2u&&fp==ap+2u;
    if(!exact)return world_original_element_output(actor,flag_out,amount_out,selector,a4,a5,a6);
    /* Every successful context call assigns all fields; a failed pre-call
     * snapshot is never consumed. Avoid unnecessary zeroing on hot paths. */
    WElemCtx before,after,again;
    unsigned pre=world_element_context(actor,selector,&before);
    u32 result=world_original_element_output(actor,flag_out,amount_out,selector,a4,a5,a6);
    if(!world_element_context(actor,selector,&after))return result;
    u32 low=word(flag_out,0),high=word(flag_out,4),raw=u16(amount_out,0),out=raw;
    unsigned reason=0u;
    u32 expected=world_element_type_flag(after.type);
    /* Only selector0 has been observed live. Preserve native skip/RNG for
     * status and untyped weapons, and native producer cap128. */
    if(!after.lv)reason=1u;
    else if(!pre||!world_element_same(&before,&after))reason=2u;
    else if(selector!=0u||high||!expected)reason=3u;
    else if(!low&&!raw)reason=4u;
    else if(low!=expected||!raw||raw>128u||raw!=after.active||after.base!=after.active)reason=5u;
    else if(!world_element_context(actor,selector,&again)||!world_element_same(&after,&again)||
            word(flag_out,0)!=low||word(flag_out,4)!=high||u16(amount_out,0)!=raw)reason=2u;
    else{
        u32 target=raw+3u*after.lv; /* exact existing AUG_ELEM_TRUE table */
        if(target>128u){target=128u;reason=7u;}
        if(target!=raw){
            *(volatile uint16_t *)amount_out=(uint16_t)target;
            out=*(const volatile uint16_t *)amount_out;
            if(out!=target)reason=6u; /* no retry */
        }
    }
    /* F0 native key; F1 raw/output; F2 exact flag low;
     * F3 reason high8, bit23 selector, bit22 high nonzero, bits16..19
     * level, bits8..15 type, low8 active. For invalid >255, low8 is only
     * a diagnostic truncation, not a valid write candidate.
     * Reasons: 0 applied exact,1 Lv0,2 context changed,3 unsupported
     * type/selector/high flag,4 native no-effect,5 amount/flag mismatch,
     * 6 readback conflict,7 native cap saturation. */
    static u32 count,last_signature,call_ordinal,priority_mask,combo_priority_mask;
    u32 pair=(raw<<16)|out,meta=(reason<<24)|(selector<<23)|((high!=0u)<<22)|
        ((after.lv&15u)<<16)|((after.type&255u)<<8)|(after.active&255u);
    u32 now=__atomic_add_fetch(&call_ordinal,1u,__ATOMIC_RELAXED);
    u32 priority=0u;
    if((reason==0u||reason==7u)&&out>raw)priority=after.mode?1u<<(after.mode&0x80000000u?27u:26u):1u<<(after.defense?after.defense*5u+after.lv:after.lv);
    else if(reason==1u&&pre&&world_element_same(&before,&after)&&
            ((__atomic_load_n(&priority_mask,__ATOMIC_RELAXED)&0x0c00001eu)||__atomic_load_n(&combo_priority_mask,__ATOMIC_RELAXED)))priority=0x20u;
    u32 *priorities=after.defense&&after.lv?&combo_priority_mask:&priority_mask;
    if(priority&&!(__atomic_fetch_or(priorities,priority,__ATOMIC_RELAXED)&priority)){
        log_event("d9_elemapply",after.key,pair,low,meta);
        log_event("d14_elem_scope",after.key,(after.defense<<16)|after.lv,after.revision,reason);
        world_f1_log(after.key,after.mode,after.revision,8u,now);
        if(!after.mode&&after.item)log_event("d19_de_scope",after.key,after.typed,after.revision,(8u<<24)|(now&0xffffffu));
        return result;
    }
    if(__atomic_load_n(&count,__ATOMIC_RELAXED)>=96u)return result;
    u32 signature=(after.key*0x9e3779b9u)^pair^(meta*0x85ebca6bu)^low^(high*0xc2b2ae35u)^(now>>8)^(after.defense*0x27d4eb2du)^after.revision;
    if(!signature)signature=1u;
    if(__atomic_exchange_n(&last_signature,signature,__ATOMIC_RELAXED)==signature)return result;
    if(__atomic_fetch_add(&count,1u,__ATOMIC_RELAXED)<96u){
        log_event("d9_elemapply",after.key,pair,low,meta);
        log_event("d14_elem_scope",after.key,(after.defense<<16)|after.lv,after.revision,reason);
        world_f1_log(after.key,after.mode,after.revision,8u,now);
        if(!after.mode&&after.item)log_event("d19_de_scope",after.key,after.typed,after.revision,(8u<<24)|(now&0xffffffu));
    }
    return result;
}

/* TASK-009 E3: synchronize the nominal primary element on TWO proven
 * text-rendering callers only. Native e173c(index19) -> r7 -> UI formatting
 * at 60067c/600690 or 62f1d8/62f1ec. All other callers, including battle
 * indices 2/3 and secondary index20, forward unchanged. E2 remains the
 * only combat add; this hook never writes equipment, flags, or caches. */
typedef int (*WorldElementDisplay)(void *,u32);
static WorldElementDisplay world_original_element_display;
static unsigned world_element_ui_context(void *equip,void *actor,WElemCtx *c)
{
    void *mgr=*(void **)(main_base+0x1885b58);
    return actor&&world_def_producer_local(equip,mgr)&&
        world_element_context(actor,0u,c)&&c->mgr==mgr;
}
/* AFF-C2: observe the existing signed native getter only at the shared
 * combat precursor 2ad1c0 BLX VT+15c -> 27c708 tail-B e173c.
 * This LR is shared by native callers; no hit/branch attribution.
 * Keep E3 UI handling and all original getter values unchanged. */
typedef struct {void *actor,*mgr;u32 key,epoch,slot,binding,revision,rare,kind;int gate;u32 typed,item;} WAffC2;
static unsigned world_aff_c2_zero(void)
{
    return !world_aug_get_level(AUG_ATTACK)&&!world_aug_get_level(AUG_AFFINITY)&&
        !world_aug_get_level(AUG_DEFENSE)&&!world_aug_get_level(AUG_HEALTH)&&
        !world_aug_get_level(AUG_ELEMENT)&&!world_aug_is_active();
}
/* AFF-C4 isolated config snapshot; native setter argument only.
 * The revision is the existing atomic invalidation token, not a lock.
 * Validate the complete configuration before/after native identity and
 * once immediately before adaptation. Never change configuration here. */
/* AA1 only the validated Attack + Affinity pair. Keep all isolated
 * scopes and other combinations unchanged. Revision is not a lock. */
typedef struct {u32 attack,affinity,tier,total,attack_bonus,affinity_bonus,revision;} WAA1Pair;
static unsigned world_aa1_ready(void)
{
    return __atomic_load_n(&world_a4_ready,__ATOMIC_ACQUIRE)&&
        __atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)&&
        __atomic_load_n(&world_aff_c5_ready,__ATOMIC_ACQUIRE)&&
        __atomic_load_n(&world_aff_c5_base_ready,__ATOMIC_ACQUIRE);
}
/* AA1R: bounded reject-only diagnostic; no eligibility relaxation.
 * All config values below are sampled after the exact indicated reject.
 * No native pointer dereference in this logger. */
static void world_aa1_diag(u32 reason,u32 detail0,u32 detail1)
{
    u32 a=world_aug_get_level(AUG_ATTACK),f=world_aug_get_level(AUG_AFFINITY);
    if(!a||!f||reason==0u||reason>=24u)return;
    u32 key=world_aug_get_weapon_key(),rev=world_h2_config_revision(),
        wd=world_aug_get_last_wd_status(),actor=(u32)(uptr)world.actor,epoch=world.epoch;
    u32 ready=(__atomic_load_n(&world_a4_ready,__ATOMIC_ACQUIRE)?1u:0u)|
        (__atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)?2u:0u)|
        (__atomic_load_n(&world_aff_c5_ready,__ATOMIC_ACQUIRE)?4u:0u)|
        (__atomic_load_n(&world_aff_c5_base_ready,__ATOMIC_ACQUIRE)?8u:0u);
    u32 id=world_aug_identity_valid(),binding=world_aug_binding_valid(),active=world_aug_is_active();
    u32 live=wd==13u&&actor&&id&&binding?1u:0u;
    u32 levels=(a&15u)|((f&15u)<<4)|((world_aug_get_level(AUG_DEFENSE)&15u)<<8)|
        ((world_aug_get_level(AUG_HEALTH)&15u)<<12)|((world_aug_get_level(AUG_ELEMENT)&15u)<<16)|
        ((active!=0u)<<20)|((binding!=0u)<<21)|((id!=0u)<<22)|(ready<<24);
    u32 tier=world_aug_get_rare(),rare=world_aug_get_raw_mrare(),used=world_aug_used_slots(),
        ca=world_aug_slot_cost(AUG_ATTACK,a),cf=world_aug_slot_cost(AUG_AFFINITY,f),
        cap=world_aug_max_slots(tier);
    int gu=world_aug_get_gu_rare(),mapped=world_aug_map_mrare_to_tier(rare),
        ba=a<=4u?world_aug_bonus_attack():-32768,bf=f<=4u?world_aug_bonus_affinity():-32768;
    u32 costs=(ca<<24)|((cf&255u)<<16)|((used&255u)<<8)|(cap&255u),
        rarity=(tier<<24)|((rare&255u)<<16)|(((u32)gu&255u)<<8)|((u32)mapped&255u),
        bonuses=((u32)(uint16_t)ba<<16)|(uint16_t)bf;
    static u32 first[2],last[2][24],count[2],serial;
    u32 sig=(key*0x9e3779b9u)^(rev*0x85ebca6bu)^actor^(epoch*0xc2b2ae35u)^
        (wd<<16)^levels^costs^rarity^bonuses^detail0^(detail1*0x27d4eb2du);
    if(!sig)sig=1u;
    u32 bit=1u<<reason;
    if(__atomic_fetch_or(&first[live],bit,__ATOMIC_RELAXED)&bit){
        if(__atomic_load_n(&count[live],__ATOMIC_RELAXED)>=16u||
           __atomic_exchange_n(&last[live][reason],sig,__ATOMIC_RELAXED)==sig||
           __atomic_fetch_add(&count[live],1u,__ATOMIC_RELAXED)>=16u)return;
    }else __atomic_store_n(&last[live][reason],sig,__ATOMIC_RELAXED);
    u32 idn=__atomic_add_fetch(&serial,1u,__ATOMIC_RELAXED);
    log_event("d15_aa_diag_cfg",idn,key,levels,rev);
    log_event("d15_aa_diag_values",idn,costs,rarity,bonuses);
    log_event("d15_aa_diag_native",idn,(reason<<24)|((wd&255u)<<16)|(epoch&0xffffu),detail0,detail1);
    log_event("d15_aa_diag_actor",idn,actor,live,0u);
}
static unsigned world_aa1_pair(WAA1Pair *out)
{
    u32 rev=world_h2_config_revision(),a=world_aug_get_level(AUG_ATTACK),
        f=world_aug_get_level(AUG_AFFINITY);
    if(!a||a>4u||!f||f>4u||world_aug_get_level(AUG_DEFENSE)||
       world_aug_get_level(AUG_HEALTH)||world_aug_get_level(AUG_ELEMENT)){
        world_aa1_diag(1u,a,f);return 0u;
    }
    if(!world_aug_is_active()||!world_aug_binding_valid()||!world_aug_identity_valid()){
        world_aa1_diag(2u,a,f);return 0u;
    }
    if(!world_aa1_ready()){world_aa1_diag(3u,a,f);return 0u;}
    u32 tier=world_aug_get_rare(),rare=world_aug_get_raw_mrare(),key=world_aug_get_weapon_key();
    int gu=world_aug_get_gu_rare();
    if(tier>2u||world_aug_map_mrare_to_tier(rare)!=(int)tier||
       gu<8||gu>10||world_aug_raw_mrare_to_gu_rare(rare)!=gu||(key>>16)!=0xeu){
        world_aa1_diag(4u,key,rare);return 0u;
    }
    u32 ca=world_aug_slot_cost(AUG_ATTACK,a),cf=world_aug_slot_cost(AUG_AFFINITY,f);
    int ba=world_aug_bonus_attack(),bf=world_aug_bonus_affinity();
    if(ca!=2u*a+1u||cf!=2u*f||ca+cf>world_aug_max_slots(tier)||
       world_aug_used_slots()!=ca+cf){world_aa1_diag(5u,ca,cf);return 0u;}
    if(ba!=(int)(5u*a)||bf!=(int)(5u+5u*f)){world_aa1_diag(6u,(u32)ba,(u32)bf);return 0u;}
    if(world_aug_get_level(AUG_ATTACK)!=a||world_aug_get_level(AUG_AFFINITY)!=f||
       world_aug_get_level(AUG_DEFENSE)||world_aug_get_level(AUG_HEALTH)||world_aug_get_level(AUG_ELEMENT)||
       world_aug_get_rare()!=tier||world_aug_get_raw_mrare()!=rare||world_aug_get_gu_rare()!=gu||
       world_aug_get_weapon_key()!=key||!world_aug_identity_valid()||!world_aug_binding_valid()||
       !world_aug_is_active()||!world_aa1_ready()||world_h2_config_revision()!=rev){
        world_aa1_diag(7u,rev,key);return 0u;
    }
    *out=(WAA1Pair){a,f,tier,ca+cf,(u32)ba,(u32)bf,rev};return 1u;
}
/* Only an existing accepted bounded diagnostic row may add this pair
 * attribution. Route high16 (0 raw,1 scale,2 setter,3 base UI,4 nominal UI,
 * 5 outcome), native serial low16 where available. Not a cross-call token. */
static void world_aa1_log(u32 key,u32 a,u32 f,u32 rev,u32 route,u32 serial)
{
    if(a&&f)log_event("d15_aa_scope",key,(a<<16)|f,rev,(route<<16)|(serial&0xffffu));
}
typedef struct {u32 level,tier,bonus,cost,revision,peer,mode;} WAffC4;
static unsigned world_aff_c4_scope(WAffC4 *out)
{
    u32 rev=world_h2_config_revision(),lv=world_aug_get_level(AUG_AFFINITY);
    WF1Scope full;
    if(lv&&world_f1_scope(&full)&&full.revision==rev&&lv==world_f1_level(full.mode,AUG_AFFINITY)){
        *out=(WAffC4){lv,(full.mode&0x80000000u?(u32)world_aug_map_mrare_to_tier((full.mode>>20)&15u):0u),5u+5u*lv,(full.mode&0x80000000u?(full.mode>>24)&15u:full.mode==1u?10u:9u),rev,0u,full.mode};return 1u;
    }
    if(lv&&world_aug_get_level(AUG_ATTACK)){
        WAA1Pair pair;
        if(!world_aa1_pair(&pair))return 0u;
        if(pair.affinity!=lv||pair.revision!=rev){world_aa1_diag(8u,lv,rev);return 0u;}
        *out=(WAffC4){lv,pair.tier,pair.affinity_bonus,pair.total,rev,pair.attack,0u};return 1u;
    }
    if(!lv){
        if(!world_aff_c2_zero()||world_h2_config_revision()!=rev)return 0u;
        *out=(WAffC4){0u,0u,0u,0u,rev,0u,0u};return 1u;
    }
    if(lv>4u||!world_aug_binding_valid()||!world_aug_identity_valid()||
       !world_aug_is_active()||world_aug_get_level(AUG_ATTACK)||
       world_aug_get_level(AUG_DEFENSE)||world_aug_get_level(AUG_HEALTH)||
       world_aug_get_level(AUG_ELEMENT))return 0u;
    u32 tier=world_aug_get_rare(),raw=world_aug_get_raw_mrare();
    int rare=world_aug_get_gu_rare();
    int mapped=world_aug_map_mrare_to_tier(raw);
    if(tier>2u||mapped<0||(u32)mapped!=tier||rare<8||rare>10)return 0u;
    u32 cost=world_aug_slot_cost(AUG_AFFINITY,lv);
    if(cost!=2u*lv||cost>world_aug_max_slots(tier)||world_aug_used_slots()!=cost)return 0u;
    /* Read the existing project table (Lv1..4 +10/15/20/25). */
    int bonus=world_aug_bonus_affinity();
    if(bonus!=(int)(5u+5u*lv)||world_aug_get_level(AUG_AFFINITY)!=lv||
       world_aug_get_rare()!=tier||world_aug_get_raw_mrare()!=raw||
       world_aug_get_gu_rare()!=rare||!world_aug_binding_valid()||
       !world_aug_identity_valid()||!world_aug_is_active()||
       world_aug_get_level(AUG_ATTACK)||world_aug_get_level(AUG_DEFENSE)||
       world_aug_get_level(AUG_HEALTH)||world_aug_get_level(AUG_ELEMENT)||
       world_aug_used_slots()!=cost||world_h2_config_revision()!=rev)return 0u;
    *out=(WAffC4){lv,tier,(u32)bonus,cost,rev,0u,0u};return 1u;
}
static unsigned world_aff_c4_same_scope(const WAffC4 *a,const WAffC4 *b)
{
    return a->level==b->level&&a->tier==b->tier&&a->bonus==b->bonus&&
        a->cost==b->cost&&a->revision==b->revision&&a->peer==b->peer&&a->mode==b->mode;
}
static unsigned world_aff_c4_scope_stable(const WAffC4 *expected)
{
    WAffC4 now;
    return world_aff_c4_scope(&now)&&world_aff_c4_same_scope(expected,&now);
}
static unsigned world_aff_c4_consumer_level(void)
{
    if(!world_aug_get_level(AUG_AFFINITY))return 0u;
    WAffC4 scope;
    return world_aff_c4_scope(&scope)?scope.level:0u;
}
static unsigned world_aff_config_ok(const WAffC4 *scope)
{
    return scope?world_aff_c4_scope_stable(scope):world_aff_c2_zero();
}
/* A4 context has no dependency on Affinity native context: both use
 * AA1 config; only this pair additionally shares its primary LS guard. */
static unsigned world_aa1_aff_local(void *equip,void *mgr,void *actor,u32 key,const WAffC4 *scope)
{
    if(!scope||!scope->peer)return 1u;
    WA4Ctx a;
    if(!world_a4_context(equip,&a))return 0u;
    unsigned ok=a.actor==actor&&a.mgr==mgr&&a.key==key&&
        a.scope.level==scope->peer&&a.scope.peer==scope->level&&a.scope.tier==scope->tier&&
        a.scope.cost==scope->cost&&a.scope.revision==scope->revision;
    if(!ok)world_aa1_diag(20u,(a.scope.level<<16)|a.scope.peer,(scope->peer<<16)|scope->level);
    return ok;
}
static unsigned world_aff_context(void *equip,WAffC2 *c,const WAffC4 *scope)
{
    void *mgr=*(void **)(main_base+0x1885b58);
    void *actor=(void *)(uptr)world.actor;
    uptr a=(uptr)actor;
    u32 revision=world_h2_config_revision();
    if(!world_def_producer_local(equip,mgr)||!actor||a>~(uptr)0-0x13f3u||
       !world_def_actor_current(equip,actor)||!world_style_selected()||
       !world_aug_identity_valid()||world_aug_get_last_wd_status()!=13u||!world_aff_config_ok(scope))return 0u;
    u32 key=world_def_native_key(equip),slot=byte(actor,0x1051);
    int rare=world_aug_get_gu_rare();
    u32 raw_rare=world_aug_get_raw_mrare();
    u32 binding=world_aug_binding_valid();
    WF1Native full={0u},full_after;
    if(scope&&scope->mode&&(!world_f1_native(equip,actor,1u,&full)||full.mode!=scope->mode||
       full.key!=key||full.revision!=scope->revision))return 0u;
    /* Low-rarity weapons deliberately have valid identity but no tier
     * binding. Never treat those as augmentation-eligible. */
    if((key>>16)!=0x0eu||key!=world_aug_get_weapon_key()||slot>=4u||
       word(mgr,0x1cu+4u*slot)!=(u32)a||rare<1||rare>10||world_aug_raw_mrare_to_gu_rare(raw_rare)!=rare||
       binding!=(unsigned)(rare>=8)||!world_aa1_aff_local(equip,mgr,actor,key,scope))return 0u;
    /* Positive isolated AFF requires a valid tier and solo human registry.
     * All-zero C2 remains unchanged including low-rarity diagnostic access. */
    if(scope&&scope->level){
        if(!binding)return 0u;
        for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i))return 0u;
    }
    /* Native local VT+1fc -> 26893c reads signed actor+13f0; native
     * 2b7c28 reads record+4d4, where record==equip-4. These are
     * gate inputs, not proof that this shared getter reached the setter. */
    int gate=(int32_t)word(actor,0x13f0);
    u32 kind=byte(equip,0x4d0),epoch=world.epoch;
    if(*(void **)(main_base+0x1885b58)!=mgr||
       !world_def_producer_local(equip,mgr)||!world_def_actor_current(equip,actor)||
       world_def_native_key(equip)!=key||world_aug_get_weapon_key()!=key||
       !world_aug_identity_valid()||world_aug_binding_valid()!=binding||
       world_aug_get_gu_rare()!=rare||world_aug_get_raw_mrare()!=raw_rare||
       world_aug_get_last_wd_status()!=13u||world.epoch!=epoch||
       byte(actor,0x1051)!=slot||word(mgr,0x1cu+4u*slot)!=(u32)a||
       !world_style_selected()||!world_aff_config_ok(scope)||
       !world_aa1_aff_local(equip,mgr,actor,key,scope)||
       world_h2_config_revision()!=revision)return 0u;
    if(scope&&scope->level)
        for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i))return 0u;
    if(scope&&scope->mode&&(!world_f1_native(equip,actor,1u,&full_after)||full_after.mode!=full.mode||
       full_after.key!=full.key||full_after.revision!=full.revision||full_after.typed!=full.typed||
       full_after.item!=full.item))return 0u;
    *c=(WAffC2){actor,mgr,key,epoch,slot,binding,revision,(u32)rare,kind,gate,full.typed,full.item};
    return 1u;
}
static unsigned world_aff_c2_context(void *equip,WAffC2 *c)
{
    return world_aff_context(equip,c,0);
}
static unsigned world_aff_c2_same(const WAffC2 *a,const WAffC2 *b)
{
    return a->actor==b->actor&&a->mgr==b->mgr&&a->key==b->key&&a->epoch==b->epoch&&
        a->slot==b->slot&&a->binding==b->binding&&a->revision==b->revision&&
        a->rare==b->rare&&a->kind==b->kind&&a->gate==b->gate&&a->typed==b->typed&&a->item==b->item;
}
static unsigned world_aff_c2_budget(u32 key,u32 index)
{
    /* 16 permanent key/index buckets, each max4 lines. One bounded CAS
     * attempt per matching/empty bucket; contention drops observation.
     * No locks, no eviction, no retry or shared non-atomic count. */
    static u32 buckets[16];
    u32 tag=(key<<4)|(index==5u?8u:0u);
    for(unsigned i=0;i<16u;++i){
        u32 old=__atomic_load_n(&buckets[i],__ATOMIC_RELAXED);
        if(old&&(old&~7u)!=tag)continue;
        if((old&7u)>=4u)return 0u;
        u32 next=tag|((old&7u)+1u);
        return __atomic_compare_exchange_n(&buckets[i],&old,next,1,
            __ATOMIC_RELAXED,__ATOMIC_RELAXED);
    }
    return 0u;
}
static int world_aff_c2_get(void *equip,u32 index)
{
    WAffC2 before,after;
    unsigned pre=world_aff_c2_context(equip,&before);
    int raw=world_original_element_display(equip,index);
    if(pre&&world_aff_c2_context(equip,&after)&&world_aff_c2_same(&before,&after)&&
       world_aff_c2_budget(after.key,index)){
        /* F0 native key, F1 signed getter result, F2 signed gate scalar,
         * F3 index[7:0], slot[9:8], record kind[23:16], binding[24].
         * A gate>0 or kind==10 would satisfy 2b7c20/30 if reached. */
        /* A3: same exact shared precursor and accepted all-zero C2 bucket.
         * Local state0 equip==mgr+80, record==equip-4 and exact owner have
         * already been checked, including native/current key. Observe the
         * active cache, not this getter's affinity return or per-hit damage.
         * One additional row inside existing 16x4 quota, no new state. */
        __asm__ volatile("" ::: "memory");
        WA3Raw attack=world_a3_raw((void *)((uptr)equip-4u));
        __asm__ volatile("" : "+r"(attack.base_nominal),"+r"(attack.active_secondary) :: "memory");
        WAffC2 again;
        unsigned attack_ok=world_aff_c2_context(equip,&again)&&world_aff_c2_same(&after,&again);
        log_event("c2_affget",after.key,(u32)raw,(u32)after.gate,
            index|(after.slot<<8)|(after.kind<<16)|(after.binding<<24));
        if(attack_ok)log_event("d7_atkcombat",after.key,index,attack.base_nominal,attack.active_secondary);
    }
    return raw;
}
/* AFF-C4 isolated affinity native setter argument adaptation.
 * Native 2b74f8 passes actor and current collider to 2b76cc;
 * r7/r6 retained to 2b7c54 BL16915c. No direct game memory writes. */
typedef void *(*WorldAffC3Setter)(void *,int,u32);
static WorldAffC3Setter world_original_aff_c3_setter;
typedef struct {WAffC2 owner;u32 serial,flags,move;WAffC4 scope;} WAffC3;
static unsigned world_aff_c3_context(void *attack,WAffC3 *c)
{
    uptr actor=(uptr)world.actor,max=~(uptr)0;
    if(!actor||(actor&3u)||actor>max-0x30b3u||
       (uptr)attack!=actor+0x3020u)return 0u;
    void *mgr=*(void **)(main_base+0x1885b58);
    uptr m=(uptr)mgr;
    if(!mgr||(m&3u)||m>max-0x9c5du)return 0u;
    WAffC2 before,after;
    WAffC4 scope;
    if(!world_aff_c4_scope(&scope))return 0u;
    void *equip=(void *)(m+0x80u);
    if(!world_aff_context(equip,&before,&scope)||(uptr)before.actor!=actor||
       before.mgr!=mgr)return 0u;
    /* 168960 initializes +0c/+70 owners, +34 native serial and +6d
     * route; 2b738c/388 re-establish actor and zero direct slot. */
    if(word(attack,0x0c)!=(u32)actor||word(attack,0x70)!=(u32)actor||
       byte(attack,0x6e)||byte(attack,0x6d)!=1u||byte(attack,0x3a)==0x42u)return 0u;
    u32 move=world.move;
    if(move==W_DOWN||move==W_LAND||move==W_BIG)return 0u;
    u32 serial=u16(attack,0x34),flags=word(attack,0x30);
    if(!world_aff_context(equip,&after,&scope)||!world_aff_c2_same(&before,&after)||
       word(attack,0x0c)!=(u32)actor||word(attack,0x70)!=(u32)actor||
       byte(attack,0x6e)||byte(attack,0x6d)!=1u||byte(attack,0x3a)==0x42u||
       world.move!=move||u16(attack,0x34)!=serial||word(attack,0x30)!=flags||
       !world_aff_c4_scope_stable(&scope))return 0u;
    *c=(WAffC3){after,serial,flags,move,scope};
    return 1u;
}
static unsigned world_aff_c3_consumer_meta(void *attack,u32 key)
{
    /* No new consumer row/state. Only a verified local direct instance
     * contributes bit10, affinity LV bits11..13, and native serial high16. */
    WAffC3 c;
    if(__atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)&&
       world_aff_c3_context(attack,&c)&&c.owner.key==key&&(c.flags&0x20000u))
        return (c.serial<<16)|0x400u|(c.scope.level<<11);
    return 0u;
}
static unsigned world_aff_c3_budget(u32 key,u32 level,u32 peer)
{
    static u32 buckets[16];
    u32 tag=(key<<9)|(peer<<6)|(level<<3);
    for(unsigned i=0;i<16u;++i){
        u32 old=__atomic_load_n(&buckets[i],__ATOMIC_RELAXED);
        if(old&&(old&~7u)!=tag)continue;
        if((old&7u)>=4u)return 0u;
        u32 next=tag|((old&7u)+1u);
        return __atomic_compare_exchange_n(&buckets[i],&old,next,1,
            __ATOMIC_RELAXED,__ATOMIC_RELAXED);
    }
    return 0u;
}
static void *world_aff_c3_setter(void *attack,int affinity,u32 roll)
{
    uptr lr=(uptr)__builtin_return_address(0);
    if(lr!=main_base+0x2b7c58u||!__atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE))
        return world_original_aff_c3_setter(attack,affinity,roll);
    WAffC3 before,after;
    unsigned pre=world_aff_c3_context(attack,&before)&&!(before.flags&0x20000u);
    uptr aa_actor=(uptr)world.actor;
    if(!pre&&aa_actor&&aa_actor<=~(uptr)0-0x3020u&&(uptr)attack==aa_actor+0x3020u)
        world_aa1_diag(21u,0x2b7c58u,(u32)affinity);
    int applied=affinity;
    unsigned adapted=0u,capped=0u;
    /* Preserve anomalous/situational native values outside [-100,100]
     * and any non-native-width roll. Never reduce existing native affinity. */
    WAffC3 confirm;
    if(pre&&before.scope.level&&affinity>=-100&&affinity<=100&&roll<=65535u&&
       world_aff_c3_context(attack,&confirm)&&world_aff_c2_same(&before.owner,&confirm.owner)&&
       world_aff_c4_same_scope(&before.scope,&confirm.scope)&&
       before.serial==confirm.serial&&before.flags==confirm.flags&&before.move==confirm.move&&
       world_aff_c4_scope_stable(&before.scope)){
        applied=affinity+(int)before.scope.bonus;
        if(applied>100){applied=100;capped=1u;}
        adapted=1u;
    }
    void *original=world_original_aff_c3_setter(attack,applied,roll);
    if(pre&&original==attack&&world_aff_c3_context(attack,&after)&&
       world_aff_c2_same(&before.owner,&after.owner)&&before.serial==after.serial&&
       before.move==after.move&&world_aff_c4_same_scope(&before.scope,&after.scope)&&
       after.flags==(before.flags|0x20000u)){
        /* Only read fields after native setter and the exact bit17 transition. */
        int out=(int)(int16_t)u16(attack,0x90);
        u32 native_roll=u16(attack,0x92);
        if(out==(int)(int16_t)applied&&native_roll==(u32)(uint16_t)roll&&
           u16(attack,0x34)==after.serial&&word(attack,0x30)==after.flags&&
           world_aff_c3_budget(after.owner.key,after.scope.level,world_f1_tag(after.scope.mode,after.scope.peer))){
            /* F0 key, F1 signed native arg/readback, F2 roll low16,
             * F3 serial low16, bit16 verified clear->set, bit17 verified
             * affinity readback, bit18 verified roll readback, slot bits20..21. */
            u32 meta=after.serial|0x70000u|(after.owner.slot<<20);
            if(after.scope.level){
                /* F1 signed native input high16, exact adjusted readback low16;
                 * F3 bit19 cap100, bits22..24 LV; untouched native roll. */
                u32 pair=((u32)(uint16_t)affinity<<16)|(uint16_t)out;
                log_event(adapted?"c4_affset":"c4_affpass",after.owner.key,pair,native_roll,
                    meta|(capped<<19)|(after.scope.level<<22));
            }else log_event("c3_affset",after.owner.key,(u32)out,native_roll,meta);
            world_aa1_log(after.owner.key,after.scope.peer,after.scope.level,after.scope.revision,2u,after.serial);
            world_f1_log(after.owner.key,after.scope.mode,after.scope.revision,2u,after.serial);
        }
    }
    return original;
}
static void world_aff_c3_optional_install(void)
{
    /* Independent optional entry. Preflight all 6 native words and exact
     * direct call + first continuation; never overwrite foreign detours. */
    static const u32 native[6]={0xe5903030u,0xe3833802u,0xe5803030u,
        0xe1c019b0u,0xe1c029b2u,0xe12fff1eu};
    const volatile u32 *entry=(const volatile u32 *)(main_base+0x16915cu);
    const volatile u32 *caller=(const volatile u32 *)(main_base+0x2b7c54u);
    if(caller[0]!=0xebfac540u||caller[1]!=0xe3140b01u){
        log_event("c3_affhook_skip",0x2b7c54u,caller[0],caller[1],1u);return;
    }
    for(unsigned i=0;i<6u;++i)if(entry[i]!=native[i]){
        log_event("c3_affhook_skip",0x16915cu,i,entry[i],2u);return;
    }
    forge_hook_create((void *)entry,(void *)world_aff_c3_setter,(void **)&world_original_aff_c3_setter);
    if(!world_original_aff_c3_setter||entry[0]!=0xe51ff004u||
       entry[1]!=(u32)(uptr)world_aff_c3_setter||
       !world_h2_trampoline_matches((uptr)world_original_aff_c3_setter,native[0],native[1],(u32)(main_base+0x16915cu))){
        log_event("c3_affhook_skip",0x16915cu,entry[0],entry[1],3u);return;
    }
    __atomic_store_n(&world_aff_c3_ready,1u,__ATOMIC_RELEASE);
    log_event("c3_affhook",0x16915cu,0x2b7c58u,(u32)(uptr)world_original_aff_c3_setter,16u);
    log_event("c4_affhook",0x16915cu,0x2b7c58u,16u,4u);
}
/* AFF-C5 UI: native nominal affinity index16 = equip+33c, copied
 * to combat index1 at e68b4/e68c0. Only 586008 BL getter -> LR58600c
 * feeds the displayed signed text (5861a0/5862cc). Do not change
 * compare 5860ec, native combat indices1/5, or any stat memory. */
static unsigned world_aff_c5_ui_budget(u32 key,u32 level,u32 route,u32 peer)
{
    static u32 buckets[16];
    u32 tag=(key<<10)|(peer<<7)|(route<<6)|(level<<3);
    for(unsigned i=0;i<16u;++i){
        u32 old=__atomic_load_n(&buckets[i],__ATOMIC_RELAXED);
        if(old&&(old&~7u)!=tag)continue;
        if((old&7u)>=4u)return 0u;
        u32 next=tag|((old&7u)+1u);
        return __atomic_compare_exchange_n(&buckets[i],&old,next,1,
            __ATOMIC_RELAXED,__ATOMIC_RELAXED);
    }
    return 0u;
}
static int world_aff_c5_ui(void *equip,u32 index)
{
    WAffC4 scope;
    WAffC2 before,after,again;
    unsigned pre=__atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)&&
        world_aff_c4_scope(&scope)&&world_aff_context(equip,&before,&scope)&&before.binding;
    int raw=world_original_element_display(equip,index),out=raw;
    u32 reason=2u;
    if(pre&&world_aff_context(equip,&after,&scope)&&world_aff_c2_same(&before,&after)&&
       __atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)&&
       world_aff_c4_scope_stable(&scope)){
        if(!scope.level)reason=1u;
        else if(raw<-100||raw>100)reason=3u;
        else if(world_aff_context(equip,&again,&scope)&&world_aff_c2_same(&after,&again)&&
                world_aff_c4_scope_stable(&scope)){
            int target=raw+(int)scope.bonus;
            reason=0u;
            if(target>100){target=100;reason=7u;}
            out=target;
        }
        if(reason!=2u&&world_aff_c5_ui_budget(after.key,scope.level,0u,world_f1_tag(scope.mode,scope.peer))){
            log_event("c5_affui",0x58600cu,after.key,((u32)(uint16_t)raw<<16)|(uint16_t)out,
                (reason<<24)|(scope.level<<16));
            world_aa1_log(after.key,scope.peer,scope.level,scope.revision,4u,0u);
            world_f1_log(after.key,scope.mode,scope.revision,4u,0u);
        }
    }
    if(reason==2u){
        /* One rejection observation, no pointer or speculative key. */
        static u32 rejected;
        u32 zero=0u;
        if(__atomic_compare_exchange_n(&rejected,&zero,1u,1,__ATOMIC_RELAXED,__ATOMIC_RELAXED))
            log_event("c5_affui_skip",0x58600cu,0u,(u32)raw,2u);
        world_aa1_diag(23u,0x58600cu,(u32)raw);
    }
    if(out!=raw&&(scope.peer||scope.mode)&&(!world_aff_context(equip,&again,&scope)||
       !world_aff_c2_same(&after,&again)||!world_aff_c4_scope_stable(&scope)))return raw;
    return out;
}

/* Native affinity UI fallback: 585eb4 BL db88c(item) -> LR585eb8
 * stores base affinity in SP+28; when metadata is present, 586018
 * replaces that same slot with nominal index16. Both are independent
 * values, never added together. Comparator LR586074 is untouched.
 * WD exact df814 item = record+18 = manager+94 = equip+14. */
typedef int (*WorldAffC5Base)(void *);
static WorldAffC5Base world_original_aff_c5_base;
static unsigned world_aff_c5_base_context(void *item,WAffC2 *out,const WAffC4 *scope)
{
    void *mgr=*(void **)(main_base+0x1885b58);
    uptr m=(uptr)mgr,max=~(uptr)0;
    if(!mgr||(m&3u)||m>max-0x9c5du||(uptr)item!=m+0x94u)return 0u;
    void *equip=(void *)(m+0x80u);
    if(!world_aff_context(equip,out,scope)||out->mgr!=mgr||!out->binding)return 0u;
    return world_aug_make_weapon_key(u16(item,4)&0x1fu,u16(item,6))==out->key;
}
static int world_aff_c5_base(void *item)
{
    uptr lr=(uptr)__builtin_return_address(0);
    if(lr!=main_base+0x585eb8u||!__atomic_load_n(&world_aff_c5_base_ready,__ATOMIC_ACQUIRE))
        return world_original_aff_c5_base(item);
    WAffC4 scope;
    WAffC2 before,after,again;
    unsigned pre=__atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)&&
        world_aff_c4_scope(&scope)&&world_aff_c5_base_context(item,&before,&scope);
    int raw=world_original_aff_c5_base(item),out=raw;
    u32 reason=2u;
    if(pre&&world_aff_c5_base_context(item,&after,&scope)&&world_aff_c2_same(&before,&after)&&
       __atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE)&&world_aff_c4_scope_stable(&scope)){
        if(!scope.level)reason=1u;
        else if(raw<-100||raw>100)reason=3u;
        else if(world_aff_c5_base_context(item,&again,&scope)&&world_aff_c2_same(&after,&again)&&
                world_aff_c4_scope_stable(&scope)){
            int target=raw+(int)scope.bonus;
            reason=0u;
            if(target>100){target=100;reason=7u;}
            out=target;
        }
        if(reason!=2u&&world_aff_c5_ui_budget(after.key,scope.level,1u,world_f1_tag(scope.mode,scope.peer))){
            log_event("c5_affbase",0x585eb8u,after.key,((u32)(uint16_t)raw<<16)|(uint16_t)out,
                (reason<<24)|(scope.level<<16));
            world_aa1_log(after.key,scope.peer,scope.level,scope.revision,3u,0u);
            world_f1_log(after.key,scope.mode,scope.revision,3u,0u);
        }
    }
    if(reason==2u){
        static u32 rejected;
        u32 zero=0u;
        if(__atomic_compare_exchange_n(&rejected,&zero,1u,1,__ATOMIC_RELAXED,__ATOMIC_RELAXED))
            log_event("c5_affbase_skip",0x585eb8u,0u,(u32)raw,2u);
        world_aa1_diag(23u,0x585eb8u,(u32)raw);
    }
    if(out!=raw&&(scope.peer||scope.mode)&&(!world_aff_c5_base_context(item,&again,&scope)||
       !world_aff_c2_same(&after,&again)||!world_aff_c4_scope_stable(&scope)))return raw;
    return out;
}
static void world_aff_c5_base_optional_install(void)
{
    static const u32 native[6]={0xe92d4830u,0xe1a05000u,0xe3a04000u,
        0xe1d500b4u,0xe200001fu,0xe2400007u};
    const volatile u32 *entry=(const volatile u32 *)(main_base+0xdb88cu);
    const volatile u32 *caller=(const volatile u32 *)(main_base+0x585eb4u);
    if(caller[0]!=0xebed5674u||caller[1]!=0xe58d0028u){
        log_event("c5_affbase_hook_skip",0x585eb4u,caller[0],caller[1],1u);return;
    }
    for(unsigned i=0;i<6u;++i)if(entry[i]!=native[i]){
        log_event("c5_affbase_hook_skip",0xdb88cu,i,entry[i],2u);return;
    }
    forge_hook_create((void *)entry,(void *)world_aff_c5_base,(void **)&world_original_aff_c5_base);
    if(!world_original_aff_c5_base||entry[0]!=0xe51ff004u||
       entry[1]!=(u32)(uptr)world_aff_c5_base||
       !world_h2_trampoline_matches((uptr)world_original_aff_c5_base,native[0],native[1],
            (u32)(main_base+0xdb88cu))){
        log_event("c5_affbase_hook_skip",0xdb88cu,entry[0],entry[1],3u);return;
    }
    __atomic_store_n(&world_aff_c5_base_ready,1u,__ATOMIC_RELEASE);
    log_event("c5_affbase_hook",0xdb88cu,0x585eb8u,16u,4u);
}

/* AFF-C5 actual native critical consumer, purely read-only.
 * Exact 173f04/1770b4 BL17885c: stack0 hunter, stack4 caller SP+4c
 * float multiplier initialized 1.0. Native writes collider+54 and
 * multiplier itself; original arguments and raw r0 are untouched. */
typedef u32 (*WorldAffC5Outcome)(void *,void *,void *,void *,void *,float *);
static WorldAffC5Outcome world_original_aff_c5_outcome;
static unsigned world_aff_c5_result_budget(u32 key,u32 level,u32 outcome,u32 peer)
{
    static u32 buckets[16];
    u32 tag=(key<<11)|(peer<<8)|(level<<5)|(outcome<<3);
    for(unsigned i=0;i<16u;++i){
        u32 old=__atomic_load_n(&buckets[i],__ATOMIC_RELAXED);
        if(old&&(old&~7u)!=tag)continue;
        if((old&7u)>=4u)return 0u;
        u32 next=tag|((old&7u)+1u);
        return __atomic_compare_exchange_n(&buckets[i],&old,next,1,
            __ATOMIC_RELAXED,__ATOMIC_RELAXED);
    }
    return 0u;
}
static u32 world_aff_c5_float_bits(const float *p)
{
    u32 bits;
    __builtin_memcpy(&bits,p,sizeof bits);
    return bits;
}
static u32 world_aff_c5_outcome(void *manager,void *attack,void *status,void *part,
                                void *hunter,float *multiplier)
{
    uptr lr=(uptr)__builtin_return_address(0);
    if((lr!=main_base+0x173f08u&&lr!=main_base+0x1770b8u)||
       !__atomic_load_n(&world_aff_c5_ready,__ATOMIC_ACQUIRE))
        return world_original_aff_c5_outcome(manager,attack,status,part,hunter,multiplier);
    WAffC3 before,after;
    uptr ptr=(uptr)multiplier,max=~(uptr)0;
    /* Pinned actual ARM prologue uses frame=entry SP-4; native caller
     * passes its own SP+0x4c, therefore exact frame+0x50. Checked in
     * final disassembly; mismatches only suppress observation. */
    uptr frame=(uptr)__builtin_frame_address(0);
    unsigned pre=frame&&frame<=max-0x50u&&ptr==frame+0x50u&&!(ptr&3u)&&
        ptr<=max-3u&&hunter==(void *)(uptr)world.actor&&
        world_aff_c3_context(attack,&before)&&before.owner.actor==hunter&&
        (!before.scope.level||__atomic_load_n(&world_aff_c3_ready,__ATOMIC_ACQUIRE))&&
        (before.flags&0x20000u)&&world_aff_c5_float_bits(multiplier)==0x3f800000u;
    int raw=0;
    u32 roll=0u,valid=0u;
    if(pre){
        raw=(int)(int16_t)u16(attack,0x90);
        if(raw){roll=u16(attack,0x92);valid=1u;}
    }
    u32 original=world_original_aff_c5_outcome(manager,attack,status,part,hunter,multiplier);
    if(pre&&world_aff_c3_context(attack,&after)&&world_aff_c2_same(&before.owner,&after.owner)&&
       world_aff_c4_same_scope(&before.scope,&after.scope)&&before.serial==after.serial&&
       before.flags==after.flags&&before.move==after.move&&
       (int)(int16_t)u16(attack,0x90)==raw&&(!valid||u16(attack,0x92)==roll)){
        u32 outcome=byte(attack,0x54),bits=world_aff_c5_float_bits(multiplier);
        if(outcome<=2u&&u16(attack,0x34)==after.serial&&word(attack,0x30)==after.flags&&
           world_aff_c5_result_budget(after.owner.key,after.scope.level,outcome,world_f1_tag(after.scope.mode,after.scope.peer))){
            /* Exact observed raw bits, never infer critical outcome from
             * input or roll; native may include skill/hitzone modifiers. */
            log_event("c5_affres",after.owner.key,
                after.serial|(after.scope.level<<16)|(outcome<<20)|
                ((lr==main_base+0x1770b8u)<<24)|(valid<<25),
                ((u32)(uint16_t)raw<<16)|roll,bits);
            world_aa1_log(after.owner.key,after.scope.peer,after.scope.level,after.scope.revision,5u,after.serial);
            world_f1_log(after.owner.key,after.scope.mode,after.scope.revision,5u,after.serial);
        }
    }
    return original;
}
static void world_aff_c5_optional_install(void)
{
    static const u32 native[6]={0xe92d41f0u,0xed2d8b02u,0xe1a04001u,
        0xe5d40032u,0xe3100002u,0x0a00009fu};
    const volatile u32 *entry=(const volatile u32 *)(main_base+0x17885cu);
    const volatile u32 *a=(const volatile u32 *)(main_base+0x173f04u);
    const volatile u32 *b=(const volatile u32 *)(main_base+0x1770b4u);
    if(a[0]!=0xeb001254u||a[1]!=0xeddd0a15u||
       b[0]!=0xeb0005e8u||b[1]!=0xee3c0a0au){
        log_event("c5_affres_skip",0x17885cu,a[0],b[0],1u);return;
    }
    for(unsigned i=0;i<6u;++i)if(entry[i]!=native[i]){
        log_event("c5_affres_skip",0x17885cu,i,entry[i],2u);return;
    }
    forge_hook_create((void *)entry,(void *)world_aff_c5_outcome,(void **)&world_original_aff_c5_outcome);
    if(!world_original_aff_c5_outcome||entry[0]!=0xe51ff004u||
       entry[1]!=(u32)(uptr)world_aff_c5_outcome||
       !world_h2_trampoline_matches((uptr)world_original_aff_c5_outcome,native[0],native[1],
            (u32)(main_base+0x17885cu))){
        log_event("c5_affres_skip",0x17885cu,entry[0],entry[1],3u);return;
    }
    __atomic_store_n(&world_aff_c5_ready,1u,__ATOMIC_RELEASE);
    log_event("c5_affres_hook",0x17885cu,0x173f08u,0x1770b8u,16u);
}
static int world_element_display(void *equip,u32 index)
{
    uptr lr=(uptr)__builtin_return_address(0);
    if(lr==main_base+0x2ad1c4u&&(index==1u||index==5u))
        return world_aff_c2_get(equip,index);
    if(lr==main_base+0x58600cu&&index==16u)
        return world_aff_c5_ui(equip,index);
    if(index!=19u||(lr!=main_base+0x600624u&&lr!=main_base+0x62f180u))
        return world_original_element_display(equip,index);
    void *a=(void *)(uptr)world.actor;
    WElemCtx before,after,again;
    unsigned pre=world_element_ui_context(equip,a,&before);
    int raw=world_original_element_display(equip,index),out=raw;
    u32 key=0u,lv=0u,type=0u,active=0u,defense=0u,revision=0u,mode=0u,reason=2u;
    if(pre&&world_element_ui_context(equip,a,&after)&&world_element_same(&before,&after)){
        key=after.key;lv=after.lv;type=after.type;active=after.active;defense=after.defense;revision=after.revision;mode=after.mode;
        if(!lv)reason=1u;
        else if(!world_element_type_flag(type)||raw<=0||raw>128||
                (u32)raw!=after.base||after.base!=after.active)reason=3u;
        else if(world_element_ui_context(equip,a,&again)&&world_element_same(&after,&again)){
            u32 target=(u32)raw+3u*lv;
            reason=0u;
            if(target>128u){target=128u;reason=7u;}
            out=(int)target;
        }
    }
    /* F0 exact UI LR offset, F1 validated native key or 0 on rejection,
     * F2 original/displayed signed halfwords, F3 reason/lv/type/active.
     * Reason0 display applied,1 level0,2 local/context rejected,3 native
     * type/value mismatch,7 native cap. Bounded separate UI observations. */
    static u32 count,last_signature[2],priority_mask,combo_priority_mask[2];
    u32 off=(u32)(lr-main_base),pair=((u32)(uint16_t)raw<<16)|(uint16_t)out,
        meta=(reason<<24)|((lv&255u)<<16)|((type&255u)<<8)|(active&255u);
    u32 route=off==0x600624u?0u:1u,priority=0u,group=route*5u;
    /* Preserve one first changed row for each level per UI route and one
     * reset per route; ordinary village observations cannot exhaust those. */
    if((reason==0u||reason==7u)&&out>raw&&lv>=1u&&lv<=4u)
        priority=mode?1u<<(mode&0x80000000u?27u:26u):defense?1u<<(defense*5u+lv):1u<<(group+lv-1u);
    else if(reason==1u&&key&&((__atomic_load_n(&priority_mask,__ATOMIC_RELAXED)&((15u<<group)|0x0c000000u))||__atomic_load_n(&combo_priority_mask[route],__ATOMIC_RELAXED)))
        priority=1u<<(group+4u);
    u32 *priorities=defense&&lv?&combo_priority_mask[route]:&priority_mask;
    if(priority&&!(__atomic_fetch_or(priorities,priority,__ATOMIC_RELAXED)&priority)){
        log_event("d9_elemui",off,key,pair,meta);
        if(key)log_event("d14_elem_scope",key,(defense<<16)|lv,revision,(off<<8)|reason);
        world_f1_log(key,mode,revision,9u,off);
        if(!mode&&key&&after.item)log_event("d19_de_scope",key,after.typed,revision,(9u<<24)|(off&0xffffffu));
        return (mode||(key&&after.item))&&out!=raw&&(!world_element_ui_context(equip,a,&again)||!world_element_same(&after,&again))?raw:out;
    }
    if(__atomic_load_n(&count,__ATOMIC_RELAXED)>=48u)return (mode||(key&&after.item))&&out!=raw&&(!world_element_ui_context(equip,a,&again)||!world_element_same(&after,&again))?raw:out;
    u32 signature=(off*0x9e3779b9u)^key^pair^(meta*0x85ebca6bu)^(defense*0x27d4eb2du)^revision;
    if(!signature)signature=1u;
    if(__atomic_exchange_n(&last_signature[route],signature,__ATOMIC_RELAXED)==signature)return (mode||(key&&after.item))&&out!=raw&&(!world_element_ui_context(equip,a,&again)||!world_element_same(&after,&again))?raw:out;
    if(__atomic_fetch_add(&count,1u,__ATOMIC_RELAXED)<48u){
        log_event("d9_elemui",off,key,pair,meta);
        if(key)log_event("d14_elem_scope",key,(defense<<16)|lv,revision,(off<<8)|reason);
        world_f1_log(key,mode,revision,9u,off);
        if(!mode&&key&&after.item)log_event("d19_de_scope",key,after.typed,revision,(9u<<24)|(off&0xffffffu));
    }
    return (mode||(key&&after.item))&&out!=raw&&(!world_element_ui_context(equip,a,&again)||!world_element_same(&after,&again))?raw:out;
}

/* ATTACK A4: adapt ONLY the first native raw input of e23c8.
 * e23e8 BL e0b54(index0) -> e23ec VMOV s0,r0, native skill math,
 * native nominal clamp/store e2c34 and comparison e2c40 (unmodified).
 * e6890 copies nominal to active natively. No stat memory write, forced
 * refresh, saved adjustment or secondary mutation. */
typedef int (*WorldA4RawGetter)(void *,u32);
static WorldA4RawGetter world_original_a4_raw;

static unsigned world_a4_scope(WA4Scope *out)
{
    u32 rev=world_h2_config_revision(),lv=world_aug_get_level(AUG_ATTACK);
    WF1Scope full;
    if(lv&&world_f1_scope(&full)&&full.revision==rev&&lv==world_f1_level(full.mode,AUG_ATTACK)){
        *out=(WA4Scope){lv,(full.mode&0x80000000u?(u32)world_aug_map_mrare_to_tier((full.mode>>20)&15u):0u),5u*lv,(full.mode&0x80000000u?(full.mode>>24)&15u:full.mode==1u?10u:9u),rev,0u,full.mode};return 1u;
    }
    if(lv&&world_aug_get_level(AUG_AFFINITY)){
        WAA1Pair pair;
        if(!world_aa1_pair(&pair))return 0u;
        if(pair.attack!=lv||pair.revision!=rev){world_aa1_diag(8u,lv,rev);return 0u;}
        *out=(WA4Scope){lv,pair.tier,pair.attack_bonus,pair.total,rev,pair.affinity,0u};return 1u;
    }
    if(lv>4u||world_aug_get_level(AUG_AFFINITY)||world_aug_get_level(AUG_DEFENSE)||
       world_aug_get_level(AUG_HEALTH)||world_aug_get_level(AUG_ELEMENT))return 0u;
    if(!lv){
        if(world_aug_is_active()||world_h2_config_revision()!=rev)return 0u;
        *out=(WA4Scope){0u,0u,0u,0u,rev,0u,0u};return 1u;
    }
    u32 tier=world_aug_get_rare(),cost=world_aug_slot_cost(AUG_ATTACK,lv);
    int bonus=world_aug_bonus_attack();
    if(!world_aug_identity_valid()||!world_aug_binding_valid()||!world_aug_is_active()||
       tier>2u||cost!=lv*2u+1u||cost>world_aug_max_slots(tier)||
       world_aug_used_slots()!=cost||bonus!=(int)(5u*lv)||world_h2_config_revision()!=rev)return 0u;
    *out=(WA4Scope){lv,tier,(u32)bonus,cost,rev,0u,0u};return 1u;
}
static unsigned world_a4_same_scope(const WA4Scope *a,const WA4Scope *b)
{
    return a->level==b->level&&a->tier==b->tier&&a->bonus==b->bonus&&
        a->cost==b->cost&&a->revision==b->revision&&a->peer==b->peer&&a->mode==b->mode;
}
static unsigned world_a4_context(void *equip,WA4Ctx *out)
{
    void *mgr=*(void **)(main_base+0x1885b58),*actor=(void *)(uptr)world.actor;
    WA4Scope before,after;
    if(!world_a4_scope(&before))return 0u;
    if(!world_def_producer_local(equip,mgr)){
        world_aa1_diag(9u,(u32)(uptr)equip,(u32)(uptr)mgr);return 0u;
    }
    if(!world_def_actor_current(equip,actor)){
        /* Proven state0 record only. Do not dereference an unverified actor.
         * Diagnose owner mismatch or, only after exact owner scalar and
         * bounds, the same native actor checks used by A4. */
        if(world_aug_get_level(AUG_ATTACK)&&world_aug_get_level(AUG_AFFINITY)&&
           *(void **)(main_base+0x1885b58)==mgr&&world_def_producer_local(equip,mgr)){
            u32 owner=word(equip,0x508),bits=0u;uptr ap=(uptr)actor;
            if(actor&&!(ap&3u)&&ap<=~(uptr)0-0x13d8u&&ap==(uptr)world.actor&&owner==(u32)ap){
                bits=1u;
                /* Same short-circuit prefix as world_def_actor_current:
                 * never inspect fields beyond the first failed check. */
                if(word(actor,0)==main_base+VT){
                    bits|=2u;
                    if(word(actor,0x13cc)&1u){
                        bits|=4u;
                        if(word(actor,0x13c4)==(u32)((uptr)equip-4u)){
                            bits|=8u;
                            if(world.epoch==byte(actor,AREA)){
                                bits|=16u;
                                if((int16_t)u16(actor,HP)>0)bits|=32u;
                            }
                        }
                    }
                }
            }
            world_aa1_diag(10u,owner,bits);
        }
        return 0u;
    }
    if(!world_style_selected()||!world_aug_identity_valid()||world_aug_get_last_wd_status()!=13u){
        world_aa1_diag(11u,0u,0u);return 0u;
    }
    u32 key=world_def_native_key(equip),slot=byte(actor,0x1051),epoch=world.epoch;
    u32 rare=world_aug_get_raw_mrare(),binding=world_aug_binding_valid();
    int gu=world_aug_raw_mrare_to_gu_rare(rare);
    u32 item=u16(equip,0x18),aux=u16(equip,0x1c),base=u16(equip,0x14c);
    if((key>>16)!=0x0eu||key!=world_aug_get_weapon_key()||slot>=4u||
       word(mgr,0x1cu+4u*slot)!=(u32)(uptr)actor||
       gu<1||gu>10||world_aug_get_gu_rare()!=gu||binding!=(unsigned)(gu>=8)||
       (before.level&&(!binding||world_aug_map_mrare_to_tier(rare)!=(int)before.tier))){
        world_aa1_diag(12u,key,(slot<<24)|(rare<<16)|(((u32)gu&255u)<<8)|binding);return 0u;
    }
    if(!base||base>1600u||(word(actor,0x13cc)&8u)||u16(equip,0x352)||u16(equip,0x324)){
        if(world_aug_get_level(AUG_ATTACK)&&world_aug_get_level(AUG_AFFINITY)&&
           *(void **)(main_base+0x1885b58)==mgr&&world_def_producer_local(equip,mgr)&&world_def_actor_current(equip,actor))
            world_aa1_diag(13u,(base<<16)|u16(equip,0x352),(u16(equip,0x324)<<16)|(word(actor,0x13cc)&0xffffu));
        return 0u;
    }
    WF1Native full={0u},full_after;
    if(before.mode&&(!world_f1_native(equip,actor,0u,&full)||full.mode!=before.mode||
       full.key!=key||full.revision!=before.revision))return 0u;
    /* Isolated solo-human LS; no speculative secondary or other weapon path. */
    for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i)){
        world_aa1_diag(14u,slot,i);return 0u;
    }
    if(*(void **)(main_base+0x1885b58)!=mgr||!world_def_producer_local(equip,mgr)||
       !world_def_actor_current(equip,actor)||!world_style_selected()||
       world.epoch!=epoch||byte(actor,0x1051)!=slot||
       word(mgr,0x1cu+4u*slot)!=(u32)(uptr)actor||
       world_def_native_key(equip)!=key||world_aug_get_weapon_key()!=key||
       !world_aug_identity_valid()||world_aug_get_last_wd_status()!=13u||
       world_aug_get_raw_mrare()!=rare||world_aug_binding_valid()!=binding||
       world_aug_get_gu_rare()!=gu||u16(equip,0x18)!=item||u16(equip,0x1c)!=aux||
       u16(equip,0x14c)!=base||(word(actor,0x13cc)&8u)||u16(equip,0x352)||u16(equip,0x324)){
        world_aa1_diag(15u,key,epoch);return 0u;
    }
    for(u32 i=0;i<4u;++i)if(i!=slot&&word(mgr,0x1cu+4u*i)){
        world_aa1_diag(16u,slot,i);return 0u;
    }
    if(!world_a4_scope(&after))return 0u;
    if(!world_a4_same_scope(&before,&after)){world_aa1_diag(17u,before.revision,after.revision);return 0u;}
    if(before.mode&&(!world_f1_native(equip,actor,0u,&full_after)||full_after.mode!=full.mode||
       full_after.key!=full.key||full_after.revision!=full.revision||full_after.typed!=full.typed||
       full_after.item!=full.item))return 0u;
    *out=(WA4Ctx){actor,mgr,key,epoch,slot,rare,binding,item,aux,base,after,full.typed};
    return 1u;
}
static unsigned world_a4_same(const WA4Ctx *a,const WA4Ctx *b)
{
    return a->actor==b->actor&&a->mgr==b->mgr&&a->key==b->key&&a->epoch==b->epoch&&
       a->slot==b->slot&&a->rare==b->rare&&a->binding==b->binding&&a->item==b->item&&
       a->aux==b->aux&&a->base==b->base&&a->typed==b->typed&&world_a4_same_scope(&a->scope,&b->scope);
}
/* Fixed independent per-route quota. First valid zero, each positive level
 * and first zero after any positive have priority outside the 96 ordinary
 * rows; no logging budget can affect native adaptation. */
static unsigned world_a4_budget(u32 *count,u32 *last,u32 *priority,u32 lv,u32 peer,u32 signature,unsigned valid)
{
    u32 bit=0u;
    if(valid&&lv&&peer>=5u&&peer<=7u)bit=1u<<(17u+peer);
    else if(valid&&lv<=4u&&peer<=4u){
        if(lv&&peer)bit=1u<<(6u+(lv-1u)*4u+(peer-1u));
        else if(!peer){
            bit=1u<<lv;
            if(!lv&&(__atomic_load_n(priority,__ATOMIC_RELAXED)&0x01c0001eu))bit=1u<<5;
        }
    }
    if(bit&&!(__atomic_fetch_or(priority,bit,__ATOMIC_RELAXED)&bit))return 1u;
    if(__atomic_load_n(count,__ATOMIC_RELAXED)>=96u)return 0u;
    if(!signature)signature=1u;
    if(__atomic_exchange_n(last,signature,__ATOMIC_RELAXED)==signature)return 0u;
    return __atomic_fetch_add(count,1u,__ATOMIC_RELAXED)<96u;
}
static int world_a4_raw_get(void *equip,u32 index)
{
    uptr lr=(uptr)__builtin_return_address(0);
    if(lr!=main_base+0xe23ecu||index!=0u||
       !__atomic_load_n(&world_a4_ready,__ATOMIC_ACQUIRE))
        return world_original_a4_raw(equip,index);
    WA4Ctx before,after,again;
    unsigned context=world_a4_context(equip,&before);
    u32 entry_nominal=context?u16(equip,0x33a):0u;
    unsigned pre=context&&entry_nominal==0u;
    int raw=world_original_a4_raw(equip,index),out=raw;
    if(!pre||!world_a4_context(equip,&after)||!world_a4_same(&before,&after)){
        if(context)world_aa1_diag(pre?19u:18u,before.base,entry_nominal);
        /* Bounded first rejection only on the confirmed local manager
         * record, even when actor/config is not yet initialized. No
         * arbitrary equip or actor dereference, no gameplay effect. */
        void *mgr=*(void **)(main_base+0x1885b58);
        u32 lv=world_aug_get_level(AUG_ATTACK);
        if(lv<=4u&&world_def_producer_local(equip,mgr)){
            static u32 skip_mask;
            u32 reason=!context?0u:!pre?1u:2u,bit=1u<<(lv*3u+reason);
            if(!(__atomic_fetch_or(&skip_mask,bit,__ATOMIC_RELAXED)&bit))
                log_event("d7_a4raw_skip",world_def_native_key(equip),(u32)raw,lv,reason);
            world_aa1_diag(22u,(u32)raw,pre?1u:0u);
        }
        return raw;
    }
    u32 reason=0u,lv=after.scope.level;
    if(raw<1||raw>1600||(u32)raw!=after.base||u16(equip,0x33a)!=0u)reason=2u;
    else if(!world_a4_context(equip,&again)||!world_a4_same(&after,&again)||
            u16(equip,0x33a)!=0u)reason=3u;
    else if(!lv)reason=1u;
    else{
        out=raw+(int)after.scope.bonus;
        if(out>1600){out=1600;reason=4u;}
    }
    /* F0 key, F1 original/returned signed raw, F2 exact revision,
     * F3 level high8 | reason low8. 0 changed,1 zero,2 raw mismatch,
     * 3 final context mismatch,4 cap. Native compare caller untouched. */
    static u32 count,last,priority;
    u32 pair=((u32)(uint16_t)raw<<16)|(uint16_t)out,meta=(lv<<24)|reason;
    u32 sig=(after.key*0x9e3779b9u)^pair^(after.scope.revision*0x85ebca6bu)^meta;
    u32 tag=world_f1_tag(after.scope.mode,after.scope.peer);
    sig^=tag*0x27d4eb2du;
    if(world_a4_budget(&count,&last,&priority,lv,tag,sig,reason==0u||reason==1u||reason==4u)){
        log_event("d7_a4raw",after.key,pair,after.scope.revision,meta);
        world_aa1_log(after.key,lv,after.scope.peer,after.scope.revision,0u,0u);
        world_f1_log(after.key,after.scope.mode,after.scope.revision,0u,0u);
    }
    /* Return-value adaptation happens AFTER logging. Recheck positively
     * adapted caller context immediately before returning the scalar;
     * a canceled candidate leaves native input exactly unchanged. */
    if(out!=raw&&(!world_a4_context(equip,&again)||!world_a4_same(&after,&again)||
                 u16(equip,0x33a)!=0u)){
        static u32 cancel_mask;
        u32 bit=1u<<lv;
        if(!(__atomic_fetch_or(&cancel_mask,bit,__ATOMIC_RELAXED)&bit))
            log_event("d7_a4raw_cancel",after.key,pair,after.scope.revision,lv);
        return raw;
    }
    return out;
}
/* Actual native physical consumer observation, not a damage adjustment.
 * 169548 selector0/flag20, actor+13cc bit2 and collider+32 bit4 select
 * secondary only together; primary branch 169634/638 reads signed
 * record+320 then 169648 divides by 100. No change to gauge modifiers. */
static unsigned world_a4_scale_context(void *collider,WA4Scale *out)
{
    uptr actor=(uptr)world.actor,max=~(uptr)0;
    if(!actor||(actor&3u)||actor>max-0x30b3u||(uptr)collider!=actor+0x3020u)return 0u;
    void *mgr=*(void **)(main_base+0x1885b58);
    uptr m=(uptr)mgr;
    if(!mgr||(m&3u)||m>max-0x9c5du)return 0u;
    void *equip=(void *)(m+0x80u);
    WA4Ctx owner,again;
    if(!world_a4_context(equip,&owner)||(uptr)owner.actor!=actor||owner.mgr!=mgr)return 0u;
    WF1Native full={0u},full_after;
    if(owner.scope.mode&&(!world_f1_native(equip,(void *)actor,1u,&full)||full.mode!=owner.scope.mode||
       full.key!=owner.key||full.revision!=owner.scope.revision||full.typed!=owner.typed))return 0u;
    u32 flags=word(collider,0x30),serial=u16(collider,0x34),move=world.move;
    if(byte(collider,0x10)||!(flags&0x20u)||word(collider,0x0c)!=(u32)actor||
       word(collider,0x70)!=(u32)actor||byte(collider,0x6d)!=1u||byte(collider,0x6e)||
       byte(collider,0x3a)==0x42u||((word((void *)actor,0x13cc)&4u)&&(byte(collider,0x32)&0x10u))||
       move==W_DOWN||move==W_LAND||move==W_BIG)return 0u;
    __asm__ volatile("" ::: "memory");
    u32 nominal=u16(equip,0x33a),active=u16(equip,0x31c);
    __asm__ volatile("" : "+r"(nominal),"+r"(active) :: "memory");
    if(!nominal||nominal>1600u||!active||active>1600u||
       !world_a4_context(equip,&again)||!world_a4_same(&owner,&again)||
       word(collider,0x30)!=flags||u16(collider,0x34)!=serial||world.move!=move||
       byte(collider,0x10)||word(collider,0x0c)!=(u32)actor||word(collider,0x70)!=(u32)actor||
       byte(collider,0x6d)!=1u||byte(collider,0x6e)||byte(collider,0x3a)==0x42u||
       ((word((void *)actor,0x13cc)&4u)&&(byte(collider,0x32)&0x10u)))return 0u;
    if(owner.scope.mode&&(!world_f1_native(equip,(void *)actor,1u,&full_after)||full_after.mode!=full.mode||
       full_after.key!=full.key||full_after.revision!=full.revision||full_after.typed!=full.typed||
       full_after.item!=full.item))return 0u;
    *out=(WA4Scale){again,flags,serial,move,nominal,active};return 1u;
}
static unsigned world_a4_scale_begin(void *collider,uptr lr,WA4Scale *out)
{
    return (lr==main_base+0x173c34u||lr==main_base+0x176dacu)&&
        __atomic_load_n(&world_a4_ready,__ATOMIC_ACQUIRE)&&world_a4_scale_context(collider,out);
}
static void world_a4_scale_end(void *collider,uptr lr,const WA4Scale *before,float native)
{
    WA4Scale after;
    if(!__atomic_load_n(&world_a4_ready,__ATOMIC_ACQUIRE)||
       !world_a4_scale_context(collider,&after)||!world_a4_same(&before->owner,&after.owner)||
       before->flags!=after.flags||before->serial!=after.serial||before->move!=after.move||
       before->nominal!=after.nominal||before->active!=after.active)return;
    union {float f;u32 u;} bits={.f=native};
    u32 lv=after.owner.scope.level,route=lr==main_base+0x176dacu?1u:0u;
    unsigned matched=native==(float)after.active/100.f;
    u32 pair=(after.nominal<<16)|after.active,
        meta=(lv<<24)|(route<<23)|(matched<<22)|after.serial;
    /* F0 native key; F1 nominal/active signed positive; F2 bit-exact
     * original native scale BEFORE existing World gauge transforms;
     * F3 level high8, route23, equal active/100 bit22, native serial16.
     * Same consumer invocation only, not final HP attribution. */
    static u32 count,last,priority;
    u32 sig=(after.owner.key*0x9e3779b9u)^pair^bits.u^(after.owner.scope.revision*0x85ebca6bu)^(meta&0xffff0000u);
    u32 tag=world_f1_tag(after.owner.scope.mode,after.owner.scope.peer);
    sig^=tag*0x27d4eb2du;
    if(world_a4_budget(&count,&last,&priority,lv,tag,sig,matched&&after.nominal==after.active)){
        log_event("d7_a4scale",after.owner.key,pair,bits.u,meta);
        world_aa1_log(after.owner.key,lv,after.owner.scope.peer,after.owner.scope.revision,1u,after.serial);
        world_f1_log(after.owner.key,after.owner.scope.mode,after.owner.scope.revision,1u,after.serial);
    }
}
static void world_a4_optional_install(void)
{
    static const u32 getter[4]={0xe0800081u,0xe3a01f53u,0xe19000f1u,0xe12fff1eu};
    const volatile u32 *entry=(const volatile u32 *)(main_base+0xe0b54u);
    /* Native first exact call and comparison; normal producer entry,
     * native cache clear, and active copy words must remain stock. */
    static const u32 guards[][2]={
        {0xe23c8u,0xe92d4ff0u},{0xe23ccu,0xe24dd004u},
        {0xe23d8u,0xe3a01000u},{0xe23e4u,0xe1a09000u},
        {0xe23e8u,0xebfff9d9u},{0xe23ecu,0xee000a10u},
        {0xe2c40u,0xebfff7c3u},{0xe2c44u,0xe1d410f0u},
        {0xe2008u,0xeb4c3767u},{0xe21bcu,0xeb000081u},{0xe21c0u,0xe1a00004u},
        {0xe6890u,0xe92d4010u},{0xe6894u,0xe1a04000u},
        {0xe68acu,0xe19410b1u},{0xe68b0u,0xe18410b2u}
    };
    for(unsigned i=0;i<sizeof(guards)/sizeof(*guards);++i)
        if(*(const volatile u32 *)(main_base+guards[i][0])!=guards[i][1]){
            log_event("d7_a4hook_skip",guards[i][0],*(const volatile u32 *)(main_base+guards[i][0]),guards[i][1],1u);return;
        }
    for(unsigned i=0;i<4u;++i)if(entry[i]!=getter[i]){
        log_event("d7_a4hook_skip",0xe0b54u,i,entry[i],2u);return;
    }
    forge_hook_create((void *)entry,(void *)world_a4_raw_get,(void **)&world_original_a4_raw);
    if(!world_original_a4_raw||entry[0]!=0xe51ff004u||entry[1]!=(u32)(uptr)world_a4_raw_get||
       !world_h2_trampoline_matches((uptr)world_original_a4_raw,getter[0],getter[1],(u32)(main_base+0xe0b54u))){
        log_event("d7_a4hook_skip",0xe0b54u,entry[0],entry[1],3u);return;
    }
    __atomic_store_n(&world_a4_ready,1u,__ATOMIC_RELEASE);
    log_event("d7_a4hook",0xe0b54u,0xe23ecu,0xe2c44u,1u);
}

static unsigned world_install(void)
{
#if ML_WORLD_FX_PROBE
    if(!world_fx_install())return 0;
#endif
#if (ML_WORLD_AUDIO_PROBE || ML_WORLD_PRESENTATION) && WORLD_AUDIO_WEAPON
    if(!world_audio_install())return 0;
#endif
    const u32 entries[][3]={
        {0x2a87a8,0xe92d41f0u,0xe1a05000u},
        {0xe2f50,0xe92d41f0u,0xed2d8b06u},
        {0x2acfb8,0xe92d47f0u,0xe59d9020u},
        {0xe173c,0xe0800081u,0xe3a01fc7u},
        {0x2a8a88,0xe3032198u,0xe7900002u},
#if ML_WORLD_INPUT_VM
        {0x2e9d54,0xe92d4ff0u,0xe28db01cu},
#endif
        {0x2a309c,0xe92d4070u,0xe1a04000u},
        {0x119ed98,0xe92d4070u,0xe1a05001u},
        {0x64b414,0xe92d48f0u,0xe1a04000u},
        {0x1d18c,0xe92d4010u,0xe1a04000u},
        {0x1c4ac,0xe5901098u,0xe3500000u},
        {0x23d80,0xe92d4070u,0xed2d8b02u},
        {0x2ee508,0xe92d4ff0u,0xe28db01cu},
        {0x2f0c9c,0xe92d47f0u,0xe1a07002u},
        {0x2a451c,0xe92d48f0u,0xe1a05002u},
        {0x97ddc,0xe92d4ff0u,0xe24dd004u},
        {0x2f4ee0,0xe92d4070u,0xe1a04000u},
        {0x169548,0xe92d4830u,0xe1a04000u},
        {0x285a98,0xe92d4010u,0xe1a04000u},
        {0x2828cc,0xe3a02d99u,0xe7900002u},
        {0x119eef0,0xe92d4830u,0xe1a04000u},
        {0x16db68,0xe92d4830u,0xed2d8b02u},
        {0x16bb38,0xe92d4ff0u,0xe28db01cu},
        {0x16c0c0,0xe92d4ff0u,0xe28db01cu},
        {0x171350,0xe92d4ff0u,0xe24dd004u},
        {0x474674,0xe92d4830u,0xe1a04000u},
        {0x17260c,0xe92d4ff0u,0xe24dd0e4u},
        {0x2e846c,0xe92d4df0u,0xe28db018u}
    };
    for(unsigned i=0;i<sizeof(entries)/sizeof(*entries);++i){
        const u32 *entry=(const u32 *)(main_base+entries[i][0]);
        const u32 *detour=entry[0]==0xe51ff004u&&entry[1]&&!(entry[1]&3)?(const u32 *)(uptr)entry[1]:0;
        unsigned valid=entries[i][0]==0x2ee508?world_player_damage_entry_matches(entry,detour):
            entries[i][0]==0x2e846c?world_floor_entry_matches(entry,detour):
            entry[0]==entries[i][1]&&entry[1]==entries[i][2];
        if(!valid){
            log_event("world_entry_refused",entries[i][0],entry[0],entry[1],entries[i][1]);
            return 0;
        }
    }
    const u32 *monster_entry=(const u32 *)(main_base+0x170968);
    const u32 *monster_detour=monster_entry[0]==0xe51ff004u&&monster_entry[1]&&!(monster_entry[1]&3)?(const u32 *)(uptr)monster_entry[1]:0;
    if(!world_damage_entry_matches(monster_entry,monster_detour)){
        log_event("world_entry_refused",0x170968,monster_entry[0],monster_entry[1],0xe92d41f0u);return 0;
    }
    forge_hook_create((void *)(main_base+0x2a309c),(void *)world_gauge_gain,(void **)&world_original_gauge_gain);
    forge_hook_create((void *)(main_base+0x119ed98),(void *)world_native_rank_change,(void **)&world_original_rank_change);
    if(!world_original_rank_change)return 0;
    forge_hook_create((void *)(main_base+0x2a8a88),(void *)world_style_hdp,(void **)&world_original_hdp);
    forge_hook_create((void *)(main_base+0x2ee508),(void *)world_damage,(void **)&world_original_damage);
    forge_hook_create((void *)(main_base+0x2f4ee0),(void *)world_flinch_resist,(void **)&world_original_flinch_resist);
    world_aug_init();
    forge_hook_create((void *)(main_base+0x2f0c9c),(void *)world_hp,(void **)&world_original_hp);
    forge_hook_create((void *)(main_base+0x2e846c),(void *)world_floor,(void **)&world_original_floor);
    forge_hook_create((void *)(main_base+0x169548),(void *)world_attack_scale,(void **)&world_original_attack_scale);
    forge_hook_create((void *)(main_base+0x285a98),(void *)world_get_attack,(void **)&world_original_get_attack);
    if(!world_original_get_attack)return 0;
    forge_hook_create((void *)(main_base+0x2828cc),(void *)world_aug_status_int,(void **)&world_original_status_int);
    forge_hook_create((void *)(main_base+0x64b414),(void *)world_spirit_hud,(void **)&world_original_spirit_hud);
    forge_hook_create((void *)(main_base+0x119eef0),(void *)world_timers,(void **)&world_original_timers);
    forge_hook_create((void *)(main_base+0x16db68),(void *)world_contact_stop,(void **)&world_original_contact_stop);
    forge_hook_create((void *)(main_base+0x16bb38),(void *)world_player_query,(void **)&world_original_player_query);
    forge_hook_create((void *)(main_base+0x16c0c0),(void *)world_monster_query,(void **)&world_original_monster_query);
    forge_hook_create((void *)(main_base+0x170968),(void *)world_monster_damage,(void **)&world_original_monster_damage);
    forge_hook_create((void *)(main_base+0x474674),(void *)world_shell_position,(void **)&world_original_shell_position);
    forge_hook_create((void *)(main_base+0x17260c),(void *)world_attack_shapes,(void **)&world_original_attack_shapes);
    forge_hook_create((void *)(main_base+0x1d18c),(void *)world_camera_prepare,(void **)&world_original_camera_prepare);
    forge_hook_create((void *)(main_base+0x1c4ac),(void *)world_camera_finish,(void **)&world_original_camera_finish);
    forge_hook_create((void *)(main_base+0x23d80),(void *)world_camera,(void **)&world_original_camera);
    log_event("aug_hooks", (u32)(uptr)world_original_get_attack, (u32)(uptr)world_original_status_int,
        (u32)(uptr)world_original_monster_query, (u32)(uptr)world_original_monster_damage);
    log_event("aug_wdiag_enabled",1,0x1885b58,0x1856b18,0x2772c4);
    forge_hook_create((void *)(main_base+0xe2f50),(void *)world_def_producer,(void **)&world_original_def_producer);
    if(!world_original_def_producer)return 0;
    log_event("d8_defflat_hook",0xe2f50,0xe21e4,(u32)(uptr)world_original_def_producer,1u);
    forge_hook_create((void *)(main_base+0x2acfb8),(void *)world_element_output,(void **)&world_original_element_output);
    if(!world_original_element_output)return 0;
    log_event("d9_elemapply_hook",0x2acfb8,0x2b7850,(u32)(uptr)world_original_element_output,1u);
    forge_hook_create((void *)(main_base+0xe173c),(void *)world_element_display,(void **)&world_original_element_display);
    if(!world_original_element_display)return 0;
    log_event("d9_elemui_hook",0xe173c,0x600624,0x62f180,(u32)(uptr)world_original_element_display);
    log_event("c2_affget_hook",0xe173c,0x2ad1c4,16u,4u);
    log_event("c5_affui_hook",0xe173cu,0x58600cu,16u,4u);
    forge_hook_create((void *)(main_base+0x2a451c),(void *)world_h1_positive_hp,(void **)&world_original_h1_positive_hp);
    if(!world_original_h1_positive_hp)return 0;
    log_event("d10_h1_hook",0x2a451c,0x16c93c,(u32)(uptr)world_original_h1_positive_hp,1u);
    forge_hook_create((void *)(main_base+0x97ddc),(void *)world_h1c_commit,(void **)&world_original_h1c_commit);
    if(!world_original_h1c_commit)return 0;
    log_event("d10c_hook",0x97ddc,0xa59d4,(u32)(uptr)world_original_h1c_commit,1u);
    world_d312_prepare_mid_probes(main_base);
    return world_original_hdp&&world_original_gauge_gain&&world_original_spirit_hud&&world_original_flinch_resist&&world_original_damage&&world_original_hp&&world_original_floor&&world_original_attack_scale&&world_original_get_attack&&world_original_timers&&world_original_contact_stop&&world_original_player_query&&world_original_monster_query&&world_original_monster_damage&&world_original_shell_position&&world_original_attack_shapes&&world_original_camera&&world_original_camera_finish&&world_original_camera_prepare;
}

/* Called only after the complete baseline and pad hook have installed.
 * Check ALL entries before touching any; conflict leaves them untouched.
 * On partial Forge failure, already installed wrappers only pass original. */
static void world_h2_optional_install_impl(void)
{
    static unsigned attempted;
    if(attempted)return;
    attempted=1u;
    const struct {void *replacement;void **original;} hooks[]={
        {(void *)world_h2_producer,(void **)&world_original_h2_producer},
        {(void *)world_h2_reset,(void **)&world_original_h2_reset},
        {(void *)world_h2_special,(void **)&world_original_h2_special}
    };
    u32 prior[3][2];
    for(unsigned i=0;i<3u;++i){
        const volatile u32 *entry=(const volatile u32 *)(main_base+world_h2_entries[i][0]);
        u32 first=entry[0],second=entry[1];
        prior[i][0]=first;prior[i][1]=second;
        if(first!=world_h2_entries[i][1]||second!=world_h2_entries[i][2]){
            if(i!=0u||!world_h2_display_matches(first,second)){
                log_event("d11_install",world_h2_entries[i][0],first,second,1u);
                return;
            }
        }
    }
    for(unsigned i=0;i<3u;++i){
        const volatile u32 *entry=(const volatile u32 *)(main_base+world_h2_entries[i][0]);
        /* Complete preflight before any hook, then revalidate each entry.
         * Never overwrite a changed/unknown predecessor. */
        if(entry[0]!=prior[i][0]||entry[1]!=prior[i][1]||
           (i==0u&&!world_h2_display_original_stable())){
            log_event("d11_install",world_h2_entries[i][0],entry[0],entry[1],1u);
            return;
        }
        forge_hook_create((void *)entry,hooks[i].replacement,hooks[i].original);
        u32 first=entry[0],second=entry[1];
        if(!*hooks[i].original||first!=0xe51ff004u||second!=(u32)(uptr)hooks[i].replacement||
           (i==0u&&world_h2_display_trampoline&&
            !world_h2_trampoline_matches((uptr)*hooks[i].original,prior[i][0],prior[i][1],
                (u32)(main_base+world_h2_entries[i][0])))){
            log_event("d11_install",world_h2_entries[i][0],first,second,2u);
            return;
        }
        world_h2_installed_words[i][0]=first;
        world_h2_installed_words[i][1]=second;
    }
    __atomic_store_n(&world_h2_ready,1u,__ATOMIC_RELEASE);
    if(world_h2_available()){
        if(world_h2_display_trampoline)
            log_event("d11_chain",0x03240cf4u,world_h2_display_trampoline,
               (u32)(uptr)world_original_h2_producer,0x7621b34cu);
        log_event("d11_hook",0x9d6f8,0x9d67c,0xaac54,0x29cf88);
        log_event("d11_install",0x9d6f8,0x9d67c,0xaac54,0u);
    }
}

/* Keep existing H2 allocation/order first; C3 optional and independent. */
void world_h2_optional_install(void)
{
    static unsigned c3_attempted;
    world_h2_optional_install_impl();
    if(c3_attempted)return;
    c3_attempted=1u;
    world_aff_c3_optional_install();
    world_aff_c5_optional_install();
    world_aff_c5_base_optional_install();
    world_a4_optional_install();
    log_event("d15_aa_diag_on",1u,24u,16u,2u);
    log_event("d16_full_on",1u,2u,10u,9u);
    log_event("d17_mix_on",3u,10u,8u,6u);
    log_event("d18_blast_on",9u,0x20000u,128u,3u);
    log_event("d19_status_on",6u,9u,128u,4u);
}
