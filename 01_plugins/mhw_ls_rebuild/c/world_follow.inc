/* Delayed contacts retain a monster-local bone point, not a stale world point.
 * GU's native Sakura shell owns allocation, damage dispatch and destruction.
 * World source timing: first helm0.4s, interval0.05s, seven; big Iai0.5s.
 */
typedef struct {
    unsigned live,target,uid,area,tier,kind,emitted;
    int bone;float point[3],remaining,age;
} WFollow;
static WFollow world_follow[8];
static unsigned world_helm_tier;
static unsigned world_helm_count,world_helm_hit_sample;
static unsigned world_helm_emitted;
#if ML_WORLD_PRESENTATION
static unsigned world_iai_contact;
#endif
#if ML_WORLD_PRESENTATION
static float world_helm_sound_point[3];
#endif
typedef struct {unsigned target;float next;} WPrimaryCooldown;
static WPrimaryCooldown world_primary_cooldown[10];
static float world_elapsed;
static u32 (*world_original_monster_query)(void *,void *,void *);
typedef void (*WMonsterDamage)(void *,void *,void *,void *,void *,void *,void *);
static void (*world_original_monster_damage)(void *,void *,void *,void *,void *,void *,void *,void *);
static unsigned world_owns_weapon_hit(void *attack)
{
    return world_attack_owned&&(uptr)attack==(uptr)world_attack_actor+0x3020&&
        u16(attack,0x34)==world_attack_id;
}
typedef struct {unsigned shell,request,helm_impact,helm;float until,point[3];} WShellPosition;
static WShellPosition world_shell_positions[32];
static void (*world_original_contact_stop)(void *,void *);
/* Iceborne wp03.col attack durations in seconds, resolved at contact so
 * fractional simulation ticks survive GU's integer HDP field. */
static float world_blade_pause(void *a,void *attack)
{
    if(world_owns_weapon_hit(attack)){
        switch(world_hit){
        case 40:case 42:case 43:case 44:case 57:case 58:case 25961:return .06f;
        case 53:case 59:return .03f;
        case 56:return world.move==W_GROUND&&!world.spirit_paid?.06f:.10f;
        case 54:case 62:case 63:return .10f;
        case 65:return .30f;
        case 84:case 86:case 87:case 88:case 89:case 101:return .05f;
        case 26728:return .15f;
        }
        return -1;
    }
    unsigned state=u16(a,STATE),action=u16(a,ACTION),motion=u16(a,MOTION);
    if(state!=16)return -1;
    unsigned source=w_guild_source(state,action,motion);
    if((action>=32&&action<=47)||(action>=63&&action<=81)){
        unsigned slot=motion-0x500;
        if(source==149||source==154||(slot>=150&&slot<=156))return .06f;
    }
    switch(source){
    case 101:case 102:case 103:case 105:case 107:case 110:case 112:
    case 127:case 128:return .06f;
    case 104:return action==17?.06f:.10f;
    case 106:return .10f;
    /* The second window closes at F40 and the last opens at F87.
     * Split inside the inactive interval, independent of hit count or
     * native damage scaling and of which simulation update sees contact. */
    case 108:return real(a,FRAME)>=(40.f+87.f)*.5f?.10f:.03f;
    case 109:return .15f;
    default:return -1;
    }
}
static void world_contact_stop(void *manager,void *attack)
{
    /* A delayed damage shell has its own collider. Native contact stop
     * writes to its owner, even when that hunter has begun another action. */
    if(attack&&world.actor&&word(attack,0x70)==world.actor){
        for(unsigned i=0;i<32;++i){
            const WShellPosition *p=world_shell_positions+i;
            if(p->shell&&p->shell+0x13a8==(uptr)attack&&p->until>=world_elapsed&&
               p->request==word((void *)(uptr)p->shell,0x136c)){
                log_event("world_delayed_owner_stop_skipped",world.actor,p->shell,p->request,p->helm);
                return;
            }
        }
    }
    world_original_contact_stop(manager,attack);
    if(!attack||!world.actor||word(attack,0x70)!=world.actor||
       (uptr)attack!=(uptr)world.actor+0x3020||byte(attack,0x6e)||(word(attack,0x30)&8)==0)return;
    void *a=(void *)(uptr)world.actor;
    if(!local_guild(a)||world.epoch!=byte(a,AREA))return;
    float seconds=world_blade_pause(a,attack);
    if(seconds<0)return;
    unsigned timer=0;
    if(real(a,0x27ac)>0 || (world_owns_weapon_hit(attack)&&world_hit==65))timer=0x27ac;
    else if(real(a,0x27b0)>0)timer=0x27b0;
    if(timer){
        if(timer==0x27ac)set_real(a,0x27b0,0);
        set_real(a,timer,seconds*60.f);
        log_event("world_blade_pause",u16(a,MOTION),byte(attack,6),timer,(u32)(seconds*1000+.5f));
    }
}
static unsigned world_primary_helm(void *attack)
{
    return world_owns_weapon_hit(attack)&&(world.move==W_DOWN||world.move==W_LAND);
}
static unsigned world_diag_hit_kind(void *attack);
static unsigned world_aff_c3_consumer_meta(void *attack,u32 key);
static unsigned world_aff_c4_consumer_level(void);
static unsigned world_owns_lifesteal_hit(void *attack);
/* AFF-C4: retired legacy affinity sl+2 apply/restore completely.
 * No target-status lookup, no flag/saved byte, no cross-call restoration.
 * Keep the debug row fields zero and preserve existing health call flow. */
static const unsigned char world_aug_crit_saved=0u;
static const unsigned world_aug_buffed=0u;
static void world_aug_apply_buffs(void *attack,void *target,void *v2)
{
    (void)attack;(void)target;(void)v2;
}
static void world_aug_restore_buffs(void *attack,void *target,void *v2)
{
    (void)attack;(void)target;(void)v2;
}
static void *world_aug_ls_target;
static unsigned world_aug_ls_hp_before;
/* Health Regen call chain retained structurally but PAUSED this phase. */
#define WORLD_AUG_HEALTH_REGEN_ENABLED 0
static void world_aug_ls_check_hp(unsigned hp_before,unsigned hp_after,unsigned from_pend)
{
#if !WORLD_AUG_HEALTH_REGEN_ENABLED
    (void)hp_before;(void)hp_after;(void)from_pend;
    return;
#else
    if(hp_after<hp_before && world_aug_is_active()){
        int dmg=(int)(hp_before-hp_after);
        int heal=world_aug_calc_heal(dmg,0);
        unsigned ok=world_aug_apply_heal(heal);
        if(world_aug_get_level(AUG_HEALTH)>0)
            log_event(from_pend?"aug_ls_pend":"aug_ls",hp_before,hp_after,(unsigned)dmg,((unsigned)heal<<8)|ok);
    }
#endif
}
static void world_aug_ls_finish(void *target,unsigned hp_before,void *attack)
{
#if !WORLD_AUG_HEALTH_REGEN_ENABLED
    (void)target;(void)hp_before;(void)attack;
    world_aug_ls_target=0;
    world_aug_ls_hp_before=0;
    return;
#endif
    if(!target || !world_aug_is_active())return;
    unsigned hp_after=word(target,0x17b0);
    static unsigned aug_md_hp_dbg;
    if(aug_md_hp_dbg<15u){
        ++aug_md_hp_dbg;
        log_event("aug_md_hp",hp_before,hp_after,(u32)(uptr)target,(u32)(uptr)attack);
    }
    if(hp_after<hp_before){
        world_aug_ls_check_hp(hp_before,hp_after,0u);
        if(world_aug_ls_target==target){
            world_aug_ls_target=0;
            world_aug_ls_hp_before=0;
        }
    }else if(hp_before>0){
        world_aug_ls_target=target;
        world_aug_ls_hp_before=hp_before;
    }
}
/* H1 read-only health regeneration diagnostics. Do not enable healing or
 * retain targets across calls. Native 2f0f04 is an incoming-damage wrapper,
 * not a heal API. Separate real monster HP delta from player HP restoration. */
extern unsigned world_h2_config_revision(void);
typedef struct {
    void *actor,*player_mgr;
    u32 key,epoch,health,defense,revision,mode,typed,item;
} WH1Player;
typedef struct {
    WH1Player player;
    void *monster_mgr,*target;
    u32 slot,hp,maxhp;
} WH1Hit;
static u32 world_h1_heal_count[2];
static unsigned world_h1_budget(u32 *counter,u32 cap)
{
    if(__atomic_load_n(counter,__ATOMIC_RELAXED)>=cap)return 0;
    return __atomic_fetch_add(counter,1u,__ATOMIC_RELAXED)<cap;
}
static unsigned world_h1_player(void *actor,WH1Player *out)
{
    uptr a=(uptr)actor,max=~(uptr)0;
    if(!actor||(a&3u)||a>max-0x3093u||a!=(uptr)world.actor)return 0;
    WorldAugHD scope;WF1Scope full;
    unsigned mode_ok=world_f1_scope(&full);
    if(!world_style_selected()||(!mode_ok&&!world_h4_scope(&scope)))return 0;
    /* State0 local equipment record's native owner is at manager+7c+50c.
     * Validate owner as scalar BEFORE reading actor-dependent fields. */
    void *mgr=*(void **)(main_base+0x1885b58);
    uptr m=(uptr)mgr;
    if(!mgr||(m&3u)||m>max-0x9c5du||byte(mgr,0x9c5c)!=0||
       word(mgr,0x588)!=(u32)a)return 0;
    if(word(actor,0)!=main_base+VT||!(word(actor,0x13cc)&1u)||
       word(actor,0x13c4)!=(u32)(m+0x7cu)||
       world.epoch!=byte(actor,AREA)||(int16_t)u16(actor,HP)<=0)return 0;
    u32 key=world_aug_make_weapon_key(u16(mgr,0x98)&0x1fu,u16(mgr,0x9a));
    if((key>>16)!=0xeu||key!=world_aug_get_weapon_key())return 0;
    if(mode_ok){
        WF1Native n;
        if(!world_f1_native((void *)(m+0x80u),actor,1u,&n)||n.mode!=full.mode||
           n.key!=key||n.revision!=full.revision)return 0u;
        *out=(WH1Player){actor,mgr,key,world.epoch,world_f1_level(full.mode,AUG_HEALTH),world_f1_level(full.mode,AUG_DEFENSE),full.revision,full.mode,n.typed,n.item};
        return 1u;
    }
    if(!world_h4_same_scope(&scope))return 0;
    *out=(WH1Player){actor,mgr,key,world.epoch,scope.health,scope.defense,scope.revision,0u,0u,0u};
    return 1;
}
static unsigned world_h1_same_player(const WH1Player *before)
{
    WH1Player after;
    return world_h1_player(before->actor,&after)&&
       after.player_mgr==before->player_mgr&&after.key==before->key&&
       after.epoch==before->epoch&&after.health==before->health&&after.defense==before->defense&&after.revision==before->revision&&after.mode==before->mode&&after.typed==before->typed&&after.item==before->item;
}
static unsigned world_h1_monster_slot(void *mgr,void *target,u32 *slot)
{
    uptr m=(uptr)mgr,t=(uptr)target,max=~(uptr)0;
    if(!mgr||(m&3u)||m>max-0x43u||!target||(t&3u)||t>max-0x17b7u)return 0;
    /* Native 5ceb4: index 0..9 -> manager+1c+4*index.
     * Compare pointer scalars without dereferencing any unregistered target. */
    for(u32 i=0;i<10u;++i)if(word(mgr,0x1cu+4u*i)==(u32)t){
        *slot=i;return 1;
    }
    return 0;
}
static unsigned world_h1_target_hp(void *target,u32 epoch,u32 *hp,u32 *maxhp)
{
    if(byte(target,AREA)!=epoch)return 0;
    u32 cap=word(target,0x17b4),cur=word(target,0x17b0);
    /* Bounded positive maximum, exact 16-bit packed diagnostics.
     * A uint32 representation rejects signed-negative native values. */
    if(!cap||cap>65535u||cur>cap)return 0;
    *hp=cur;*maxhp=cap;
    return 1;
}
static unsigned world_h1_hit_begin(void *attack,void *target,WH1Hit *s,uptr lr,unsigned query)
{
    /* Only native direct entries: 16b514 BL 16c0c0; 16c938 BL 170968. */
    if(lr!=main_base+(query?0x16b518u:0x16c93cu))return 0;
    void *actor=(void *)(uptr)world.actor;
    if(!actor||(uptr)actor>~(uptr)0-0x3093u||
       (uptr)attack!=(uptr)actor+0x3020u||target==actor)return 0;
    if(!world_h1_player(actor,&s->player))return 0;
    /* Isolated direct weapon route, not type42, shell, primary helm or
     * delayed Iai; no other augmentation enabled in H1. */
    if(word(attack,0x70)!=(u32)(uptr)actor||byte(attack,0x6d)!=1u||
       byte(attack,0x3a)==0x42u||byte(attack,0x6e)!=0||
       world_primary_helm(attack)||world.move==W_BIG)return 0;
    void *mgr=*(void **)(main_base+0x1851fe0);
    if(!world_h1_monster_slot(mgr,target,&s->slot))return 0;
    if(!world_h1_target_hp(target,s->player.epoch,&s->hp,&s->maxhp)||!s->hp)return 0;
    s->monster_mgr=mgr;s->target=target;
    return 1;
}
static unsigned world_h1_hit_end(const WH1Hit *s,u32 *after)
{
    if(!world_h1_same_player(&s->player)||
       *(void **)(main_base+0x1851fe0)!=s->monster_mgr||
       s->slot>=10u||
       word(s->monster_mgr,0x1cu+4u*s->slot)!=(u32)(uptr)s->target)return 0;
    u32 cap;
    return world_h1_target_hp(s->target,s->player.epoch,after,&cap)&&cap==s->maxhp;
}
/* H2 known native part-array mutation coverage. Track all registered-target
 * entries, not just eligible attack callers. No target is retained for
 * dereference. An unknown/multiple/concurrent producer rejects attribution. */
typedef struct {u32 valid,serial,target,manager,caller,part,input,flags,result;} WH2Producer;
typedef struct {u32 serial,active,lock;WH2Producer producer;} WH2Mutation;
typedef struct {u32 slot,serial,target,manager,valid;} WH2MutationCall;
static WH2Mutation world_h2_mutations[10];
typedef u32 (*WH2Native)(void *,u32,u32,u32);
static WH2Native world_original_h2_producer,world_original_h2_reset,world_original_h2_special;
static WH2MutationCall world_h2_mut_begin(void *target)
{
    WH2MutationCall call={0};
    void *mgr=*(void **)(main_base+0x1851fe0);
    if(!world_h1_monster_slot(mgr,target,&call.slot))return call;
    WH2Mutation *m=&world_h2_mutations[call.slot];
    __atomic_add_fetch(&m->active,1u,__ATOMIC_ACQ_REL);
    call.serial=__atomic_add_fetch(&m->serial,1u,__ATOMIC_ACQ_REL);
    call.target=(u32)(uptr)target;call.manager=(u32)(uptr)mgr;call.valid=1u;
    return call;
}
static void world_h2_mut_end(const WH2MutationCall *call)
{
    if(call->valid)__atomic_sub_fetch(&world_h2_mutations[call->slot].active,1u,__ATOMIC_RELEASE);
}
static u32 world_h2_producer(void *target,u32 part,u32 input,u32 flags)
{
    if(!world_h2_available())return world_original_h2_producer(target,part,input,flags);
    uptr lr=(uptr)__builtin_return_address(0);
    WH2MutationCall call=world_h2_mut_begin(target);
    u32 result=world_original_h2_producer(target,part,input,flags);
    if(call.valid&&(lr==main_base+0x17420cu||lr==main_base+0x177780u)&&
       part<8u&&input>0u&&input<=32767u&&flags<2u&&
       (int32_t)result>0&&(int32_t)result<=32767){
        WH2Mutation *m=&world_h2_mutations[call.slot];
        if(__atomic_load_n(&m->active,__ATOMIC_ACQUIRE)==1u&&
           __atomic_load_n(&m->serial,__ATOMIC_ACQUIRE)==call.serial&&
           !__atomic_exchange_n(&m->lock,1u,__ATOMIC_ACQUIRE)){
            m->producer=(WH2Producer){1u,call.serial,call.target,call.manager,
              (u32)(lr-main_base),part,input,flags,result};
            __atomic_store_n(&m->lock,0u,__ATOMIC_RELEASE);
        }
    }
    world_h2_mut_end(&call);
    return result;
}
static u32 world_h2_reset(void *target,u32 b,u32 c,u32 d)
{
    if(!world_h2_available())return world_original_h2_reset(target,b,c,d);
    WH2MutationCall call=world_h2_mut_begin(target);
    u32 result=world_original_h2_reset(target,b,c,d);
    world_h2_mut_end(&call);return result;
}
static u32 world_h2_special(void *target,u32 b,u32 c,u32 d)
{
    if(!world_h2_available())return world_original_h2_special(target,b,c,d);
    WH2MutationCall call=world_h2_mut_begin(target);
    u32 result=world_original_h2_special(target,b,c,d);
    world_h2_mut_end(&call);return result;
}
static unsigned world_h2_mut_stable(u32 slot,u32 serial)
{
    WH2Mutation *m=&world_h2_mutations[slot];
    return !__atomic_load_n(&m->active,__ATOMIC_ACQUIRE)&&
       __atomic_load_n(&m->serial,__ATOMIC_ACQUIRE)==serial&&
       !__atomic_load_n(&m->active,__ATOMIC_ACQUIRE)&&
       __atomic_load_n(&m->serial,__ATOMIC_ACQUIRE)==serial;
}
static unsigned world_h2_mut_snapshot(u32 slot,u32 *serial)
{
    WH2Mutation *m=&world_h2_mutations[slot];
    if(__atomic_load_n(&m->active,__ATOMIC_ACQUIRE))return 0;
    *serial=__atomic_load_n(&m->serial,__ATOMIC_ACQUIRE);
    return world_h2_mut_stable(slot,*serial);
}
static unsigned world_h2_mut_proof(const WH1Hit *hit,u32 serial,WH2Producer *out)
{
    WH2Mutation *m=&world_h2_mutations[hit->slot];
    if(!world_h2_mut_stable(hit->slot,serial)||
       __atomic_exchange_n(&m->lock,1u,__ATOMIC_ACQUIRE))return 0;
    *out=m->producer;
    __atomic_store_n(&m->lock,0u,__ATOMIC_RELEASE);
    return out->valid&&out->serial==serial&&out->target==(u32)(uptr)hit->target&&
       out->manager==(u32)(uptr)hit->monster_mgr&&world_h2_mut_stable(hit->slot,serial);
}

/* H1C: exact native part-to-HP commit and conservative one-shot local
 * provenance CANDIDATE (diagnostic only). Priority source tag is not
 * equivalent to all contributors. No gameplay effect; no saved pointer
 * is ever dereferenced. Native queue writes outside our hit hook remain
 * an attribution limitation, so H2 must not be enabled from a candidate. */
typedef struct {
    u32 valid,version,frame,actor,player_mgr,key,epoch,target,monster_mgr,vt,status,maxhp,hp,local_slot,health,defense,revision,mutserial,mode,typed,item;
    uint16_t part[8];
} WH1CToken;
typedef struct {u32 generation,lock,hit_active;WH1CToken token;} WH1CSlot;
static WH1CSlot world_h1c_slots[10];
typedef struct {
    WH1Hit hit;
    void *status;
    u32 vt,callback,local_slot,stamp,mask,nonnegative,kind,generation,frame,event_id,mutserial,hit_registered,registered_slot;
    int sum,extra;
    uint16_t part[8];
    WH1CToken token;
    WH2Producer producer;
} WH1C;
static unsigned world_h2_publish(const WH1C *pre,u32 hp);
/* Independent bounded diagnostics per health level for one-session H3 test. */
static u32 world_h1c_local_count[12][2],world_h1c_other_count[12][2],world_h1c_commit_count[12][3];
static u32 world_f1_health_bucket(u32 health,u32 mode)
{return mode&0x80000000u?7u+health:mode==1u||mode==2u?4u+mode:health;}
static unsigned world_h3_log_level(void)
{unsigned lv=world_aug_get_level(AUG_HEALTH);return lv<=4u?lv:0u;}
static u32 world_h1c_skip_count,world_h1c_serial;
static unsigned world_h1c_room(u32 *bucket,unsigned n)
{
    for(unsigned i=0;i<n;++i)if(__atomic_load_n(&bucket[i],__ATOMIC_RELAXED)<12u)return 1;
    return 0;
}
static unsigned world_h1c_lock(WH1CSlot *slot)
{
    return __atomic_exchange_n(&slot->lock,1u,__ATOMIC_ACQUIRE)==0u;
}
static void world_h1c_unlock(WH1CSlot *slot)
{
    __atomic_store_n(&slot->lock,0u,__ATOMIC_RELEASE);
}
static u32 world_h2_scope_count[3];
static unsigned world_h1c_local_slot(const WH1Player *p,u32 *out)
{
    u32 index=byte(p->actor,0x1051);
    /* Native 275c1c..28 stores same index both in manager slot array and
     * actor+1051. Verify the local actor pointer as scalar. */
    if(index>=4u||word(p->player_mgr,0x1cu+4u*index)!=(u32)(uptr)p->actor)return 0;
    /* Isolated H3 positive level: reject other registered human slots. */
    if(p->health){
        u32 others=0;
        for(u32 i=0;i<4u;++i)if(i!=index&&word(p->player_mgr,0x1cu+4u*i))others|=1u<<i;
        if(others){
            if(world_h1_budget(&world_h2_scope_count[0],4u))log_event("d11_scope",p->key,index,others,1u);
            return 0;
        }
    }
    *out=index;return 1;
}
/* Combined defense effects obey the same native local solo identity as
 * health. Defense-only and all-zero preserve their existing native scope. */
static unsigned world_h4_combo_local(void *actor,const WorldAugHD *scope)
{
    if(!scope->health||!scope->defense)return 1u;
    WH1Player p;u32 slot;
    return world_h1_player(actor,&p)&&!p.mode&&p.health==scope->health&&
       p.defense==scope->defense&&p.revision==scope->revision&&
       world_h1c_local_slot(&p,&slot);
}
static unsigned world_h1c_fields(void *target,WH1C *s,const WH1Player *player,const WH1C *prior)
{
    uptr max=~(uptr)0,t=(uptr)target;
    /* Constructor 6d8ec/6dd6c: status=target+1440. Native commit reads
     * status+5d66, establishing the extent on this recognized class. */
    if(t>max-0x71a7u||main_base>max-0x184ad78u||
       !world_h1c_local_slot(player,&s->local_slot))return 0;
    uptr vt=(uptr)word(target,0);
    if((vt&3u)||vt<main_base+0x172f000u||
       vt>main_base+0x184ad78u-0x2fcu||(prior&&vt!=prior->vt))return 0;
    if(word((void *)vt,0x194)!=(u32)(main_base+0xcaa3cu))return 0;
    uptr callback=(uptr)word((void *)vt,0x2f8);
    if((callback&3u)||callback<main_base||callback>=main_base+0x13f1decu||
       (prior&&callback!=prior->callback))return 0;
    uptr status=(uptr)word(target,0x1428);
    if(status!=t+0x1440u||(prior&&status!=(uptr)prior->status))return 0;
    int sum=0;u32 mask=0,nonnegative=1;
    for(unsigned i=0;i<8u;++i){
        uint16_t raw=u16((void *)status,0x488u+2u*i);
        s->part[i]=raw;sum+=(int16_t)raw;
        if(raw)mask|=1u<<i;
        if((int16_t)raw<0)nonnegative=0;
    }
    if(sum<-32768||sum>32767)return 0;
    s->status=(void *)status;s->vt=(u32)vt;s->callback=(u32)callback;s->sum=sum;
    s->mask=mask;s->nonnegative=nonnegative;
    /* +4e4 is priority-selected attack source tag, not per-lane ownership.
     * Separate signed +5d66 is an independent native HP adjustment. */
    s->stamp=byte((void *)status,0x4e4);
    s->extra=(int16_t)u16((void *)status,0x5d66);
    return !prior||s->local_slot==prior->local_slot;
}
static unsigned world_h1c_begin_target(void *mgr,void *target,u32 slot,WH1C *s)
{
    void *actor=(void *)(uptr)world.actor;
    if(!world_h2_mut_snapshot(slot,&s->mutserial)||!world_h1_player(actor,&s->hit.player)||target==actor||
       *(void **)(main_base+0x1851fe0)!=mgr||
       word(mgr,0x1cu+4u*slot)!=(u32)(uptr)target||
       !world_h1_target_hp(target,s->hit.player.epoch,&s->hit.hp,&s->hit.maxhp)||
       !s->hit.hp)return 0;
    s->hit.monster_mgr=mgr;s->hit.target=target;s->hit.slot=slot;
    return world_h1c_fields(target,s,&s->hit.player,0)&&world_h2_mut_stable(slot,s->mutserial);
}
static unsigned world_h1c_begin_hit(void *attack,void *target,WH1C *s,uptr lr)
{
    s->hit_registered=0;
    if(lr!=main_base+0x16c93cu)return 0;
    void *mgr=*(void **)(main_base+0x1851fe0);
    u32 slot;
    if(!world_h1_monster_slot(mgr,target,&slot))return 0;
    /* Every registered-target native original entry invalidates old candidate,
     * even if not eligible, not local, or logging budget is exhausted. */
    WH1CSlot *state=&world_h1c_slots[slot];
    s->hit_registered=1u;s->registered_slot=slot;
    __atomic_add_fetch(&state->hit_active,1u,__ATOMIC_ACQ_REL);
    s->generation=__atomic_add_fetch(&state->generation,1u,__ATOMIC_ACQ_REL);
    s->event_id=__atomic_add_fetch(&world_h1c_serial,1u,__ATOMIC_RELAXED);
    s->frame=sample_sequence;
    WH1Hit local;
    s->kind=world_h1_hit_begin(attack,target,&local,lr,0u)?1u:0u;
    /* Positive eligible local hits remain functional after log exhaustion. */
    unsigned log_level=s->kind?world_f1_health_bucket(local.player.health,local.player.mode):world_h3_log_level();
    if((s->kind!=1u||!local.player.health)&&
       !world_h1c_room(s->kind?world_h1c_local_count[log_level]:world_h1c_other_count[log_level],2u))return 0;
    if(!world_h1c_begin_target(mgr,target,slot,s))return 0;
    if(s->kind==1u&&__atomic_load_n(&state->hit_active,__ATOMIC_ACQUIRE)!=1u)return 0;
    if(s->kind==1u&&(local.player.actor!=s->hit.player.actor||
       local.player.player_mgr!=s->hit.player.player_mgr||local.player.key!=s->hit.player.key||
       local.player.epoch!=s->hit.player.epoch||local.player.health!=s->hit.player.health||local.player.defense!=s->hit.player.defense||local.player.revision!=s->hit.player.revision||local.player.mode!=s->hit.player.mode||
       local.player.typed!=s->hit.player.typed||local.player.item!=s->hit.player.item||local.monster_mgr!=s->hit.monster_mgr||
       local.slot!=s->hit.slot||local.hp!=s->hit.hp||local.maxhp!=s->hit.maxhp))return 0;
    return 1;
}
static void world_h2_end_hit(const WH1C *s)
{
    if(s->hit_registered)__atomic_sub_fetch(&world_h1c_slots[s->registered_slot].hit_active,1u,__ATOMIC_RELEASE);
}
static unsigned world_h1c_begin_commit(void *target,WH1C *s,uptr lr)
{
    if(lr!=main_base+0xa59d4u)return 0;
    void *mgr=*(void **)(main_base+0x1851fe0);
    u32 slot;
    if(!world_h1_monster_slot(mgr,target,&slot))return 0;
    WH1CSlot *state=&world_h1c_slots[slot];
    /* Consume at most once even if fields or logging later reject. */
    u32 old=__atomic_fetch_add(&state->generation,1u,__ATOMIC_ACQ_REL);
    s->generation=old+1u;s->frame=sample_sequence;s->kind=2u;
    s->event_id=__atomic_add_fetch(&world_h1c_serial,1u,__ATOMIC_RELAXED);
    s->token.valid=0;
    if(world_h1c_lock(state)){
        if(state->token.valid&&state->token.version==old)s->token=state->token;
        state->token.valid=0;
        world_h1c_unlock(state);
    }
    if(!s->token.valid&&!world_h1c_room(world_h1c_commit_count[world_h3_log_level()],3u))return 0;
    if(__atomic_load_n(&state->hit_active,__ATOMIC_ACQUIRE)!=0u)return 0;
    return world_h1c_begin_target(mgr,target,slot,s);
}
static unsigned world_h1c_single(const WH1C *s)
{
    return s->nonnegative&&s->sum>0&&s->mask&&(s->mask&(s->mask-1u))==0u;
}
static unsigned world_h1c_same_parts(const uint16_t *a,const uint16_t *b)
{
    for(unsigned i=0;i<8u;++i)if(a[i]!=b[i])return 0;
    return 1;
}
static unsigned world_h1c_record(WH1C *pre,const WH1C *post,u32 hp)
{
    WH1CSlot *state=&world_h1c_slots[pre->hit.slot];
    if(pre->kind!=1u||pre->mask||!world_h1c_single(post)||
       pre->extra||post->extra||hp!=pre->hit.hp||post->stamp!=pre->local_slot)return 2u;
    /* Exactly one known native mutation between the local hit snapshots;
     * normal producer caller and exact signed result / lane equality. */
    if(world_h2_available()&&(post->mutserial!=pre->mutserial+1u||
       !world_h2_mut_proof(&pre->hit,post->mutserial,&pre->producer)||
       pre->producer.part>=8u||post->mask!=(1u<<pre->producer.part)||
       post->sum!=(int)pre->producer.result||
       __atomic_load_n(&state->hit_active,__ATOMIC_ACQUIRE)!=1u))return 6u;
    if(__atomic_load_n(&state->generation,__ATOMIC_ACQUIRE)!=pre->generation||
       !world_h1c_lock(state))return 4u;
    WH1CToken *token=&state->token;
    token->valid=0;
    unsigned ok=__atomic_load_n(&state->generation,__ATOMIC_ACQUIRE)==pre->generation;
    if(ok){
        token->version=pre->generation;token->frame=pre->frame;
        token->actor=(u32)(uptr)pre->hit.player.actor;
        token->player_mgr=(u32)(uptr)pre->hit.player.player_mgr;
        token->key=pre->hit.player.key;token->epoch=pre->hit.player.epoch;
        token->target=(u32)(uptr)pre->hit.target;
        token->monster_mgr=(u32)(uptr)pre->hit.monster_mgr;
        token->vt=pre->vt;token->status=(u32)(uptr)pre->status;
        token->maxhp=pre->hit.maxhp;token->hp=hp;token->local_slot=pre->local_slot;
        token->health=pre->hit.player.health;token->defense=pre->hit.player.defense;token->revision=pre->hit.player.revision;token->mutserial=post->mutserial;token->mode=pre->hit.player.mode;token->typed=pre->hit.player.typed;token->item=pre->hit.player.item;
        for(unsigned i=0;i<8u;++i)token->part[i]=post->part[i];
        token->valid=1;
    }
    world_h1c_unlock(state);
    return ok?0u:4u;
}
static unsigned world_h1c_candidate(const WH1C *pre,const WH1C *post,u32 hp)
{
    const WH1CToken *token=&pre->token;
    WH1CSlot *state=&world_h1c_slots[pre->hit.slot];
    if(!token->valid||pre->frame-token->frame>32u||
       token->actor!=(u32)(uptr)pre->hit.player.actor||
       token->player_mgr!=(u32)(uptr)pre->hit.player.player_mgr||
       token->key!=pre->hit.player.key||token->epoch!=pre->hit.player.epoch||token->health!=pre->hit.player.health||token->defense!=pre->hit.player.defense||token->revision!=pre->hit.player.revision||token->mode!=pre->hit.player.mode||token->typed!=pre->hit.player.typed||token->item!=pre->hit.player.item||
       token->target!=(u32)(uptr)pre->hit.target||
       token->monster_mgr!=(u32)(uptr)pre->hit.monster_mgr||
       token->vt!=pre->vt||token->status!=(u32)(uptr)pre->status||
       token->maxhp!=pre->hit.maxhp||token->hp!=pre->hit.hp||
       token->local_slot!=pre->local_slot)return 1u;
    if(!world_h1c_single(pre)||pre->extra||post->extra||
       pre->stamp!=pre->local_slot||post->stamp!=pre->local_slot||
       !world_h1c_same_parts(token->part,pre->part))return 2u;
    if(hp>=pre->hit.hp||pre->hit.hp-hp!=(u32)pre->sum||
       !world_h1c_same_parts(pre->part,post->part))return 3u;
    if(__atomic_load_n(&state->generation,__ATOMIC_ACQUIRE)!=pre->generation||
       __atomic_load_n(&state->hit_active,__ATOMIC_ACQUIRE)!=0u)return 4u;
    if(world_h2_available()&&(token->mutserial!=pre->mutserial||post->mutserial!=pre->mutserial||
       !world_h2_mut_stable(pre->hit.slot,pre->mutserial)))return 6u;
    return 0u; /* scoped provenance; known native writer coverage only */
}
static void world_h1c_emit(WH1C *before)
{
    WH1C after;
    u32 hp;
    if(!world_h2_mut_snapshot(before->hit.slot,&after.mutserial)||
       !world_h1_hit_end(&before->hit,&hp)||
       !world_h1c_fields(before->hit.target,&after,&before->hit.player,before)||
       !world_h2_mut_stable(before->hit.slot,after.mutserial)){
        if(world_h1_budget(&world_h1c_skip_count,8u))
            log_event("d10c_skip",before->kind,before->hit.player.key,
                (u32)(uptr)before->hit.target,1u);
        return;
    }
    u32 changed=0;
    for(unsigned i=0;i<8u;++i)if(before->part[i]!=after.part[i])changed|=1u<<i;
    unsigned reason=before->kind==2u?world_h1c_candidate(before,&after,hp):
                    before->kind==1u?world_h1c_record(before,&after,hp):5u;
    if(before->kind==2u&&reason==0u&&world_h2_available())world_h2_publish(before,hp);
    /* Invalidation and consumption precede begin budget gates; for a
     * valid snapshot, candidate evaluation precedes emission budget.
     * Noneligible classification does not identify the attacker. */
    unsigned bucket=before->kind==2u?(hp<before->hit.hp?2u:changed?1u:0u):(changed?1u:0u);
    unsigned log_level=world_f1_health_bucket(before->hit.player.health,before->hit.player.mode);
    u32 *counter=before->kind==2u?world_h1c_commit_count[log_level]:
                 before->kind==1u?world_h1c_local_count[log_level]:world_h1c_other_count[log_level];
    if(!world_h1_budget(&counter[bucket],12u))return;
    u32 id=before->event_id&0xffffu; /* registered entry ordinal, low16 */
    const char *name=before->kind==2u?"d10c_commit":"d10c_hit";
    log_event(name,(u32)(uptr)before->hit.target,
      (before->hit.hp<<16)|hp,((u32)(uint16_t)before->sum<<16)|(uint16_t)after.sum,
      (changed<<24)|(before->hit.slot<<16)|id);
    /* Same event ID and target, explicit source stamp and independent HP
     * adjustment. kind:0 noneligible/other,1 local direct,2 commit.
     * bits6..7 kind, bit5 neither snapshot has negative lanes, low4 reason:
     * 0 token recorded/candidate,1 absent/identity/expiry,2 source/queue/
     * extra gate,3 actual delta mismatch,4 competing generation,5 other. */
    u32 meta=(before->kind<<6)|((before->nonnegative&&after.nonnegative)?32u:0u)|reason;
    log_event("d10c_src",(u32)(uptr)before->hit.target,
      (before->stamp<<24)|(after.stamp<<16)|(before->local_slot<<8)|meta,
      ((u32)(uint16_t)before->extra<<16)|(uint16_t)after.extra,
      (before->mask<<24)|(after.mask<<16)|id);
    log_event("d10c_vt",(u32)(uptr)before->hit.target,
      before->vt-(u32)main_base,before->callback-(u32)main_base,
      (before->hit.maxhp<<16)|id);
    if(world_h2_available()&&before->kind==1u&&reason==0u)
        log_event("d11_prov",before->event_id,before->producer.serial,
          before->producer.caller,(before->producer.part<<24)|(before->producer.flags<<16)|before->producer.result);
    if(world_h2_available())log_event("d11_mut",before->event_id,before->mutserial,after.mutserial,
       (before->hit.player.health<<16)|(before->kind<<8)|reason);
    world_f1_log(before->hit.player.key,before->hit.player.mode,before->hit.player.revision,10u,before->event_id);
}
typedef u32 (*WH1CCommit)(void *,u32,u32,u32);
static WH1CCommit world_original_h1c_commit;
static u32 world_h1c_commit(void *target,u32 b,u32 c,u32 d)
{
    /* 97ddc sole BL a59d0; preserve native argument registers and return. */
    WH1C s;
    unsigned valid=world_h1c_begin_commit(target,&s,(uptr)__builtin_return_address(0));
    u32 result=world_original_h1c_commit(target,b,c,d);
    if(valid)world_h1c_emit(&s);
    return result;
}

typedef u32 (*WH1PositiveHp)(void *,int,u32);
static WH1PositiveHp world_original_h1_positive_hp;
static unsigned world_h1_hp_fields(void *a,u32 *hp,u32 *maxhp,u32 *red)
{
    u32 h=u16(a,HP),m=u16(a,0x13d8),r=u16(a,0x13da);
    /* Only bounded ordinary alive player HP fields; reject malformed
     * signed/negative values and impossible red/max relationships. */
    if(!h||!m||m>255u||h>m||r<h||r>m)return 0;
    *hp=h;*maxhp=m;*red=r;return 1;
}
static u32 world_h1_positive_hp(void *actor,int delta,u32 flags)
{
    uptr lr=(uptr)__builtin_return_address(0);
    WH1Player s;
    u32 hp=0,maxhp=0,red=0;
    unsigned valid=delta>0&&delta<=150&&flags==0u&&
       lr>=main_base&&lr-main_base<0x13f1decu&&
       world_h1_player(actor,&s)&&world_h1_hp_fields(actor,&hp,&maxhp,&red);
    u32 result=world_original_h1_positive_hp(actor,delta,flags);
    if(valid&&world_h1_same_player(&s)){
        u32 after,m,r;
        if(world_h1_hp_fields(actor,&after,&m,&r)&&m==maxhp&&
           world_h1_budget(&world_h1_heal_count[after>hp],16u)){
            /* F0 native return offset; F1 positive signed input/flags;
             * F2 HP before/after; F3 max/redbefore/redafter/return-low8.
             * Return value is not a heal success code. */
            log_event("d10_hp_positive",(u32)(lr-main_base),
              ((u32)delta<<16)|flags,(hp<<16)|after,
              (maxhp<<24)|(red<<16)|(r<<8)|(result&255u));
        }
    }
    return result;
}

/* H3 LV1–4 isolated provisional real healing. Receipt contains only immutable
 * scalar actor identity; never dereference a saved pointer. Publication is
 * on actual monster commit; consumption only exact local native timer. */
typedef struct {u32 valid,actor,manager,key,epoch,slot,revision,tick,event,damage,heal,health,defense,rate,mode,typed,item;} WH2Receipt;
static WH2Receipt world_h2_receipt;
static u32 world_h2_receipt_lock,world_h2_tick_serial,world_h2_inflight;
static u32 world_h2_timer_actor,world_h2_timer_manager,world_h2_timer_key,world_h2_timer_epoch,world_h2_timer_slot,world_h2_timer_revision,world_h2_timer_mode,world_h2_timer_typed,world_h2_timer_item;
static float world_h2_cooldown;
static u32 world_h2_receipt_count[12][3],world_h2_heal_count[12][3];
static unsigned world_h2_take_lock(void)
{return __atomic_exchange_n(&world_h2_receipt_lock,1u,__ATOMIC_ACQUIRE)==0u;}
static void world_h2_drop_lock(void)
{__atomic_store_n(&world_h2_receipt_lock,0u,__ATOMIC_RELEASE);}
/* Full mode must retain the exact player/resource and typed snapshot;
 * old H4 publication keeps its original config-only predicate. */
static unsigned world_f1_heal_publish_scope(const WH1Player *p,const WorldAugHD *old)
{return p->mode?world_h1_same_player(p):world_h4_same_scope(old);}
static unsigned world_h2_publish(const WH1C *pre,u32 hp)
{
    u32 health=pre->hit.player.health,defense=pre->hit.player.defense,rate=world_h3_heal_permille(health);
    WorldAugHD scope={health,defense,pre->hit.player.revision};
    u32 loss=pre->hit.hp-hp,heal=loss*rate/1000u;
    unsigned reason=0u; /* 0 published; 1 LV0; 2 floor0; 3 busy; 4 existing */
    if(!world_h2_available()||health>4u||defense>4u)return 5u;
    if(!health)reason=1u;
    else if(!heal)reason=2u;
    else if(!world_f1_heal_publish_scope(&pre->hit.player,&scope)||!world_h2_mut_stable(pre->hit.slot,pre->mutserial)||
       __atomic_load_n(&world_h1c_slots[pre->hit.slot].generation,__ATOMIC_ACQUIRE)!=pre->generation||
       __atomic_load_n(&world_h1c_slots[pre->hit.slot].hit_active,__ATOMIC_ACQUIRE))reason=5u;
    else if(!world_h2_take_lock())reason=3u;
    else{
        if(!world_f1_heal_publish_scope(&pre->hit.player,&scope)||!world_h2_mut_stable(pre->hit.slot,pre->mutserial)||
           __atomic_load_n(&world_h1c_slots[pre->hit.slot].generation,__ATOMIC_ACQUIRE)!=pre->generation||
           __atomic_load_n(&world_h1c_slots[pre->hit.slot].hit_active,__ATOMIC_ACQUIRE))reason=5u;
        else if(world_h2_receipt.valid)reason=4u;
        else{
            WH2Receipt r={1u,(u32)(uptr)pre->hit.player.actor,
                (u32)(uptr)pre->hit.player.player_mgr,pre->hit.player.key,
                pre->hit.player.epoch,pre->local_slot,pre->hit.player.revision,
                __atomic_load_n(&world_h2_tick_serial,__ATOMIC_RELAXED),
                pre->event_id,loss,heal,health,defense,rate,pre->hit.player.mode,pre->hit.player.typed,pre->hit.player.item};
            world_h2_receipt=r;
        }
        world_h2_drop_lock();
    }
    if(world_h1_budget(&world_h2_receipt_count[world_f1_health_bucket(health,pre->hit.player.mode)][reason==0u?0u:reason==1u?1u:2u],16u)){
        log_event("d11_receipt",pre->event_id,pre->hit.player.key,loss,(heal<<16)|reason);
        log_event("d12_rate",pre->event_id,health,rate,heal);
        log_event("d13_heal_scope",pre->event_id,(health<<16)|defense,scope.revision,rate);
        world_f1_log(pre->hit.player.key,pre->hit.player.mode,scope.revision,11u,pre->event_id);
    }
    return reason;
}
static void world_h2_timer_log(const WH2Receipt *r,u32 hp,u32 after,u32 passed,unsigned reason,float dt,float cooldown)
{
    unsigned bucket=reason==0u?0u:reason==1u?1u:2u;
    if(r->health<=4u&&world_h1_budget(&world_h2_heal_count[world_f1_health_bucket(r->health,r->mode)][bucket],16u)){
        /* F0 exact commit event ordinal; F1 actual damage / floor amount;
         * F2 actual HP before/after; F3 requested to native high16, reason.
         * d11_clock uses same event ordinal, native units x1000 and cooldown
         * before native call, reason. No wall-time assertion. */
        log_event("d11_heal",r->event,(r->damage<<16)|r->heal,(hp<<16)|after,(passed<<16)|reason);
        log_event("d11_clock",r->event,(u32)(dt*1000.f),(u32)(cooldown*1000.f),reason);
        world_f1_log(r->key,r->mode,r->revision,12u,r->event);
    }
}
static void world_h2_player_tick(void *actor,uptr lr,unsigned native_local)
{
    if(!world_h2_available()||lr!=main_base+0x29cf88u||
       __atomic_load_n(&world_h2_inflight,__ATOMIC_ACQUIRE))return;
    WH1Player p;
    unsigned valid=native_local&&world_h1_player(actor,&p);
    u32 local_slot=0;
    if(valid&&!world_h1c_local_slot(&p,&local_slot))valid=0;
    float dt=valid?real(actor,0x1c):0.f;
    if(valid&&!(dt>0.f&&dt<30.f)){
        if(p.health&&world_h1_budget(&world_h2_scope_count[1],4u))
            log_event("d11_scope",p.key,local_slot,word(actor,0x1c),2u);
        valid=0;
    }
    if(!native_local&&(u32)(uptr)actor==world.actor&&world_aug_get_level(AUG_HEALTH)>0u&&
       world_h1_budget(&world_h2_scope_count[2],4u))
        log_event("d11_scope",world_aug_get_weapon_key(),255u,0u,3u);
    if(!world_h2_take_lock())return;
    /* Remote/nonlocal timers cannot consume the receipt. If the same
     * local actor became invalid, cancel immediately; mismatched identity
     * is cleared at the next valid local timer. */
    if(!valid){
        if(world_h2_receipt.valid&&(u32)(uptr)actor==world_h2_receipt.actor)
            world_h2_receipt.valid=0;
        if((u32)(uptr)actor==world_h2_timer_actor){world_h2_timer_actor=0;world_h2_cooldown=0.f;}
        world_h2_drop_lock();return;
    }
    u32 tick=__atomic_add_fetch(&world_h2_tick_serial,1u,__ATOMIC_RELAXED);
    if(world_h2_timer_actor!=(u32)(uptr)actor||world_h2_timer_manager!=(u32)(uptr)p.player_mgr||
       world_h2_timer_key!=p.key||world_h2_timer_epoch!=p.epoch||world_h2_timer_slot!=local_slot||world_h2_timer_revision!=p.revision||world_h2_timer_mode!=p.mode||world_h2_timer_typed!=p.typed||world_h2_timer_item!=p.item){
        world_h2_timer_actor=(u32)(uptr)actor;world_h2_timer_manager=(u32)(uptr)p.player_mgr;
        world_h2_timer_key=p.key;world_h2_timer_epoch=p.epoch;world_h2_timer_slot=local_slot;world_h2_timer_revision=p.revision;world_h2_timer_mode=p.mode;world_h2_timer_typed=p.typed;world_h2_timer_item=p.item;
        world_h2_cooldown=0.f;
    }else if(world_h2_cooldown>0.f){
        world_h2_cooldown-=dt;if(world_h2_cooldown<0.f)world_h2_cooldown=0.f;
    }
    if(!world_h2_receipt.valid){world_h2_drop_lock();return;}
    WH2Receipt r=world_h2_receipt;
    world_h2_receipt.valid=0; /* take once, including rejected receipts */
    float remaining=world_h2_cooldown;
    if(!p.health||r.health!=p.health||r.defense!=p.defense||r.rate!=world_h3_heal_permille(p.health)||
       !r.rate||r.damage>32767u||r.heal!=r.damage*r.rate/1000u||
       r.actor!=(u32)(uptr)actor||r.manager!=(u32)(uptr)p.player_mgr||
       r.key!=p.key||r.epoch!=p.epoch||r.slot!=local_slot||r.revision!=p.revision||r.mode!=p.mode||r.typed!=p.typed||r.item!=p.item||
       tick-r.tick==0u||tick-r.tick>2u||!r.heal){
        world_h2_drop_lock();world_h2_timer_log(&r,0,0,0,2u,dt,remaining);return;
    }
    u32 hp=0,m=0,red=0;
    if(!world_h1_hp_fields(actor,&hp,&m,&red)||hp>=m){
        world_h2_drop_lock();world_h2_timer_log(&r,hp,hp,0,3u,dt,remaining);return;
    }
    if(remaining>0.f){world_h2_drop_lock();world_h2_timer_log(&r,hp,hp,0,1u,dt,remaining);return;}
    u32 passed=r.heal;
    if(passed>m-hp)passed=m-hp;
    if(passed>150u)passed=150u;
    if(!passed||!world_original_h1_positive_hp||
       __atomic_exchange_n(&world_h2_inflight,1u,__ATOMIC_ACQUIRE)){
        world_h2_drop_lock();world_h2_timer_log(&r,hp,hp,0,4u,dt,remaining);return;
    }
    /* 12 native simulation units, nominal .2s at project's 60Hz
     * convention. Do not retry, accumulate or defer through cooldown. */
    world_h2_cooldown=12.f;
    world_h2_drop_lock();
    u32 slot_check=0;
    if(!world_h2_available()||!world_h1_same_player(&p)||!world_h1c_local_slot(&p,&slot_check)||slot_check!=local_slot||
       !world_h1_hp_fields(actor,&hp,&m,&red)||hp>=m){
        __atomic_store_n(&world_h2_inflight,0u,__ATOMIC_RELEASE);
        world_h2_timer_log(&r,hp,hp,0,4u,dt,remaining);return;
    }
    if(passed>m-hp)passed=m-hp;
    /* This is native signed positive HP operation, flags=0, original
     * trampoline already verified by H1. Never call legacy2f0f04. */
    (void)world_original_h1_positive_hp(actor,(int)passed,0u);
    u32 after=hp,max_after,red_after;
    unsigned reason=0u;
    if(!world_h1_same_player(&p)||!world_h1c_local_slot(&p,&slot_check)||slot_check!=local_slot||
       !world_h1_hp_fields(actor,&after,&max_after,&red_after)||
       max_after!=m||after<hp||after-hp!=passed)reason=5u;
    __atomic_store_n(&world_h2_inflight,0u,__ATOMIC_RELEASE);
    world_h2_timer_log(&r,hp,after,passed,reason,dt,remaining);
}

static void world_monster_damage(void *manager,void *attack,void *target,void *point,
                                 void *v1,void *v2,void *part,void *shape)
{
    /* Invalidate any registered-target token immediately, including
     * special/helm paths that will not be observed or credited. */
    WH1C h1c_hit;
    unsigned h1c_valid=world_h1c_begin_hit(attack,target,&h1c_hit,(uptr)__builtin_return_address(0));
    /* GU171350's native type42 path records the real intersection, hurtpart
     * and target, but skips damage, hitstop, sharpness and gauge callbacks.
     * World COL82 is a zero-damage sampler; only its delayed shells hurt.
     * Change the type after native collision filtering, then restore it before
     * returning to that pass. All other attacks retain their native path. */
    /* AFF-C1: same H5 bucket; pre-damage route-1 affinity inputs only.
     * c1_aff: kind | validity<<8, weapon key, signed +0x90, raw +0x92.
     * Validity bit0/1 = respective field read. c1_skip: unchanged A2 rejection. */
    if(attack&&target){
        unsigned hit_kind=world_diag_hit_kind(attack);
        if(hit_kind!=0u){
            /* E2 split the same 64-row cap by element level, 16 x 4.
             * Each phase remains distinguishable; no expanded log budget. */
            static struct { u32 wkey; unsigned kind, level, affinity_level, cnt; } d1_md_buckets[16];
            u32 wkey=world_aug_get_weapon_key(),elv=world_aug_get_level(AUG_ELEMENT);
            u32 alv=world_aff_c4_consumer_level();
            int b=-1;
            for(int i=0;i<16;++i){
                if(d1_md_buckets[i].kind==hit_kind&&d1_md_buckets[i].wkey==wkey&&d1_md_buckets[i].level==elv&&d1_md_buckets[i].affinity_level==alv){b=i;break;}
                if(d1_md_buckets[i].kind==0u&&b<0)b=i;
            }
            if(b>=0&&d1_md_buckets[b].cnt<4u){
                if(d1_md_buckets[b].kind==0u){
                    d1_md_buckets[b].wkey=wkey;
                    d1_md_buckets[b].kind=hit_kind;
                    d1_md_buckets[b].level=elv;
                    d1_md_buckets[b].affinity_level=alv;
                }
                ++d1_md_buckets[b].cnt;
                u32 w4c=word(attack,0x4c);
                u32 w50=word(attack,0x50);
                /* AFF-C1: preserve H5 A2 gate and d9_elemhit eligibility.
                 * 173f04/1770b4 call 17885c with this collider in r1;
                 * 178868 tests +0x32 bit1 before reading affinity fields.
                 * This observes input fields, not a measured crit outcome. */
                enum {
                    ATK_SKIP_KIND=1, ATK_SKIP_ALIGNMENT=2, ATK_SKIP_WEAPON=3,
                    ATK_SKIP_PRIMARY_HELM=4, ATK_SKIP_TYPE42=5, ATK_SKIP_ROUTE=6
                };
                u32 reject=0u, reject_value=0u;
                if(hit_kind!=1u && hit_kind!=3u){
                    reject=ATK_SKIP_KIND;
                }else if(((uptr)attack&3u)!=0u){
                    reject=ATK_SKIP_ALIGNMENT;
                }else if((wkey>>16)!=0x0eu){
                    reject=ATK_SKIP_WEAPON;
                }else if(hit_kind==3u && (world.move==W_DOWN || world.move==W_LAND)){
                    reject=ATK_SKIP_PRIMARY_HELM;
                }else{
                    unsigned type=byte(attack,0x3a);
                    unsigned route=byte(attack,0x6d);
                    if(type==0x42u){
                        reject=ATK_SKIP_TYPE42;
                        reject_value=type;
                    }else if(route!=1u){
                        reject=ATK_SKIP_ROUTE;
                        reject_value=route;
                    }else{
                        unsigned validity=0u;
                        int affinity=0;
                        unsigned roll=0u;
                        unsigned instance=0u;
                        if(byte(attack,0x32)&2u){
                            instance=world_aff_c3_consumer_meta(attack,wkey);
                            validity=1u;
                            affinity=(int)(int16_t)u16(attack,0x90);
                            if(affinity!=0){
                                validity|=2u;
                                roll=u16(attack,0x92);
                            }
                        }
                        if(instance!=0u&&world_aff_c3_consumer_meta(attack,wkey)!=instance)instance=0u;
                        log_event("c1_aff",hit_kind|(validity<<8)|instance,wkey,(u32)affinity,roll);
                    }
                }
                if(reject!=0u)log_event("c1_skip",hit_kind,wkey,reject,reject_value);
                /* E2 same budget, per level. F0 bits24..27 element LV;
                 * independent consumer observation, not same producer call. */
                if(!reject)log_event("d9_elemhit",(hit_kind&0xFFu)|(((u32)(world_hit&0xFFFF))<<8)|
                    ((elv&15u)<<24)|((w4c!=0u)<<31),wkey,word(attack,0x48),w50&0xffffu);
            }
        }
    }
    unsigned buffed=world_aug_is_active()&&world_owns_lifesteal_hit(attack);
#if !WORLD_AUG_HEALTH_REGEN_ENABLED
    world_aug_ls_target=0;
    world_aug_ls_hp_before=0;
#endif
    if(buffed&&target&&world_aug_ls_target==target){
        unsigned cur_hp=word(target,0x17b0);
        if(cur_hp<world_aug_ls_hp_before)
            world_aug_ls_check_hp(world_aug_ls_hp_before,cur_hp,1u);
        world_aug_ls_target=0;
        world_aug_ls_hp_before=0;
    }
    unsigned ls_hp_before=(buffed&&target)?word(target,0x17b0):0u;
    if(buffed)world_aug_apply_buffs(attack,target,v2);
    {
        static unsigned aug_md_dbg;
        if(aug_md_dbg<15u){
            ++aug_md_dbg;
            log_event("aug_md_dbg",(u32)(uptr)attack,world.actor+0x3020u,
                (buffed<<8)|world_aug_buffed,
                ((unsigned)world_aug_crit_saved<<24)|((unsigned)world_aug_bonus_affinity()<<16)|
                (unsigned)world_aug_bonus_element_true());
        }
    }
    if(!world_primary_helm(attack)){
        world_original_monster_damage(manager,attack,target,point,v1,v2,part,shape);
        if(h1c_valid)world_h1c_emit(&h1c_hit);
        world_h2_end_hit(&h1c_hit);
        if(buffed){
            world_aug_restore_buffs(attack,target,v2);
            world_aug_ls_finish(target,ls_hp_before,attack);
        }
        return;
    }
    unsigned type=byte(attack,0x3a);
    *(unsigned char *)((uptr)attack+0x3a)=0x42;
    ((WMonsterDamage)(main_base+0x171350))(manager,attack,target,point,v1,v2,part);
    *(unsigned char *)((uptr)attack+0x3a)=(unsigned char)type;
    if(buffed){
        world_aug_restore_buffs(attack,target,v2);
        world_aug_ls_finish(target,ls_hp_before,attack);
    }
    world_h2_end_hit(&h1c_hit);
}
static void (*world_original_shell_position)(void *);
static void world_shell_position(void *shell)
{
    for(unsigned i=0;i<32;++i){
        WShellPosition *p=world_shell_positions+i;
        if(p->shell==(u32)(uptr)shell&&p->request==word(shell,0x136c)&&world_elapsed<=p->until){
            for(unsigned k=0;k<3;++k)set_real(shell,0x40+4*k,p->point[k]);
            return;
        }
    }
    world_original_shell_position(shell);
}
static void *world_monster(unsigned uid)
{
    void *manager=(void *)(uptr)*(u32 *)(main_base+0x1851fe0);
    return manager?((void *(*)(void *,u32))(main_base+0x5ceb4))(manager,uid):0;
}
static const float *world_bone(void *a,int bone)
{
    if(!a)return 0;
    uptr *vt=*(uptr **)a;
    return ((const float *(*)(void *,int))vt[(bone<0?0x54:0xd0)/4])(a,bone);
}
static const float *world_raw_bone(void *a,unsigned bone)
{
    unsigned count=word(a,0x490);uptr records=word(a,0x494);
    /* Native53aad8 resolves function IDs through498 into160-byte records494;
     * the posed matrix begins at record10.490 is the allocated record count. */
    return records&&count<=256&&bone<count?(const float *)(records+160*bone+0x10):0;
}
/* Source equipment helper47 is a child of left-hand function12, rather
 * than the hand origin itself. Samples use the same source local
 * coordinates as the real weapon attachment controller. */
#if ML_WORLD_FX_PROBE || ML_WORLD_AUDIO_PROBE || ML_WORLD_PRESENTATION
static unsigned world_joint47(void *a,float *out)
{
    unsigned motion=u16(a,MOTION);float frame=real(a,FRAME);
    const MLAttachmentClip *clip=0;
    for(unsigned i=0;i<sizeof(ml_attachment_clips)/sizeof(*clip);++i)
        if(motion==0x500+ml_attachment_clips[i].slot){clip=ml_attachment_clips+i;break;}
    if(!clip||!(frame>=0&&frame<10000))return 0;
    unsigned n=(unsigned)frame;if(n>=clip->frames)n=clip->frames-1;
    unsigned next=n+1<clip->frames?n+1:n;float f=frame-(float)n;if(f>1)f=1;
    const float *x=ml_attachment_samples[clip->offset+n]+7,*y=ml_attachment_samples[clip->offset+next]+7;
    const float *m=world_bone(a,12);if(!m)return 0;
    float p[3];for(unsigned k=0;k<3;++k)p[k]=x[k]+(y[k]-x[k])*f;
    for(unsigned k=0;k<3;++k)out[k]=m[12+k]+m[k]*p[0]+m[4+k]*p[1]+m[8+k]*p[2];
    return 1;
}
#endif
static int world_nearest_bone(void *target,const void *a)
{
    float nearest=1.0e30f;int bone=-1;
    unsigned count=word(target,0x490);if(count>256)return -1;
    for(unsigned i=0;i<count;++i){
        const float *m=world_raw_bone(target,i);if(!m)break;
        float d=0;for(unsigned k=0;k<3;++k){float v=m[12+k]-real(a,0x40+4*k);d+=v*v;}
        if(d<nearest){nearest=d;bone=(int)i;}
    }
    return bone;
}
static unsigned world_inverse(const float *m,const float *p,float *out)
{
    float x=p[0]-m[12],y=p[1]-m[13],z=p[2]-m[14];
    float a=m[0],b=m[4],c=m[8],d=m[1],e=m[5],f=m[9],g=m[2],h=m[6],i=m[10];
    float det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
    if(!(det>0.000001f||det<-.000001f))return 0;
    out[0]=((e*i-f*h)*x+(c*h-b*i)*y+(b*f-c*e)*z)/det;
    out[1]=((f*g-d*i)*x+(a*i-c*g)*y+(c*d-a*f)*z)/det;
    out[2]=((d*h-e*g)*x+(b*g-a*h)*y+(a*e-b*d)*z)/det;
    for(unsigned j=0;j<3;++j)if(!(out[j]>-1000000&&out[j]<1000000))return 0;
    return 1;
}
static void world_follow_clear(void)
{
    for(unsigned i=0;i<8;++i){world_follow[i].live=0;world_follow[i].remaining=0;}
#if ML_WORLD_PRESENTATION
    for(unsigned i=0;i<32;++i)world_shell_positions[i]=(WShellPosition){0};
#endif
    world_helm_tier=0;
    world_helm_count=world_helm_emitted=0;
    for(unsigned i=0;i<10;++i)world_primary_cooldown[i].target=0;
}
static void world_follow_capture(void *a)
{
    unsigned helm=world.move==W_DOWN||world.move==W_LAND;
    if((helm&&world_helm_count>=7)||(!helm&&world.move!=W_BIG)||!world_contact(a))return;
    /* A no-color Iai still records the hit target for its camera, although
     * it has no delayed damage shell. */
    unsigned tier=helm?world_helm_tier:world.rank;if((helm&&!tier)||tier>3)return;
    void *target=(void *)(uptr)word(a,0x30d0);void *part=(void *)(uptr)word(a,0x30cc);
    void *data=(void *)(uptr)word(target,0x1428);unsigned uid=byte(data,0x1b5);
    if(world_monster(uid)!=target||byte(target,AREA)!=world.epoch)return;
    int bone=(int16_t)u16(part,0);if(bone==255)bone=-1;
    if(helm){
        int other=(int16_t)u16(part,2);if(other==255)other=-1;
        const float *m1=world_bone(target,bone),*m2=world_bone(target,other);
        if(m1&&m2){
            float d1=0,d2=0;
            for(unsigned k=0;k<3;++k){float p=real(a,0x3040+4*k),x=m1[12+k]-p,y=m2[12+k]-p;d1+=x*x;d2+=y*y;}
            if(d2<d1)bone=other;
        }
    }
    if(!helm)bone=world_nearest_bone(target,a);
    const float *matrix=helm?world_bone(target,bone):bone<0?0:world_raw_bone(target,(unsigned)bone);
    float point[3];if(!matrix)return;
    if(helm){if(!world_inverse(matrix,(const float *)((uptr)a+0x3040),point))return;}
    else for(unsigned k=0;k<3;++k)point[k]=real(a,0x3040+4*k)-matrix[12+k];
    /* Source big Iai owns one pending record2cf0, overwritten by a subsequent
     * genuine contact. It does not emit one additional shell per target. */
    WFollow *job=world_follow+(helm?world_helm_count:7);
    /* Source2122682 rejects a still-positive slot.21226fc/212272a copies
     * the previous slot's remaining timer, which freezes once it crosses0.
     * An absolute deadline would continue ageing after emission and therefore
     * mis-time a later blade contact following fallback shells. */
    if(helm&&job->remaining>0)return;
    float remaining=helm?(world_helm_count?world_follow[world_helm_count-1].remaining+.05f:.4f):.5f;
    *job=(WFollow){.live=1,.target=(u32)(uptr)target,.uid=uid,.area=world.epoch,.tier=tier,
        .kind=helm?1:(world.counter_success||world_counter_seen)?3:2,.bone=bone,
        .point={point[0],point[1],point[2]},.remaining=remaining,.age=world_elapsed,.emitted=helm?world_helm_count:0};
    if(helm){
        #if ML_WORLD_PRESENTATION
        if(!world_helm_count){
            for(unsigned k=0;k<3;++k)world_helm_sound_point[k]=real(a,0x3040+4*k);
            world_audio_blade(a,world_helm_sound_point);
        }
#endif
        ++world_helm_count;
        for(unsigned i=0;i<10;++i)if(!world_primary_cooldown[i].target||world_primary_cooldown[i].target==(u32)(uptr)target){
            world_primary_cooldown[i]=(WPrimaryCooldown){(u32)(uptr)target,world_elapsed+1.5f/60};break;
        }
        log_event("world_helm_primary",(u32)(uptr)a,world_helm_count,(u32)(uptr)target,(u32)real(a,FRAME));
        log_event("world_helm_clock",(u32)(uptr)a,world_helm_count,(u32)(world_elapsed*1000),(u32)real(a,FRAME));
    }
    log_event("world_follow_capture",(u32)(uptr)a,job->kind,tier,uid);
}
#if ML_WORLD_PRESENTATION
static void world_audio_iai_contact(void *a,const float *point,unsigned phase);
static void world_audio_hit_contact(void *a,const float *point);
static void world_iai_impact(void *a,const float *point,unsigned phase)
{
    world_sfx_emit(a,point,0x3fd5);
    world_audio_iai_contact(a,point,phase);
}
#endif
/* Lifesteal hit ownership: the player's own long sword collider OR one of the
 * delayed World shells (helm breaker / big Iai) emitted by world_burst. This
 * excludes palico, barrel, thrown item, status-tick and mount-knife attacks. */
/* DIAG1.1 read-only hit classification:
 *   1 = player direct collider (world.actor + 0x3020) only
 *   2 = owned weapon blade collider (world_owns_weapon_hit) only
 *   3 = both direct player collider and owned weapon blade
 *   4 = delayed shell (helm breaker / big Iai)
 *   0 = none / other
 */
static unsigned world_diag_hit_kind(void *attack)
{
    if(!attack||!world.actor)return 0u;
    unsigned direct=((u32)(uptr)attack==(world.actor+0x3020u))?1u:0u;
    unsigned owned=world_owns_weapon_hit(attack)?2u:0u;
    if(direct||owned)return direct|owned;
    for(unsigned i=0;i<32;++i){
        const WShellPosition *p=world_shell_positions+i;
        if(p->shell&&p->shell+0x13a8==(u32)(uptr)attack&&p->until>=world_elapsed)
            return 4u;
    }
    return 0u;
}
static unsigned world_owns_lifesteal_hit(void *attack)
{
    if(!attack||!world.actor)return 0;
    if((u32)(uptr)attack==(world.actor+0x3020u))return 1;
    if(world_owns_weapon_hit(attack))return 1;
    for(unsigned i=0;i<32;++i){
        const WShellPosition *p=world_shell_positions+i;
        if(p->shell&&p->shell+0x13a8==(u32)(uptr)attack&&p->until>=world_elapsed)
            return 1;
    }
    return 0;
}
static u32 world_monster_query(void *manager,void *attack,void *target)
{
    unsigned own=world_owns_weapon_hit(attack);
    unsigned helm=own&&(world.move==W_DOWN||world.move==W_LAND);
    if(helm){
        if(world_helm_count>=7)return 0;
        for(unsigned i=0;i<10;++i)if(world_primary_cooldown[i].target==(u32)(uptr)target&&world_elapsed<world_primary_cooldown[i].next)return 0;
    }
    /* Lifesteal: the query resolves the hit and applies the final HP deduction
     * synchronously, so the HP delta at 0x17b0 is the true damage dealt. */
    unsigned lifesteal=WORLD_AUG_HEALTH_REGEN_ENABLED&&world_aug_is_active()&&world_owns_lifesteal_hit(attack)&&target;
    unsigned hp_before=lifesteal?word(target,0x17b0):0;
#if ML_WORLD_PRESENTATION
    WShellPosition *pending=0;
    if(!own && world.actor && target){
        for(unsigned i=0;i<32;++i){
            WShellPosition *p=world_shell_positions+i;
            if(!p->helm_impact||p->shell+0x13a8!=(u32)(uptr)attack||p->until<world_elapsed)continue;
            void *shell=(void *)(uptr)p->shell;
            if(p->request!=word(shell,0x136c))continue;
            pending=p;
            break;
        }
    }
    u32 shell_hp_before=pending&&pending->helm_impact==1?word(target,0x17b0):0;
#endif
    u32 result=world_original_monster_query(manager,attack,target);
    (void)lifesteal;
    (void)hp_before;
#if ML_WORLD_PRESENTATION
    if(pending && byte(attack,0xb4)==1 && word(attack,0xb0)==(u32)(uptr)target){
        if(pending->helm_impact==1)
            log_event("world_shell_hp",pending->shell,(u32)(uptr)target,shell_hp_before,word(target,0x17b0));
        const float *contact=(const float *)((uptr)attack+0x20);
        if(pending->helm)world_helm_impact((void *)(uptr)world.actor,contact);
        else {
            world_iai_impact((void *)(uptr)world.actor,contact,2);
            log_event("world_iai_hit_fx",2,(uptr)target,pending->shell,pending->request);
        }
        pending->helm_impact=0;
        log_event("world_helm_fx_contact",world.actor,pending->shell,(u32)(uptr)target,pending->request);
    }
#endif
#if ML_WORLD_PRESENTATION
    if((own||(world.actor&&(u32)(uptr)attack==world.actor+0x3020u))&&
       world.move!=W_BIG&&byte(attack,0xb4)==1&&word(attack,0xb0)==(u32)(uptr)target)
        world_audio_hit_contact((void *)(uptr)world.actor,(const float *)((uptr)attack+0x20));
    if(own&&world.move==W_BIG&&byte(attack,0xb4)==1&&word(attack,0xb0)==(u32)(uptr)target){
        world_iai_contact=1;
        world_iai_impact((void *)(uptr)world.actor,(const float *)((uptr)attack+0x20),1);
        log_event("world_iai_hit_fx",1,(uptr)target,world_attack_id,(unsigned)real((void *)(uptr)world.actor,FRAME));
    }
#endif
    /* Query returns once per actual target, unlike polling the last-contact
     * field next update. The native pass owns every intersection and callback. */
    if((helm||world.move==W_BIG)&&own&&byte(attack,0xb4)==1&&
       word(attack,0xb0)==(u32)(uptr)target)
        world_follow_capture((void *)(uptr)world.actor);
    return result;
}
static unsigned world_burst(void *a,WFollow *job,const float *point)
{
    /* GU can deliver another blade contact after a tail fallback has already
     * emitted on a long frame. Remaining<=0 is not an unused slot: retain
     * a per-Helm ordinal ledger so that contact cannot emit the same segment
     * again. Reset only for a new Helm or ownership teardown. */
    if(job->kind==1&&(world_helm_emitted&(1u<<job->emitted))){
        log_event("world_helm_duplicate_suppressed",(u32)(uptr)a,job->emitted,world_helm_count,world_helm_emitted);
        return 0;
    }
    /*2122234 and21255f5 select the last shell for ordinal6, for genuine
     * and fallback contacts alike. Its source COL part multiplier is3.0,
     * versus0.9 for earlier shells; physical/elemental values stay equal. */
    unsigned source=(job->kind==1?(job->emitted==6?1020:1000):1010)+job->tier,hit=0,shape=0;
    for(unsigned i=0;i<sizeof(world_hits)/sizeof(*world_hits);++i)
        if(world_hits[i].source==source){hit=world_hits[i].hit;shape=world_hits[i].shape;break;}
    if(!hit)return 0;
    void *manager=(void *)(uptr)*(u32 *)(main_base+0x1892550);if(!manager)return 0;
    unsigned char *r=((void *(*)(u32,u32))(main_base+0x474204))(0x30,0x10);if(!r)return 0;
    for(unsigned i=0;i<0x30;++i)r[i]=0;
    put(r,0,main_base+0x1760e2c);put(r,4,45);put(r,12,(u32)(uptr)a);
    for(unsigned i=0;i<3;++i)set_real(r,16+4*i,point[i]);
    *(uint16_t *)(r+32)=job->uid;*(uint16_t *)(r+34)=255;
    void *shell=((void *(*)(void *,void *,u32))(main_base+0x48c4f0))(manager,r,0);
    if(!shell)return 0;
    if(job->kind==1)world_helm_emitted|=1u<<job->emitted;
    /* World21253a6 starts regeneration with the first emitted shell, rather
     * than the earlier zero-damage blade contact. */
    if(job->kind==1&&job->emitted==0)world_helm_regen=job->tier==3?15:10;
    /* World resolves the delayed contact point at emission. Sakura normally
     * follows its target bone every frame (474674), so intercept that updater
     * only for these owned shells and retain the emitted World position. */
    for(unsigned i=0;i<32;++i)if(!world_shell_positions[i].shell||world_shell_positions[i].until<world_elapsed){
        world_shell_positions[i]=(WShellPosition){.shell=(u32)(uptr)shell,.request=word(shell,0x136c),.helm_impact=job->kind==1?1:2,.helm=job->kind==1,
            .until=world_elapsed+.6f,.point={point[0],point[1],point[2]}};break;
    }
    /* Native674404 uses byte7 as started and byte6 as burst count. 255
     * suppresses the Sakura repeat branch; each World job owns one contact.
     * 1378 is elapsed age, not remaining life: advancing it kills the shell. */
    *(unsigned char *)((uptr)shell+6)=255;*(unsigned char *)((uptr)shell+7)=1;
    void *collider=(void *)((uptr)shell+0x13a8);
    ((void (*)(void *,void *,void *,u32,u32,u32))(main_base+0x2b7520))(a,shell,collider,1,hit,0);
    put(collider,0x88,shape);
    /* Native3798cc skips hit visuals for effect ID0. Both source Helm and
     * delayed Iai SHLPs bind EPV2006/0; Sakura45 would duplicate that flash. */
#if ML_WORLD_PRESENTATION
    if(job->kind!=1)*(uint16_t *)((uptr)collider+0x52)=0;
#endif
    /* Both source delayed shell SHLPs live for0.5s. A3-frame shortcut could
     * expire before the collision pass on a slow frame; native attack IDs
     * already prevent repeat damage to the same target. */
    set_real(collider,0x5c,0);set_real(collider,0x60,30);
    put(collider,0x30,word(collider,0x30)|0x08000000u);
    if(job->kind==3)set_real(collider,0x98,real(collider,0x98)*1.3f);
    typedef float (__attribute__((pcs("aapcs-vfp"))) *ShellFloat)(void *,u32);
    float lifetime=((ShellFloat)(main_base+0x4a2ed0))(shell,0);
    set_real(shell,0x1378,lifetime>30?lifetime-30:0);
#if ML_WORLD_PRESENTATION
    if(job->kind!=1)world_iai_slash(a);
#endif
    log_event("world_burst",(u32)(uptr)a,source,job->emitted,(u32)(uptr)shell);
    return 1;
}
static void world_follow_tick(void *a,float dt)
{
    world_elapsed+=dt;
    /* Advance only jobs that existed at the start of this simulation step. */
    for(unsigned i=0;i<8;++i)
        if(world_follow[i].live)world_follow[i].remaining-=dt;
    for(unsigned i=0;i<8;++i){
        WFollow *job=world_follow+i;if(!job->live)continue;
        /* Source2125860 retains a pending Iai shell only in action0x66.
         * An already emitted shell owns its lifetime independently. */
        if(job->kind!=1&&(world.move!=W_BIG||u16(a,STATE)!=16||u16(a,ACTION)!=w_action(W_BIG))){job->live=0;continue;}
        void *target=world_monster(job->uid);
        if(job->area!=byte(a,AREA)||(u32)(uptr)target!=job->target||
           byte(target,AREA)!=job->area||world_elapsed-job->age>3){job->live=0;continue;}
        if(job->remaining<=0){
            const float *m=job->kind==1?world_bone(target,job->bone):world_raw_bone(target,(unsigned)job->bone);
            if(!m){job->live=0;continue;}
            float point[3];for(unsigned k=0;k<3;++k)
                point[k]=job->kind==1?m[k]*job->point[0]+m[4+k]*job->point[1]+m[8+k]*job->point[2]+m[12+k]:m[12+k]+job->point[k];
            /* Carry the last sampled contact forward at one hit per 50 ms.
             * Include the current tick's overshoot to avoid frame-rate drift. */
            if(job->kind==1&&i+1==world_helm_count&&world_helm_count<7){
                for(unsigned j=world_helm_count;j<7;++j)if(!world_follow[j].live){
                    world_follow[j]=*job;world_follow[j].emitted=j;
                    world_follow[j].remaining=job->remaining+.05f*(float)(j-i);
                }
            }
            if(job->tier)world_burst(a,job,point);
            job->live=0;
        }
    }
}
