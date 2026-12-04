/* Import planner (pe1/card_plan.h). */
#include "pe1/card_plan.h"

#include <stdio.h>
#include <string.h>

#define PREFIX_LENGTH 12

uint64_t CardPlan_Hash(const uint8_t block[CARD_BLOCK_SIZE]) {
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < CARD_BLOCK_SIZE; ++i) { h ^= block[i]; h *= 1099511628211ull; }
    return h;
}

int CardPlan_NoteExisting(CardSlots *slots, const CardProfile *profile, int card,
                          const char *name, const uint8_t block[CARD_BLOCK_SIZE]) {
    if (card < 0 || card >= CARD_PORTS || !name || strlen(name) < CARD_NAME_LENGTH ||
        strncmp(name, profile->prefix, PREFIX_LENGTH) || name[19] < 'A' || name[19] > 'O')
        return 0;
    int letter = name[19] - 'A';
    slots->used[card][letter] = 1;
    slots->hash[card][letter] = block ? CardPlan_Hash(block) : 0;
    return 1;
}

/* The cards to try, in order. */
static int cards_to_try(const CardChoices *choices, int order[CARD_PORTS]) {
    int card = choices ? choices->card : -1;
    if (card == 0 || card == 1) { order[0] = card; return 1; }
    order[0] = 0;
    order[1] = 1;
    return 2;
}

const char *CardPlan_NoteText(unsigned note) {
    switch (note) {
    case CARD_NOTE_DIRECTORY: return "The card's directory was damaged; the save itself checked out";
    }
    return "";
}

static void place(CardPlan *plan, CardSlots *slots, const CardProfile *profile,
                  const CardCandidate *candidates, CardPlanItem *item, int card, int letter) {
    const CardCandidate *c = &candidates[item->candidate];
    char style = c->name[0] && c->name[18] == '1' ? '1' : '0';
    item->card = card;
    item->letter = letter;
    snprintf(item->target, sizeof(item->target), "%s000000%c%c", profile->prefix, style, 'A' + letter);
    slots->used[card][letter] = 1;
    slots->hash[card][letter] = CardPlan_Hash(c->block);
    plan->imports++;
}

void CardPlan_Make(const CardProfile *profile, const CardCandidate *candidates, int n,
                   const CardSlots *now, const CardChoices *choices, CardPlan *plan) {
    CardSlots slots;
    int order[CARD_PORTS], tries = cards_to_try(choices, order);
    memset(plan, 0, sizeof(*plan));
    if (now) slots = *now; else memset(&slots, 0, sizeof(slots));
    if (n > CARD_PLAN_MAX) n = CARD_PLAN_MAX;

    /* Verdicts, unticked rows and saves already there (on a card, or earlier in this source). */
    for (int i = 0; i < n; ++i) {
        const CardCandidate *c = &candidates[i];
        CardPlanItem *item = &plan->items[plan->count++];
        item->candidate = i;
        item->card = item->letter = -1;
        item->verdict = CardProfile_Check(profile, c);
        if (item->verdict != CARD_OK) continue;
        if (!c->frame_ok) item->notes |= CARD_NOTE_DIRECTORY;
        if (choices && choices->take && !choices->take[i]) { item->verdict = CARD_SKIPPED; continue; }
        uint64_t hash = CardPlan_Hash(c->block);
        for (int card = 0; card < CARD_PORTS && item->verdict == CARD_OK; ++card)
            for (int letter = 0; letter < CARD_SLOTS; ++letter)
                if (slots.used[card][letter] && slots.hash[card][letter] == hash) {
                    item->verdict = CARD_ALREADY_THERE;
                    item->card = card;
                    item->letter = letter;
                    break;
                }
        for (int j = 0; j < i && item->verdict == CARD_OK; ++j)
            if (plan->items[j].verdict == CARD_OK && CardPlan_Hash(candidates[j].block) == hash) {
                item->verdict = CARD_ALREADY_THERE;   /* placed below; its slot is filled in then */
                item->candidate = i;
                item->card = -2 - j;
            }
    }

    /* First every save that can keep its own letter on the first card with room (saves don't
     * spill onto Card 2 just to keep a letter), so one taken letter doesn't shift every save
     * after it. */
    for (int i = 0; i < plan->count; ++i) {
        CardPlanItem *item = &plan->items[i];
        const char *name = candidates[i].name;
        if (item->verdict != CARD_OK || !candidates[i].frame_ok || !name[0] || name[19] < 'A' ||
            name[19] > 'O') continue;
        for (int t = 0; t < tries; ++t) {
            int room = 0;
            for (int letter = 0; letter < CARD_SLOTS; ++letter) room |= !slots.used[order[t]][letter];
            if (!room) continue;
            if (!slots.used[order[t]][name[19] - 'A'])
                place(plan, &slots, profile, candidates, item, order[t], name[19] - 'A');
            break;
        }
    }
    /* Then the rest take the first free letter, Card 1 before Card 2. */
    for (int i = 0; i < plan->count; ++i) {
        CardPlanItem *item = &plan->items[i];
        if (item->verdict != CARD_OK || item->card >= 0) continue;
        for (int t = 0; t < tries && item->card < 0; ++t)
            for (int letter = 0; letter < CARD_SLOTS && item->card < 0; ++letter)
                if (!slots.used[order[t]][letter]) place(plan, &slots, profile, candidates, item, order[t], letter);
        if (item->card < 0) item->verdict = CARD_NO_ROOM;
    }
    /* A repeat within the source points at where its first copy went. */
    for (int i = 0; i < plan->count; ++i) {
        CardPlanItem *item = &plan->items[i];
        if (item->verdict == CARD_ALREADY_THERE && item->card <= -2) {
            const CardPlanItem *first = &plan->items[-2 - item->card];
            item->card = first->card;
            item->letter = first->letter;
            if (first->verdict != CARD_OK) item->verdict = first->verdict;   /* no room for either */
        }
    }
}
