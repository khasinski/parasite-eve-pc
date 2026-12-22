/* Computers in a room by the game's rules (pe_re_computer.h). RE-Play's own code, written to match how
 * RE2's computers behave (PC_EVENT.C and PC_SYS.C as reference); the words are RE-Play's. */

#include "pe_re_computer.h"

#include <stdio.h>
#include <string.h>

/* ---- RE2 ----
 * A computer zone (Sce_Windows) keeps its window number as data[2] * 16 + data[0]; the number's low two
 * bits pick the computer (0 the door lock service, 1 the lab's staff registry, others none) and the
 * rest the camera it shows. */
#define RE2_COMMON 4                       /* SaveData.Common_flg */
#define RE2_STATUS 1                       /* G.Status_flg, read as a script flag word (bit 31 - n) */
#define RE2_BLUE_CARD 0x35
#define RE2_HALL_DOORS_RELEASED 0x46
#define RE2_GUEST_REGISTERED 0x5B          /* Common flag the lab's scripts read */
#define RE2_GUEST_PENDING (31 - 9)         /* STAT_GUEST_REG: a guest's fingerprint still to register */
#define RE2_NAME_MAX 8

/* The door lock service: releases the hall's side doors with the Blue Card, taking the card. */
static PeReComputer re2_door_lock(PeReSession *s, int use) {
    if (pe_re_flag(&s->progress.flags, RE2_COMMON, RE2_HALL_DOORS_RELEASED)) {
        snprintf(s->said, sizeof s->said, "Door lock service: the hall's side doors are released.");
        return PE_RE_COMPUTER_SAID;
    }
    if (!pe_re_has(&s->progress, RE2_BLUE_CARD)) {
        snprintf(s->said, sizeof s->said, "Door lock service: the hall's side doors are locked. A card key releases them.");
        return PE_RE_COMPUTER_SAID;
    }
    if (!use) {
        snprintf(s->said, sizeof s->said, "Use the Blue Card?");
        return PE_RE_COMPUTER_ASK;
    }
    pe_re_flag_set(&s->progress.flags, RE2_COMMON, RE2_HALL_DOORS_RELEASED, 1);
    pe_re_lose(&s->progress, RE2_BLUE_CARD, 0);
    snprintf(s->said, sizeof s->said, "Door lock service: the hall's side doors are released.");
    return PE_RE_COMPUTER_DONE;
}

/* The lab's staff registry: a user name of up to 8 letters. Only GUEST is known; it asks for a
 * fingerprint and marks the guest as registering (the lab's scripts go on from the Common flag). The
 * next time, with a guest still registering, it finishes: the guest is registered for a day. A wrong
 * name asks again; backing out leaves it as it was. */
static PeReComputer re2_staff_registry(PeReSession *s, const char *typed) {
    if (pe_re_flag(&s->progress.flags, RE2_STATUS, RE2_GUEST_PENDING)) {
        pe_re_flag_set(&s->progress.flags, RE2_STATUS, RE2_GUEST_PENDING, 0);
        snprintf(s->said, sizeof s->said, "Please wait... Registration complete. A guest registration lasts 24 hours.");
        return PE_RE_COMPUTER_SAID;
    }
    s->type_max = RE2_NAME_MAX;
    if (!typed) {
        snprintf(s->said, sizeof s->said, "Umbrella lab staff registry. Enter your user name.");
        return PE_RE_COMPUTER_TYPE;
    }
    if (strcmp(typed, "GUEST")) {
        snprintf(s->said, sizeof s->said, "That name isn't in the researcher database. Enter your user name.");
        return PE_RE_COMPUTER_TYPE;
    }
    pe_re_flag_set(&s->progress.flags, RE2_STATUS, RE2_GUEST_PENDING, 1);
    pe_re_flag_set(&s->progress.flags, RE2_COMMON, RE2_GUEST_REGISTERED, 1);
    s->type_max = 0;
    snprintf(s->said, sizeof s->said, "Register your fingerprint.");
    return PE_RE_COMPUTER_DONE;
}

static PeReComputer re2_run(PeReSession *s, const uint8_t data[6], int use, const char *typed) {
    switch (data[0] & 3) {
    case 0: return re2_door_lock(s, use);
    case 1: return re2_staff_registry(s, typed);
    default:
        snprintf(s->said, sizeof s->said, "The computer doesn't respond.");
        return PE_RE_COMPUTER_SAID;
    }
}

static const PeReComputerRules k_re2 = { "re2", re2_run };
static const PeReComputerRules *const k_rules[] = { &k_re2 };

const PeReComputerRules *pe_re_computer_rules(const char *game) {
    if (!game) return NULL;
    for (size_t i = 0; i < sizeof k_rules / sizeof *k_rules; i++)
        if (!strcmp(k_rules[i]->game, game)) return k_rules[i];
    return NULL;
}
