/* Project original typed combat-HP admission; not a frame refill. */
#ifndef PE1_HP_LOSS_HOOK_H
#define PE1_HP_LOSS_HOOK_H
#include "pe_hooks.h"
static inline int Pe_FilterCombatHpLossFrom(const void *actor,int hp,int loss,unsigned source,const void *attacker){
    if(hp>0&&loss>0){PeHookHpLoss query={actor,hp,&loss,source,attacker};PE_HOOK(PE_HOOK_HP_LOSS,&query);}
    return loss;
}
static inline int Pe_FilterCombatHpLoss(const void *actor,int hp,int loss,unsigned source){
    return Pe_FilterCombatHpLossFrom(actor,hp,loss,source,0);
}
#endif
