#ifndef PE_SERVICES_H
#define PE_SERVICES_H

/* Optional compatibility query; consumers never include a concrete mod. */
typedef struct PeBattleActionPolicyApi { int (*partial_actions)(void); } PeBattleActionPolicyApi;

/* The services mods offer each other (pe_service_publish / pe_service_get), in one neutral
 * place so no mod includes another mod's headers. A service is a versioned table of functions;
 * a mod that doesn't find one carries on without it.
 *
 *   "junk"      v1  pe_economy  the Junk counter
 *   "catalog"   v1  pe_catalog   armor effects unlocked in the Mod Catalog
 *   "keys"      v1  pe_qol      the key item pocket
 *   "stacks"    v1  pe_stacks   stack counts and stack-aware add/take for bag and crate
 *   "wardrobe"  v1  pe_wardrobe    costumes that can be worn now (for shops such as Wayne's)
 *   "bestiary"  v1  pe_collection  register creatures, map enemies to them, unlock entries
 *   "costumes"  v1  pe_wardrobe    register costumes (the game's outfits or a mod's own models)
 *   "costume_rules" v1 pe_economy  whether costumes must be unlocked before they are worn
 *   "wallet"    v1  pe_economy  battle rewards' fields in the Junk record (bridge findings D10)
 *   "rebuild"   v1  pe_catalog  dismantled gear to buy back (Wayne's Workshop)
 *   "phonecalls" v1 pe_phone    calls Aya can make after saving at a phone (call packs)
 *   "bp"        v1  pe_bp       BP upgrades: ranks, quotes, checked purchases, pauses (preview)
 *   "re_play"   v1  pe_re_play  an imported game being played: its room, enemy placements, defeats
 *                               (game-neutral: its types and events are in re_play_api.h)
 *   "enemy_build" v1 pe_import  an imported enemy model built into an enemy pack now, if it isn't
 *
 * Providers (an import pack, a randomizer) register at their init, so they list "pe_collection"
 * in their PeMod requires. Keys are stable names saved in the player's profile ("pe1/rat",
 * "re2/claire"): a key must never change once released; unlocks of packs that aren't loaded stay
 * in the profile untouched.
 */

#include <stddef.h>
#include <stdint.h>

/* No payload. The importer has finished publishing its catalog changes on the main thread. */
#define PE_EVENT_IMPORT_PUBLISHED "import.published"

/* assets v1 and audio v1. Preview handles address imported catalog data by stable
 * source ID. Call on the main thread and release each acquired reference once.
 * list_sounds does catalog I/O and belongs in a menu or setup action.
 * acquire_sound prepares the PCM on a worker. status reports 1 ready, 0 pending,
 * or -1 unavailable. Zero is an invalid handle. */
typedef uint32_t PeAssetHandle;
typedef struct {
    char id[80];
    char name[48];
    char tags[64];
} PeAssetInfo;
/* XA: sequence[0] is its 16-byte header, samples the sound groups. AKAO: sequence[0] the AKAO
 * block, instruments its bank's 128 records, samples the bank's samples from sample_base. */
enum { PE_SONG_PSX_SEQ_VAB = 1, PE_SONG_PSX_XA = 2, PE_SONG_AKAO = 3 };
typedef struct {
    uint32_t format;
    const uint8_t *sequence[2];       /* secondary is NULL when absent */
    uint32_t sequence_size[2];
    const uint8_t *instruments, *samples;
    uint32_t instrument_size, sample_size;
    uint32_t sample_base;                             /* AKAO: the SPU address of samples[0] */
} PeSongView;

typedef struct {
    uint32_t struct_size;
    int (*list_sounds)(const char *game, unsigned offset, PeAssetInfo *out, unsigned capacity);
    PeAssetHandle (*acquire_sound)(const char *source_id);
    int (*status)(PeAssetHandle handle);
    void (*release)(PeAssetHandle handle);
    int (*list_songs)(const char *game, unsigned offset, PeAssetInfo *out, unsigned capacity);
    PeAssetHandle (*acquire_song)(const char *source_id);
    /* 1 ready, 0 pending, -1 unavailable. Pointers live until release. */
    int (*song_view)(PeAssetHandle handle, PeSongView *out);
} PeAssetsApi;

typedef struct {
    uint32_t struct_size;
    int (*preview_clip)(PeAssetHandle handle); /* 1 queued, 0 pending, -1 unavailable */
    /* Songs (added after preview_clip: check struct_size). play_song starts the song on its own
     * stream, looping, replacing any playing one: 1 playing, 0 pending, -1 unavailable (the
     * handle may be released once it returns 1). stop_song stops it; song_playing: 1 or 0. */
    int (*play_song)(PeAssetHandle handle);
    void (*stop_song)(void);
    int (*song_playing)(void);
    /* Effects (added after song_playing: check struct_size). play_effect plays mono 16-bit PCM
     * (copied, 8000-48000 Hz) on one of a few voices of its own, so several play at once beside the
     * preview and the song (footsteps and blows in a fight); when all are busy the one that started
     * first is cut off. volume 0-1, times the game's volume. 1 playing, -1 unavailable. Main thread. */
    int (*play_effect)(const int16_t *pcm, uint32_t frames, uint32_t rate, float volume);
    void (*stop_effects)(void);
} PeAudioApi;

/* Economy armor effects, in the game's unused armor effect numbers 17-20. */
#define PE_FX_BARGAIN    17 /* prices -15% */
#define PE_FX_SCAVENGER  18 /* battle Junk +50% */
#define PE_FX_LUCKY_FIND 19 /* pity builds twice as fast */
#define PE_FX_SALVAGER   20 /* dismantle Junk +25% */

typedef struct PeJunkApi {
    int (*enabled)(void);              /* "Junk economy" switch */
    uint32_t (*junk)(void);
    int (*spend)(uint32_t n);          /* 0 (and nothing spent) if short */
    void (*give)(uint32_t n);
    int (*armor_has)(int effect);      /* on the equipped armor */
    uint32_t (*price)(uint32_t base);  /* after preset and Bargain; callers cap after */
    int (*wayne_waiting)(void);        /* he holds 300+ but can't build before Day 4 */
    int (*handin_blocked)(void);       /* a hand-in needs one free bag slot */
} PeJunkApi;

/* `wallet` v1: for the battle rewards only (bridge findings D10). The Junk wallet owns the
 * "pe_economy.loot" save record whole; the rewards' fields in it are copied in and out here, so
 * the wallet stays its only writer and keeps them as loaded while the rewards are off. None of
 * these spend, grant or save; the save host saves the record when the game saves. */
typedef struct PeRewardState {
    uint16_t hits[7];                   /* per enemy slot, this battle (the no-hit bonus) */
    uint16_t rare_dry, rare_carry;      /* pity progress; a rare that didn't fit the list */
    uint32_t rng;
    uint16_t charm_left;
    uint8_t econ_since, permit_since;   /* rares since an economy mod / a Mod Permit */
} PeRewardState;

struct PeEconState;
struct PeEconProgress;
typedef struct PeWalletApi {
    uint32_t struct_size;               /* sizeof(PeWalletApi) */
    void (*get_rewards)(PeRewardState *out);
    void (*put_rewards)(const PeRewardState *in);
    int (*preset)(void);                /* Difficulty: 0 Relaxed, 1 Normal, 2 Grind */
    /* Extra Junk for the battle being won, added before the items-found list is built: the wallet
     * shows it with vanilla Junk and steals as one "Junk xN" entry. */
    void (*battle_junk)(uint32_t n);
    /* The opt-in Economy path. policy: the applied state while it is active, else NULL, and then
     * nothing below may be used. room: Junk the wallet can still take whole this battle. */
    const struct PeEconState *(*policy)(void);
    void (*policy_commit)(const struct PeEconProgress *progress);
    uint32_t (*room)(void);
} PeWalletApi;

typedef struct PeCatalogApi {
    int (*armor_unlocked)(int effect);
    int (*unlock_armor)(int effect);   /* 1 if it was new */
} PeCatalogApi;

/* `rebuild` v1: the Mod Catalog's Rebuild list, newest first, for shop fronts (Wayne's Workshop).
 * rebuild() buys entry i back (Junk through the wallet); msg says what happened. */
struct ItemDataRecord;
typedef struct PeRebuildApi {
    int (*count)(void);
    uint8_t (*item)(int i);
    unsigned (*bought_slots)(int i);      /* slots added with Mod Permits before dismantling */
    uint32_t (*price)(int i);
    int (*rebuild)(int i, char *msg, size_t size);   /* 1 if rebuilt */
    /* Added to v1 (NULL from builds before): the record rebuild(i) would make (stats, bonuses,
     * slot count, empty slots), for a stats view; 0 if there is no entry i. Changes nothing. */
    int (*preview)(int i, struct ItemDataRecord *out);
} PeRebuildApi;

typedef struct PeKeysApi {
    int (*take)(uint16_t item);        /* pocket a key; 1 means handled */
} PeKeysApi;

/* list: 0 Aya's bag, 1 Wayne's crate. */
typedef struct PeStacksApi {
    int (*count)(int list, int slot);                /* copies in slot (0 if empty, >=1 if occupied) */
    int (*total)(int list, uint16_t item);           /* total copies of item in list */
    int (*can_add)(int list, uint16_t item);         /* 1 if list can accept 1 more copy of item */
    int (*add)(int list, uint16_t item, int prefer); /* 1 if added (stacks or uses prefer/free slot) */
    int (*take)(int list, int slot);                 /* consumes 1 copy from slot; clears slot on last */
} PeStacksApi;

/* state: 0 for sale, 1 owned, 2 worn. Wayne's Workshop shows a Wardrobe row while published. */
struct PeModelSource;   /* below */
typedef struct PeWardrobeApi {
    int (*count)(void);
    const char *(*name)(int k);
    unsigned (*price)(int k);
    int (*state)(int k);
    int (*pick)(int k, char *msg, size_t size);   /* buy or wear; msg says what happened */
    /* Added to v1 (NULL from builds before: no previews): outfit k's model for a model stage; 0
     * when it has none to show while browsing (one only its provider's own loader can make). */
    int (*preview)(int k, struct PeModelSource *src);
} PeWardrobeApi;

/* `costume_rules` v1: a mod's rule that costumes must be owned (or free) before they are worn
 * (bridge findings D8 §12, D6 §15.5). The Wardrobe asks; it never calls the provider's code
 * otherwise, and the provider never edits the Wardrobe's profile. With no provider running, or
 * active() 0 (the player turned the rule off), every installed costume can be worn, without
 * becoming owned. active() is read only: it never grants, spends or saves. */
typedef struct PeCostumeRulesApi {
    int (*active)(void);
} PeCostumeRulesApi;

/* ---- Bestiary ----
 * A creature's entry has three tiers: basics (met: first kill or any purchase), weaknesses (Scan,
 * 5 kills, defeating a boss, or Junk) and loot (15 kills, or Junk; bosses: Junk only). The info is
 * the provider's and may be replaced at any time (a randomizer's drops). Elements are the game's:
 * bits 1 heat, 2 frost, 4 cyanide, 8 acid, 16 tranquilizer. */
enum { PE_BESTIARY_MET = 1u, PE_BESTIARY_WEAK = 2u, PE_BESTIARY_LOOT = 4u };

typedef struct PeCreatureInfo {
    const char *key;          /* stable, unique: "pe1/rat"; saved in the profile */
    const char *name;
    const char *section;      /* the F1 Area filter: "Day 1", "Chrysler", "Resident Evil 2" */
    uint8_t boss, ex;         /* ex: the EX Game's version */
    uint16_t hp, defense;
    uint8_t weak, strong;     /* element bits */
    const char *drop, *steal; /* shown as given: "Medicine 1 90%, nothing 10%" */
    uint16_t price_weak, price_loot;   /* Junk */
} PeCreatureInfo;

/* Where a creature's (or later a costume's) 3D model comes from, for the Bestiary's model viewer. The
 * viewer reads it at run time; packs only say where. Kinds:
 *   PE_MODEL_ROOM      an appearance on the Parasite Eve disc: the room (map) and bank slot (actor)
 *                      it stands in; read from the player's own disc (its colours are that room's)
 *   PE_MODEL_SKIN      a skin folder in the game's player formats, pe_skins/<folder>/
 *   PE_MODEL_CALLBACK  the providing mod decodes it itself (another game's formats): load(user) */
enum { PE_MODEL_NONE, PE_MODEL_ROOM, PE_MODEL_SKIN, PE_MODEL_CALLBACK };
#define PE_BESTIARY_MAX_FORMS 8          /* forms per creature: form 0 the main body, then parts / phases */
struct PeModel;
typedef struct PeModelSource {
    uint8_t kind;
    uint8_t actor;                       /* PE_MODEL_ROOM */
    uint16_t map;                        /* PE_MODEL_ROOM: room; PE_MODEL_SKIN without folder: Aya bank */
    const char *folder;                  /* PE_MODEL_SKIN: pe_skins folder, or NULL for Aya bank */
    struct PeModel *(*load)(void *user); /* PE_MODEL_CALLBACK */
    void *user;
} PeModelSource;

/* Which creature is this enemy? (room number, the enemy's identity, its battle record); a creature
 * handle, or -1 to leave it to the next resolver and finally the mapped table. */
struct EnemyCombatant;
typedef int (*PeBestiaryResolver)(int room, unsigned identity, const struct EnemyCombatant *enemy);

/* Optional descriptive codex notes for non-creature Bestiary entries (such as
 * Mitochondrial Mutation traits & active casts), replacing HP/elements/loot rows. */
typedef struct PeBestiaryNotes {
    const char *header;      /* row 0: name + category/tier */
    const char *tell;        /* row 1: visual cue on the battlefield */
    const char *behavior;    /* row 2: what the mutation or cast does */
    const char *counterplay; /* row 3: how to counter it & reward payoff */
} PeBestiaryNotes;

typedef struct PeBestiaryApi {
    int (*add)(const PeCreatureInfo *info);              /* handle, or -1 (key taken, full); info must outlive the game */
    int (*find)(const char *key);                        /* handle or -1 */
    const PeCreatureInfo *(*info)(int handle);
    int (*replace)(int handle, const PeCreatureInfo *info);  /* same key; 0 if refused */
    int (*map)(int room, unsigned identity, int handle); /* enemy `identity` in `room` is this creature */
    int (*add_resolver)(PeBestiaryResolver fn);          /* asked first, newest first */
    unsigned (*state)(int handle);                       /* PE_BESTIARY_* bits */
    unsigned (*kills)(int handle);
    void (*unlock)(int handle, unsigned bits);           /* also announces it */
    /* Added to v1 (packs built before keep working): a creature's model forms for the viewer. */
    int (*set_model)(int handle, int form, const PeModelSource *src);   /* copied; 0 if refused */
    int (*model)(int handle, int form, PeModelSource *out);              /* 1 if that form exists */
    /* Added to v1: optional codex notes replacing creature HP/elements/loot rows. */
    int (*set_notes)(int handle, const PeBestiaryNotes *notes);          /* copied; 0 if refused */
    const PeBestiaryNotes *(*notes)(int handle);                         /* NULL for ordinary creatures */
} PeBestiaryApi;

/* ---- Costumes ----
 * A costume is one of:
 *   - one of the game's player bundles (bank 10 evening dress, 12 Aya, 13 T-shirt: g_SceneAreaType),
 *     optionally with a room pack (`bundle`: pe_skins/<bundle>/rooms.bin only), the room animations
 *     of Aya's other skeletons retargeted to this outfit's, swapped in when a room installs them;
 *   - a skin folder in the game's own player formats (bank -1, `bundle`): pe_skins/<bundle>/ beside
 *     the preferences, holding texture.bin, model.bin, day1-8.bin and optionally rooms.bin and
 *     meta.bin (the bridge's build_skin.py makes them); the Wardrobe loads it and swaps it in
 *     instantly, and hides the costume while its files are missing;
 *   - a model its provider puts in itself (bank -1, `load`): load(1) at the start of Aya's model
 *     load (PE_HOOK_PLAYER_BANK, entity_texture_phase 0) while it is worn, load(0) once when it
 *     comes off; the provider adds whatever other hooks its loader needs. */
typedef struct PeCostume {
    const char *key;          /* stable, unique: "pe1/tshirt"; saved in the profile */
    const char *name;         /* "Aya: T-shirt", "Claire (RE2)" */
    const char *group;        /* the F1 Group filter: "Aya's outfits", "Resident Evil" */
    uint16_t price;           /* Junk, paid once for every game */
    int16_t bank;             /* >= 0: the game's player bundle; -1: `bundle` or load() */
    int (*available)(void);   /* NULL: always; 0 hides it from every list (e.g. its files are missing) */
    void (*load)(int wearing);
    const char *bundle;       /* bank -1 without load(): the skin folder under pe_skins/;
                               * bank >= 0: an optional room pack folder (NULL: none) */
} PeCostume;

typedef struct PeCostumesApi {
    int (*add)(const PeCostume *costume);   /* handle, or -1 (key taken, full); must outlive the game */
    const PeCostume *(*worn)(void);         /* NULL: Aya's own clothes */
    int (*reload)(void);                    /* the game's same-room reload, so a change shows now; 0 if not now */
} PeCostumesApi;

/* "wardrobe_packs" v1 (pe_wardrobe): character packs added while the game runs (F1 > Import writes
 * them). add_new reads packs/ again and registers only what is new: new packs and new character
 * folders in packs already loaded; costumes already registered are untouched. Returns the number
 * added; `names` (may be NULL) receives their names, comma-separated. Main thread only. */
typedef struct PeWardrobePacksApi {
    uint32_t struct_size;
    int (*add_new)(char *names, unsigned size);
} PeWardrobePacksApi;

/* Events (pe_event_id): "bestiary.unlock" (PeBestiaryEvent *), "wardrobe.worn" (const PeCostume *,
 * NULL for Aya's own). */
typedef struct PeBestiaryEvent {
    int handle;
    unsigned gained;          /* PE_BESTIARY_* bits new with this unlock */
    const char *why;          /* "kill", "scan", "junk", or a mod's own */
} PeBestiaryEvent;

/* Optional core guard for legacy mod frontends. A host without custom identities permits its
 * existing behavior. Native engine paths use PE_HOOK_EQUIPMENT_GUARD through their normal hook
 * boundary, so standalone native units never link against the extension implementation. */
typedef struct PeEquipmentGuardApi {
    uint32_t struct_size;
    int (*record_editable)(const struct ItemDataRecord *record);
} PeEquipmentGuardApi;

/* Host-owned next-save transactions. Provider adapters own their profile format. Their admit
 * and owned callbacks are pure; promote is idempotent and writes atomically. Promote runs only
 * after the native card commits, or while replaying receipts from a validated loaded card.
 * Pending unlocks are visible now, but must never be copied into independently saved profile
 * progress (e.g. an earned Bestiary kill must merge only committed/earned bits).
 */
typedef struct PeProfileTransactionAdapter {
    uint32_t struct_size;
    const char *key;
    unsigned supported_bits;
    int (*admit)(const char *key,unsigned bits);
    unsigned (*owned)(const char *key);
    int (*promote)(const char *key,unsigned bits);
} PeProfileTransactionAdapter;
typedef struct PeProfileTransactionsApi {
    uint32_t struct_size;
    int (*add)(const PeProfileTransactionAdapter *adapter); /* init, owning namespace */
    unsigned (*pending)(const char *adapter,const char *key);
    int (*buy)(const char *adapter,const char *key,unsigned bits,uint32_t junk_price);
} PeProfileTransactionsApi;

/* ---- "phonecalls" v1 (pe_phone): calls Aya can make from a save phone ----
 * A call is a list of lines, one dialogue box each (longer lines run on into more boxes). Text is
 * ASCII in the game's glyphs (letters, digits, space and . , : ! ? ' - + * % /); "{name}" is the
 * name the player gave Aya. Aya's lines are drawn "{name}: text", the caller's "caller: text".
 * Packs register at their init (list "pe_phone" in requires); the game's own calls are a pack too
 * (the pe_phone/calls/pe1 folder, read as text; players add .txt files and folders in pe_calls). Keys are
 * saved in the player's save ("pe1/pizza"): never rename one.
 * Events: "phone.call_start" and "phone.call_end", ctx the PePhoneCall. */
enum { PE_CALL_AYA = 0, PE_CALL_CALLER = 1 };
enum { PE_CALL_SERIOUS = 0, PE_CALL_FUNNY = 1 };

typedef struct PePhoneLine {
    int speaker;                       /* PE_CALL_AYA or PE_CALL_CALLER */
    const char *text;
} PePhoneLine;

typedef struct PePhoneCall {
    const char *key;                   /* stable id under the pack's prefix: "pe1/nypd_desk" */
    const char *caller;                /* name shown for the other side: "NYPD Desk" */
    int tone;                          /* PE_CALL_SERIOUS or PE_CALL_FUNNY */
    const PePhoneLine *lines;
    int line_count;
    int weight;                        /* chance in the random pool; 0 counts as 1 */
    int once;                          /* at most once per playthrough */
    int day_from, day_to;              /* story days it may play (the save screen's Day); 0 = any */
    unsigned story_from, story_to;     /* finer: script variable 74 range; both 0 = any */
    const short *rooms;                /* phone rooms (map numbers) it may play at; NULL = any */
    int room_count;
    int priority;                      /* > 0: a set call that beats the random pool when it fits */
    const char *after;                 /* key of a call that must have been heard first, or NULL */
    const char *needs;                 /* conditions that must all hold, space-separated
                                          ("warner.supplies", "!warner.met" must not hold); NULL = none.
                                          See add_condition. */
    /* Added by call files v2 (zero keeps v1 behaviour; see pe_phone_core.h): */
    int kind;                          /* PE_CALL_KIND_*: 0 = from priority, as v1 */
    const char *game;                  /* the game its phones are in: NULL or "pe1" = Parasite Eve */
    const char *until;                 /* key of a call that, once heard, retires this one, or NULL */
    const char *medium;                /* "call" (NULL), "radio"... */
    const char *progress_name;         /* named game progress counter, or NULL */
    unsigned progress_from, progress_to;
    const char *does;                  /* comma-separated "action [arg]" run when finished, or NULL */
    const char *group;                 /* at most one call of this group per playthrough, or NULL */
    int ask_no;                        /* 1: gameplay call skips "Stay on the line?" when mode is Ask */
    int disc;                          /* 1 or 2: only on that disc; 0 = any */
} PePhoneCall;
/* What a call is for (call files v2): gameplay calls ignore Call tone and come first, story calls
 * are the day's set calls, chatter is the random pool. */
enum { PE_CALL_KIND_AUTO = 0, PE_CALL_KIND_CHATTER = 1, PE_CALL_KIND_STORY = 2, PE_CALL_KIND_GAMEPLAY = 3 };

typedef struct PePhoneContext {
    int room;                          /* map number of the phone, or -1 */
    unsigned story;                    /* script variable 74 */
    int day;                           /* 1..6 */
    int tone_mask;                     /* bit 1 << PE_CALL_SERIOUS / PE_CALL_FUNNY allowed */
} PePhoneContext;

typedef struct PePhoneCallsApi {
    int (*add)(const PePhoneCall *call);            /* at init; the call must stay valid. -1: refused (logged) */
    const PePhoneCall *(*find)(const char *key);
    const PePhoneCall *(*pick)(const PePhoneContext *context);   /* NULL: nothing fits */
    int (*heard)(const char *key);                  /* heard this playthrough (once calls and the last few) */
    void (*reset)(void);                            /* forget this save's heard calls */
    /* A yes/no a call's `needs` can name, so a call can depend on another mod's feature without
     * either mod knowing the other: the mod that owns the feature offers it ("warner.supplies":
     * pe_shops, Warner helps out with the Junk economy on). Name: letters, digits, . _ -, up to 31.
     * Asked each time a call is picked; a name nobody offers never holds, so the call stays quiet
     * when that mod is off or missing. Any time after the service is up (a mod that may start
     * before pe_phone offers it from its first frame). 0 ok, -1 refused (logged). */
    int (*add_condition)(const char *name, int (*holds)(void));
} PePhoneCallsApi;

/* ---- "phonecalls" v2 (pe_phone): v1 and what call files v2 add ----
 * pe_service_get("phonecalls", 2). The v1 functions work as in v1; `add` (calls as C structs) is
 * deprecated: ship calls as text with add_file, so players and translators can edit them.
 *
 * add_file(pack, file, text): one call file of a pack this mod ships ("economy", "wayne.txt", its
 *   text, copied). At init. The pack appears as pe_calls/<pack>/ to edit, kept up to date call by
 *   call like the game's own (the player's edits stay), and is read from the next frame. Pack names
 *   a-z 0-9 _ - (not pe1); files end in .txt. Give the pack "needs = mod.<your id>" if its calls
 *   only make sense with your mod on: every mod gets that condition for free.
 * add_action(name, run): an action a call's `does = name arg` can ask for once the call finishes.
 *   Kept now; calls run actions from phase 2 (until then `does` is reserved in call files).
 * find_phone / phone_at: the phones the files define. phone_at gives the phone in a room of a game
 *   ("pe1", "75"), find_phone a phone by name.
 * offer_spot: a save just happened at a call point of `game` (another game played in Parasite
 *   Eve's field, like RE play's typewriters): the player's Phone calls setting then applies as after
 *   a phone save, with that game's calls at that room. 0 taken, -1 refused (calls off, one is up).
 *
 * Out-structs and in-structs: set struct_size to sizeof your struct first.
 * Events: "phone.call_ended" (const PePhoneCallEnded *) after every call, finished or cut short;
 *   v1's "phone.call_start" and "phone.call_end" stay. */
typedef struct PePhoneCallEnded {
    uint32_t struct_size;
    const PePhoneCall *call;
    int finished;                      /* heard to its last box; 0: hung up, a box gone, a room change */
    const char *how;                   /* "done", "hung up", "box closed", "room changed"... */
    const char *game, *room;           /* where: "pe1", "75" */
} PePhoneCallEnded;

typedef struct PePhoneSpotOffer {
    uint32_t struct_size;
    const char *game;                  /* "re2"; NULL or "pe1": Parasite Eve */
    const char *room;                  /* as that game's phones name it in call files: "1-03" */
    unsigned story;                    /* Parasite Eve's variable 74, else 0 */
    int day;                           /* Parasite Eve's Day 1..6, else 0 */
} PePhoneSpotOffer;

typedef struct PePhonePlace {
    uint32_t struct_size;
    const char *name, *place, *game, *rooms;   /* "central_park", "Central Park", "pe1", "75" */
} PePhonePlace;

typedef struct PePhoneCallsApiV2 {
    uint32_t struct_size;
    int (*add)(const PePhoneCall *call);            /* deprecated: use add_file */
    const PePhoneCall *(*find)(const char *key);
    const PePhoneCall *(*pick)(const PePhoneContext *context);
    int (*heard)(const char *key);
    void (*reset)(void);
    int (*add_condition)(const char *name, int (*holds)(void));
    int (*add_file)(const char *pack, const char *file, const char *text);
    int (*add_action)(const char *name, int (*run)(const char *arg));
    int (*find_phone)(const char *name, PePhonePlace *out);                /* 0 found */
    int (*phone_at)(const char *game, const char *room, PePhonePlace *out); /* 0 found */
    int (*offer_spot)(const PePhoneSpotOffer *spot);
} PePhoneCallsApiV2;

/* ---- "bp" v1 (pe_bp, BP Overhaul preview): what the game's Bonus Points buy ----
 * Reads the upgrades a save holds and buys, refunds or grants them through the same checked
 * transactions as the BP screens: everything that can refuse runs before any write, so a refusal
 * changes nothing. Earning BP stays the game's own; nothing here creates normal BP.
 *
 * Kinds and indexes (append only; keys are stable):
 *   PE_BP_DEFENSE  0 poison, 1 confusion, 2 darkness, 3 stiffness (Resistance), 4 fortitude
 *   PE_BP_MASTERY  0 heal, 1 detox, 2 medic, 3 barrier, 4 energy_shot, 5 scan, 6 slow, 7 haste,
 *                  8 confuse, 9 gene_heal, 10 preraise, 11 full_recover
 * Requests (quote / execute):
 *   "buy.def.<i>"  "buy.line.<i>"   next rank (a Mastery line needs its power learned)
 *   "reset.def.<i>" "reset.line.<i>" "reset.all"   refund at Wayne's prices: Junk, Junk economy on
 *   "set.fort.<0|1>"  Fortitude: 0 guards both effects, 1 saves charges for HP to 1
 *   "buy.gear.<record>.<stat>" "buy.aya.<5|6>"   the game's own 100 BP steps
 * Quotes and purchases need a loaded game outside battle (PE_BP_ERR_NOT_LOADED otherwise).
 *
 * Pauses: a mod that must switch effects off for a while (a challenge, a cutscene) calls
 * pause(its id, PE_BP_FEATURE_* mask); pause(id, 0) lifts it. While any pause holds, those
 * features act as if the player turned them off in F1: ranks stay, battle effects stop, and
 * purchases there are refused (PE_BP_ERR_INACTIVE). Pauses are not saved.
 *
 * Out-structs: set struct_size to sizeof your struct first; fields past it are not written, so a
 * mod built against this v1 keeps working when fields are appended.
 *
 * Events (pe_event_id):
 *   "bp.changed" (const PeBpChanged *)  after this mod changed BP, ranks or the pool, and after a
 *                                       save load or a New Game
 *   "bp.effect"  (const PeBpEffect *)   a rank just changed something in battle
 */
enum { PE_BP_DEFENSE = 0, PE_BP_MASTERY = 1 };
enum { PE_BP_DEFENSE_COUNT = 5, PE_BP_MASTERY_COUNT = 12 };
enum {
    PE_BP_FEATURE_RESISTANCE = 1, PE_BP_FEATURE_FORTITUDE = 2, PE_BP_FEATURE_MASTERY = 4,
    PE_BP_FEATURE_RESPEC = 8
};
enum {   /* append only */
    PE_BP_OK, PE_BP_ERR_NOT_LOADED, PE_BP_ERR_UNKNOWN, PE_BP_ERR_MAXED, PE_BP_ERR_LOCKED,
    PE_BP_ERR_BP, PE_BP_ERR_JUNK, PE_BP_ERR_OVERFLOW, PE_BP_ERR_EMPTY, PE_BP_ERR_NO_ECONOMY,
    PE_BP_ERR_BAG, PE_BP_ERR_UNCHANGED, PE_BP_ERR_STORE, PE_BP_ERR_INACTIVE
};
enum { PE_BP_CARRY_OFF, PE_BP_CARRY_KEEP, PE_BP_CARRY_CONVERT };   /* EX Game carryover (F1) */

typedef struct PeBpStatus {
    uint32_t struct_size;
    uint8_t loaded;          /* a game is loaded and its BP data was readable */
    uint8_t carry_mode;      /* PE_BP_CARRY_* */
    uint16_t full_resets;    /* Wayne's full resets this playthrough */
    uint32_t features;       /* PE_BP_FEATURE_* in effect (F1 rules minus pauses) */
    uint32_t paused;         /* PE_BP_FEATURE_* some mod paused */
    uint32_t bp;             /* unspent BP (the game's own counter) */
    uint32_t upgrade_pool;   /* upgrade-only BP: Resistance, Fortitude, Mastery only */
} PeBpStatus;

typedef struct PeBpQuote {
    uint32_t struct_size;
    int32_t error;                     /* PE_BP_* */
    uint32_t bp_cost, pool_cost;       /* taken from BP / from the upgrade-only pool */
    uint32_t bp_refund, pool_refund;   /* returned in all / the part that goes to the pool */
    uint32_t junk_fee;                 /* after the Economy preset */
    uint32_t bp_after, junk_after;
    int32_t rank_before, rank_after;
} PeBpQuote;

typedef struct PeBpChanged {
    const char *why;                   /* a request id, "grant", "load", "new_game", "ex_carry" */
    const char *by;                    /* mod id that asked, NULL for the player / the game */
    uint32_t bp_before, bp_after;
    uint32_t pool_before, pool_after;
} PeBpChanged;

typedef struct PeBpEffect {
    int32_t kind, index, rank;         /* PE_BP_DEFENSE / PE_BP_MASTERY, index, rank that acted */
    const char *what;                  /* "resisted", "fortitude", "preraise", "second_roll" */
} PeBpEffect;

typedef struct PeBpApi {
    uint32_t struct_size;                                   /* sizeof(PeBpApi) */
    int (*status)(PeBpStatus *out);                         /* 1, or 0 with loaded 0 */
    int (*rank)(int kind, int index);                       /* bought rank; -1 bad kind/index */
    int (*active_rank)(int kind, int index);                /* rank in effect: 0 while off or paused */
    int (*carried)(int kind, int index);                    /* ranks carried from the last run */
    int (*max_rank)(int kind, int index);                   /* 0 for a bad kind/index */
    const char *(*key)(int kind, int index);                /* stable: "poison", "heal"; NULL if bad */
    const char *(*name)(int kind, int index);               /* shown name: "Poison", "Heal" */
    uint32_t (*price)(int kind, int index, int rank);       /* BP for that rank (1-based); 0 if none */
    int (*quote)(const char *request, PeBpQuote *out);      /* PE_BP_*; changes nothing */
    /* Re-reads the game, re-quotes and commits, or changes nothing. by: the calling mod's id. */
    int (*execute)(const char *request, const char *by, PeBpQuote *out);
    const char *(*error_text)(int error);                   /* "Not enough BP" */
    /* Adds upgrade-only BP (a reward that only buys Resistance, Fortitude and Mastery). Saved with
     * the game. PE_BP_ERR_OVERFLOW past 99,999 (nothing added). */
    int (*grant_pool)(uint32_t bp, const char *by);
    int (*pause)(const char *mod_id, uint32_t features);    /* 0 ok, -1 refused (table full, no id) */
} PeBpApi;

/* "enemy_build" v1 (pe_import): an enemy model from the import catalog ("re2:enemy/em31") built as an
 * enemy pack by the "enemies" target, unless a current build is there already (its profile.made
 * keeps a player's own profile.json). Main thread, outside a battle; it can take a moment. Where
 * the pack goes is the target's to say (pe_enemy_import). 0, or -1 with the reason (not in the
 * catalog, the importer busy, the build refused). */
#define PE_ENEMY_BUILD_SERVICE "enemy_build"
#define PE_ENEMY_BUILD_SERVICE_VERSION 1
typedef struct PeEnemyBuildApi {
    uint32_t struct_size;
    int (*ensure)(const char *asset_id, char *why, size_t n);
} PeEnemyBuildApi;

#endif
