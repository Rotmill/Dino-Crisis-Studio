/* The cheats of Dino Crisis ME (01.11.2026, item 21): one table for the studio's Cheats window and the game.
 *
 * The contract (WORK_2026-10-31_STUDIO\cheats\CHEATS_SPEC.md): dc_cheats.cfg next to the game's dc_user.cfg (the installed
 * game: <game>\data\, the dev: the run folder), the format of dc_user.cfg - "version=1", then key=value (%.4f, CRLF). Every key
 * starts with "cheat."; a key not in the file has its def. cheat.on = 0: every cheat off, the values stay. The game reads the
 * file at start and when its date changes (about once a second) and writes dc_cheats_caps.cfg next to it: "version=1" and a
 * line "cheat.<id>=1" for every key this version of the game does (the studio marks the others "not yet").
 *
 * Values: a toggle 0 / 1; a list the index of its choice (0 - the first); a slider the number itself - a percent slider
 * (pct 1) keeps the percent (100 = 100 %: the game multiplies by value / 100). 06.12.2026 (S107): one list keeps a number of its
 * own, as the game's file has it - Fire speed (cheat.rapid_fire) the factor itself: 0 as in game, 2..10 for x2..x10, 1 Rapid
 * fire on of an older file (the game's DC_CHEAT_RAPID_FIRE_X, x5 by default); cheats_choice / cheats_choice_value (cheats.cpp)
 * give a list's choice and its value.
 * 14.12.2026 (S131, the game's CHEATS tab since 02.11 night, DC_CHEAT_ZERO): pct below 0 - a multiplier, as the game's DcOpt -0.01:
 * kept as the percent (150), shown "x" and value x -pct (x1.5); All weapons keeps the game's numbers (1 All, 2 Best only) in the
 * game's order of choices (Off, Best only, All); a CHEAT_EDGE key has no row of its own, it is an end of another row as the game's
 * menu shows it (cheats_edge, cheats.cpp): Health - the left end of Damage taken (No damage) and the right end of Regeneration
 * (Always full), Infinite ammo - the left end of Ammo per pickup, One-hit kills - of Dinosaur health, Frozen dinosaurs - of
 * Dinosaur speed; a finer row from 0 is at 0 its kind's end (No damage, Infinite, One hit).
 *
 * The game's settings menu (a CHEATS page, later) can take the table as it is - the fields are those of DcOpt:
 *   id = key, title = title_en, hint = hint_en, page = the CHEATS page, lo / hi / step / def as they are, pct = pct,
 *   type = DC_OPT_BOOL (CHEAT_TOGGLE), DC_OPT_FLOAT (CHEAT_SLIDER), DC_OPT_ENUM (CHEAT_LIST, choices = choices_en);
 *   06.12.2026 (S107 review): but not Fire speed and Dinosaur count - the game's rows are DC_OPT_INT 1..10 with their own get
 *   and set (main.cpp opt_chz_fire_*, opt_chz_count_*): Fire speed's value is not its choice's index;
 *   a DC_OPT_HEADER row with g_cheat_groups[group] before each group; cheat.on (group CHEAT_G_MAIN) first.
 *   01.11.2026 (item 21 review): the rows go in g_cheat_order (the enum keeps the file's and the game's numbers); a CHEAT_MORE
 *   row multiplies the row before it that is not CHEAT_MORE (shown under it, "more" of its group); CHEAT_HIDDEN rows are not
 *   shown (a key kept unused). The _ru strings are the Russian of the studio (dc_tr of the game can take them); 14.12.2026
 *   (S131): the titles and hints are the game's own, its English and its Russian (dc_settings.c), in the studio's sentence case.
 *
 * Plain C (C99 and C++), no dependencies. The data is defined in one file only: #define CHEATS_DEF_IMPL before the include.
 * The game notes after a row (GS - GameShark, CB - CodeBreaker, USA, version not known) are to check on v1.1 and to carry
 * over to the other discs, as the hooks are.
 */
#ifndef CHEATS_DEF_H
#define CHEATS_DEF_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { CHEAT_TOGGLE, CHEAT_SLIDER, CHEAT_LIST } CheatType;

typedef enum {
    CHEAT_G_MAIN = -1,     /* cheat.on: the top row of the window, not in a group */
    CHEAT_G_REGINA, CHEAT_G_WEAPONS, CHEAT_G_ITEMS, CHEAT_G_DINOS, CHEAT_G_GAME,
    CHEAT_GROUPS
} CheatGroup;

/* flags */
#define CHEAT_EXPERIMENTAL 1u   /* may not work out: marked in the window */
#define CHEAT_NEXT_ROOM    2u   /* takes effect from the next room */
#define CHEAT_MORE         4u   /* multiplies the row before it (g_cheat_order): under that row, "more" of the group */
#define CHEAT_HIDDEN       8u   /* 01.11.2026 (item 21 review): not shown, the key kept unused */
#define CHEAT_EDGE        16u   /* 14.12.2026 (S131): no row of its own - an end of another row (cheats_edge, cheats.cpp), as the game's menu */

/* the index of each key in g_cheat_defs (the game: values[CHEAT_INF_AMMO] ...); new keys only at the end */
enum {
    CHEAT_ON,
    CHEAT_HEALTH, CHEAT_DMG_TAKEN, CHEAT_REGEN, CHEAT_NO_BLEED, CHEAT_SPEED, CHEAT_COSTUME, CHEAT_PLAY_AS, CHEAT_UNSEEN,
    CHEAT_INF_AMMO, CHEAT_NO_RELOAD, CHEAT_DMG_DEALT, CHEAT_ONE_HIT, CHEAT_RAPID_FIRE, CHEAT_ALL_WEAPONS, CHEAT_INF_GL,
    CHEAT_PICKUP, CHEAT_PICKUP_HG, CHEAT_PICKUP_SG, CHEAT_PICKUP_GL, CHEAT_PICKUP_DART, CHEAT_HEAL, CHEAT_INF_ITEMS,
    CHEAT_FREE_BOXES, CHEAT_ALL_MAPS,
    CHEAT_SPAWN, CHEAT_ENEMY_SPEED, CHEAT_FOLLOW, CHEAT_FREEZE, CHEAT_DINO_KIND,
    CHEAT_FREEZE_TIMERS, CHEAT_STOP_CLOCK, CHEAT_SAVE_ANY, CHEAT_UNLOCK,
    /* 01.11.2026 evening (the game's menu, dc_cheats.h CH_ENEMY_COUNT...): in the game's order */
    CHEAT_ENEMY_COUNT, CHEAT_RAND_ITEMS, CHEAT_ENEMY_HP, CHEAT_ENEMY_HP_RAPTOR, CHEAT_ENEMY_HP_PTERA, CHEAT_ENEMY_HP_TREX,
    CHEAT_DMG_TAKEN_RAPTOR, CHEAT_DMG_TAKEN_PTERA, CHEAT_DMG_TAKEN_TREX, CHEAT_DMG_HG, CHEAT_DMG_SG, CHEAT_DMG_GL, CHEAT_DMG_DART,
    /* 01.11.2026 (item 21 review) */
    CHEAT_GAME_SPEED, CHEAT_INF_CONTINUES, CHEAT_DANGER_ESCAPE,
    /* 06.12.2026 (S105): the game's since 02.11 evening (dc_cheats.h CH_ENEMY_HP_THERI...: the Therizinosaurus and the compsognathi
     * their own, were as raptors) - here so that the numbers stay the game's */
    CHEAT_ENEMY_HP_THERI, CHEAT_ENEMY_HP_COMPY, CHEAT_DMG_TAKEN_THERI, CHEAT_DMG_TAKEN_COMPY,
    /* 06.12.2026 (S105, the player): the health bars - Regina's, over the dinosaurs (dc_cheats.h CH_HPBAR_REGINA, CH_HPBAR_ENEMY) */
    CHEAT_HPBAR_REGINA, CHEAT_HPBAR_ENEMY,
    /* 14.12.2026 (S135): the game's since 14.12 evening - killed dinosaurs stay where they fell (dc_cheats.h CH_CORPSES) */
    CHEAT_CORPSES,
    CHEAT_COUNT
};

typedef struct CheatDef {
    const char  *key;                    /* the key in dc_cheats.cfg, "cheat.inf_ammo" */
    int          group;                  /* CheatGroup */
    CheatType    type;
    float        lo, hi, step, def;
    float        pct;                    /* sliders: shown as value x pct with "%" (as DcOpt); 0 - the number and its unit; below 0 - "x"
                                            and value x -pct, a multiplier (the game's -0.01; S131) */
    unsigned     flags;                  /* CHEAT_EXPERIMENTAL | CHEAT_NEXT_ROOM | CHEAT_MORE | CHEAT_HIDDEN | CHEAT_EDGE */
    const char  *title_en, *title_ru;
    const char  *hint_en, *hint_ru;      /* what it does: a tooltip in the studio, the hint line in the game's menu */
    const char **choices_en, **choices_ru;   /* lists: NULL-terminated, as DcOpt choices */
    const char  *unit_en, *unit_ru;      /* sliders without pct: the unit after the number, or NULL */
} CheatDef;

typedef struct CheatGroupDef {
    const char *name_en, *name_ru;
    const char *more_en, *more_ru;       /* the name of its CHEAT_MORE rows ("By weapon"), or NULL */
} CheatGroupDef;

extern const CheatDef g_cheat_defs[];               /* CHEAT_COUNT rows, in the enum's order */
extern const CheatGroupDef g_cheat_groups[CHEAT_GROUPS];
extern const int g_cheat_order[];                   /* CHEAT_COUNT indexes: the order of the window and the menu */

#ifdef CHEATS_DEF_IMPL

static const char *cheat_ch_health_en[] = {"As in game", "Always full", "No damage", NULL};
static const char *cheat_ch_health_ru[] = {"Как в игре", "Всегда полное", "Без урона", NULL};
static const char *cheat_ch_costume_en[] = {"As chosen", "Normal", "Army", "Battle", "Ancient", NULL};
static const char *cheat_ch_costume_ru[] = {"Как выбрано", "Обычный", "Армейский", "Боевой", "Древний", NULL};
static const char *cheat_ch_play_as_en[] = {"Regina", "Gail", "Rick", "Kirk", "Tom", NULL};
static const char *cheat_ch_play_as_ru[] = {"Регина", "Гейл", "Рик", "Кирк", "Том", NULL};
static const char *cheat_ch_follow_en[] = {"As in game", "Never", "Always", NULL};
static const char *cheat_ch_follow_ru[] = {"Как в игре", "Никогда", "Всегда", NULL};
static const char *cheat_ch_dino_kind_en[] = {"As in game", "Raptors", "Pteranodons", "Random", NULL};
static const char *cheat_ch_dino_kind_ru[] = {"Как в игре", "Рапторы", "Птеранодоны", "Случайно", NULL};
/* 14.12.2026 (S131): in the game's order (Off, Best only, All); the values stay the game's - 1 All, 2 Best only (cheats_choice) */
static const char *cheat_ch_all_weapons_en[] = {"Off", "Best only", "All", NULL};
static const char *cheat_ch_all_weapons_ru[] = {"Выкл.", "Только лучшее", "Всё", NULL};
/* 06.12.2026 (S107): how many times - Dinosaur count (the game's x1..x10 since 02.11) and Fire speed (06.12), as the game's rows
 * (main.cpp ch_lo_as_in_game): the first choice as in the game, then x2..x10 */
static const char *cheat_ch_times_en[] = {"As in game", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", NULL};
static const char *cheat_ch_times_ru[] = {"Как в игре", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", NULL};
/* 06.12.2026 (S106): the health bars (the game's ch_cheat_hpbar, main.cpp; dc_settings.c) */
static const char *cheat_ch_hpbar_en[] = {"Off", "After damage", "Always", NULL};
static const char *cheat_ch_hpbar_ru[] = {"Выкл.", "После урона", "Всегда", NULL};

const CheatGroupDef g_cheat_groups[CHEAT_GROUPS] = {
    {"Regina", "Регина", "By dinosaur kind", "По видам динозавров"},
    {"Weapons", "Оружие", "By weapon", "По оружию"},
    {"Items", "Предметы", "By ammo kind", "По видам патронов"},
    {"Dinosaurs", "Динозавры", "By dinosaur kind", "По видам динозавров"},   /* 14.12.2026 (S131): the game's name (was By kind) */
    {"Game", "Игра", NULL, NULL},
};

/* 14.12.2026 (S131, the player: "did you update the studio's cheats panel as the game is? If not, update it"): the titles and hints
 * are those of the game's CHEATS tab (main.cpp; its Russian - dc_settings.c), the ranges and steps those of its rows since 02.11
 * night (DC_CHEAT_ZERO), the multipliers shown "x" (pct -0.01); Health, Infinite ammo, One-hit kills and Frozen dinosaurs are ends
 * of rows (CHEAT_EDGE); the game's rows have no beta mark (Move speed, Unseen, Break free at once, Dinosaur speed, Game speed) */
const CheatDef g_cheat_defs[] = {
 { "cheat.on", CHEAT_G_MAIN, CHEAT_TOGGLE, 0, 1, 1, 1, 0, 0,
   "Cheats on", "Читы включены",
   "Off: every cheat below is off and keeps its value", "Выкл - все читы ниже выключены, их значения остаются",
   NULL, NULL, NULL, NULL },

 /* --- Regina --- */
 { "cheat.health", CHEAT_G_REGINA, CHEAT_LIST, 0, 2, 1, 0, 0, CHEAT_EDGE,
   "Health", "Здоровье",
   "Always full: health is full again after every hit. No damage: hits take no health",
   "Всегда полное - после каждого удара здоровье снова полное. Без урона - удары не отнимают здоровье",
   cheat_ch_health_en, cheat_ch_health_ru, NULL, NULL },
   /* every frame to the maximum (GS 800B9574 = 04B0; 800AE1DC = 04B0 - another version); No damage - without the knockback too.
    * Not As in game: wins over dmg_taken (and its kinds); Always full also over regen. 14.12.2026 (S131): no row - No damage is
    * the left end of Damage taken, Always full the right end of Regeneration, as in the game's menu */
 { "cheat.dmg_taken", CHEAT_G_REGINA, CHEAT_SLIDER, 10, 300, 10, 100, -0.01f, 0,
   "Damage taken", "Получаемый урон",
   "How hard the dinosaurs hit Regina. No damage: hits take no health",
   "Сила ударов динозавров по Регине. Без урона - удары не отнимают здоровье",
   NULL, NULL, NULL, NULL },
   /* the health lost in a frame x value / 100 x the attacker's kind row / 100 */
 { "cheat.regen", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 10, 0.5f, 0, 1, 0,
   "Regeneration", "Восстановление",
   "A share of full health that comes back by itself every second. Always full: health is full again after every hit",
   "Доля полного здоровья, которая прибывает сама каждую секунду. Всегда полное - после каждого удара здоровье снова полное",
   NULL, NULL, NULL, NULL },
   /* 01.11.2026 (item 21 review): a share of full health per second - hp += max x value / 100 per second (was HP/s); 14.12.2026
    * (S131): shown "3%" as the game's row (was "3 %/s") */
 { "cheat.no_bleed", CHEAT_G_REGINA, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "No bleeding", "Без кровотечения",
   "Regina never bleeds", "Регина никогда не истекает кровью",
   NULL, NULL, NULL, NULL },
   /* the bleeding flag cleared every frame */
 { "cheat.speed", CHEAT_G_REGINA, CHEAT_SLIDER, 50, 200, 10, 100, -0.01f, 0,
   "Move speed", "Скорость ходьбы",
   "Walking and running faster or slower", "Ходьба и бег быстрее или медленнее",
   NULL, NULL, NULL, NULL },
   /* collisions */
 { "cheat.costume", CHEAT_G_REGINA, CHEAT_LIST, 0, 4, 1, 0, 0, CHEAT_NEXT_ROOM,
   "Costume", "Костюм",
   "The game's own costumes, usually opened by finishing it", "Костюмы самой игры, обычно открываются прохождением",
   cheat_ch_costume_en, cheat_ch_costume_ru, NULL, NULL },
 { "cheat.play_as", CHEAT_G_REGINA, CHEAT_LIST, 0, 4, 1, 0, 0, CHEAT_EXPERIMENTAL | CHEAT_NEXT_ROOM,
   "Play as", "Играть за",
   "Another hero's look with Regina's moves", "Облик другого героя с движениями Регины",
   cheat_ch_play_as_en, cheat_ch_play_as_ru, NULL, NULL },
   /* Regina's mesh replaced, as the mods do; not Regina: wins over costume */
 { "cheat.unseen", CHEAT_G_DINOS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Unseen", "Незаметность",
   "Dinosaurs do not notice Regina and cannot find her. The Tyrannosaurus still sees her",
   "Динозавры не замечают Регину и не могут её найти. Тиранозавр всё равно её видит",
   NULL, NULL, NULL, NULL },
   /* the AI */

 /* --- Weapons --- */
 { "cheat.inf_ammo", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_EDGE,
   "Infinite ammo", "Бесконечные патроны",
   "Shots do not use up ammo", "Выстрелы не тратят патроны",
   NULL, NULL, NULL, NULL },
   /* the runtime has dc_ammo_* (memory.c); GS 80062708 patches the code - needs a hook. On: wins over no_reload and pickup.
    * 14.12.2026 (S131): no row - the left end of Ammo per pickup (Infinite), as in the game's menu */
 { "cheat.no_reload", CHEAT_G_WEAPONS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "No reload", "Без перезарядки",
   "The magazine stays full; the ammo in the bag is used up as usual",
   "Магазин всегда полон; патроны в сумке тратятся как обычно",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_dealt", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 500, 10, 100, -0.01f, 0,
   "Damage dealt", "Наносимый урон",
   "How hard every shot of Regina hits: bullets, shells and grenades", "Сила каждого выстрела Регины: пули, дробь и гранаты",
   NULL, NULL, NULL, NULL },
   /* the enemy's health lost in a frame x value / 100 x the weapon row / 100 */
 { "cheat.one_hit", CHEAT_G_DINOS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_EDGE,
   "One-hit kills", "С одного попадания",
   "An enemy falls from the first hit. The Tyrannosaurus scenes stay as in the game",
   "Враг падает с первого попадания. Сцены с тиранозавром - как в игре",
   NULL, NULL, NULL, NULL },
   /* on: wins over dmg_dealt, the weapon rows and enemy_hp for every dinosaur but the Tyrannosaurus. 14.12.2026 (S131): no row -
    * the left end of Dinosaur health (One hit), as in the game's menu */
 { "cheat.rapid_fire", CHEAT_G_WEAPONS, CHEAT_LIST, 0, 10, 1, 0, 0, 0,
   "Fire speed", "Скорость стрельбы",
   "How many times faster Regina raises, aims, fires and lowers her weapon. An older game without Fire speed takes x2..x10 as its Rapid fire on",
   "Во сколько раз быстрее Регина поднимает оружие, целится, стреляет и опускает его. Старая игра без скорости стрельбы примет x2..x10 как включённую быструю стрельбу",
   cheat_ch_times_en, cheat_ch_times_ru, NULL, NULL },
   /* GS "Shooting Turbo" 80049208 patches the code - needs a hook. 06.12.2026 (S107, the game's Fire Speed of 06.12 instead of
    * the Rapid fire switch, the player: "Instead of the switch just Fire Speed. Up to X10"): the value is the factor itself - 0
    * as in game, 2..10; 1 is Rapid fire on of an older file, the game's DC_CHEAT_RAPID_FIRE_X (5): shown x5, kept until another
    * choice (cheats_choice, cheats.cpp). A game older than Fire speed takes any value above 0 as its Rapid fire on, and its caps
    * file says only that it has the key (cheat.rapid_fire=1, as the new one's): the hint says so (S107 review) */
 { "cheat.all_weapons", CHEAT_G_WEAPONS, CHEAT_LIST, 0, 2, 1, 0, 0, 0,
   "All weapons", "Всё оружие",
   "All: every weapon at once. Best only: just the fully upgraded handgun, shotgun and grenade gun, they replace the others. Weapons stay when it is off",
   "Всё - сразу всё оружие. Только лучшее - только полностью улучшенные пистолет, дробовик и гранатомёт, они заменяют остальные. После выключения оружие остаётся",
   cheat_ch_all_weapons_en, cheat_ch_all_weapons_ru, NULL, NULL },
   /* 1: GS 800B6210 = 07FE (all ten entries; CB 800C15A8 = FFFF); 2: HG Custom + Sight, SG Custom + Stock, GG Custom
    * (weapons already held are not taken; game 02.11); held while the cheat is on: applied as soon as the value changes
    * and after every load. 14.12.2026 (S131): the hint is the game's of now (Best only replaces the others) */
 { "cheat.inf_gl", CHEAT_G_WEAPONS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Endless grenade gun", "Бесконечный гранатомёт",
   "The game's bonus for three clears: endless grenades for the grenade gun go into the bag now",
   "Бонус игры за три прохождения: бесконечные гранаты для гранатомёта кладутся в сумку сейчас",
   NULL, NULL, NULL, NULL },
   /* item 0x1A */

 /* --- Items --- */
 { "cheat.pickup", CHEAT_G_ITEMS, CHEAT_SLIDER, 25, 500, 25, 100, -0.01f, 0,
   "Ammo per pickup", "Патронов с находки",
   "How much ammo a pickup gives, and the first contents of emergency boxes. Infinite: shots do not use up ammo",
   "Сколько патронов даёт находка, и первое содержимое аварийных ящиков. Бесконечно - выстрелы не тратят патроны",
   NULL, NULL, NULL, NULL },
   /* on picking up; the kinds below multiply it; clamp to the carry limit; a box's first contents once (not what was stored, not
    * mixing) */
 { "cheat.pickup_hg", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, -0.01f, CHEAT_MORE,
   "Handgun bullets", "Патроны пистолета",
   "Multiplies Ammo per pickup for handgun bullets", "Умножает «Патронов с находки» для патронов пистолета",
   NULL, NULL, NULL, NULL },
   /* 9mm Parabellum and 40S&W */
 { "cheat.pickup_sg", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, -0.01f, CHEAT_MORE,
   "Shotgun shells", "Патроны дробовика",
   "Multiplies Ammo per pickup for shotgun shells", "Умножает «Патронов с находки» для патронов дробовика",
   NULL, NULL, NULL, NULL },
   /* SG and Slag bullets */
 { "cheat.pickup_gl", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, -0.01f, CHEAT_MORE,
   "Grenades", "Гранаты",
   "Multiplies Ammo per pickup for grenades", "Умножает «Патронов с находки» для гранат",
   NULL, NULL, NULL, NULL },
   /* Grenade and Heat bullets */
 { "cheat.pickup_dart", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, -0.01f, CHEAT_MORE,
   "Darts", "Дротики",
   "Multiplies Ammo per pickup for darts", "Умножает «Патронов с находки» для дротиков",
   NULL, NULL, NULL, NULL },
   /* anesthetic and poison darts. 14.12.2026 (S131): the kinds at 0 shown Infinite, as the game's rows */
 { "cheat.heal", CHEAT_G_ITEMS, CHEAT_SLIDER, 25, 300, 25, 100, -0.01f, 0,
   "Healing power", "Сила лечения",
   "How much med paks heal", "Сколько лечат аптечки",
   NULL, NULL, NULL, NULL },
   /* the health added x value / 100 */
 { "cheat.inf_items", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Items not used up", "Предметы не тратятся",
   "Med paks, hemostats and resuscitations stay after use. Mixing still uses them up",
   "Аптечки, гемостатики и реанимации остаются после использования. Смешивание их тратит",
   NULL, NULL, NULL, NULL },
   /* plugs: free_boxes */
 { "cheat.free_boxes", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Boxes without plugs", "Ящики без штекеров",
   "Emergency boxes open without a plug", "Аварийные ящики открываются без штекера",
   NULL, NULL, NULL, NULL },
 { "cheat.all_maps", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "All maps", "Все карты",
   "Every map of the facility at once", "Все карты комплекса сразу",
   NULL, NULL, NULL, NULL },
   /* CB 800C15D0-800C15DA = FFFF */

 /* --- Dinosaurs --- */
 { "cheat.spawn", CHEAT_G_DINOS, CHEAT_SLIDER, 0, 100, 10, 100, 1, CHEAT_NEXT_ROOM,
   "Appearance chance", "Шанс появления",
   "The chance that a dinosaur appears where the game puts it. 0%: no dinosaurs, the scripted scenes stay",
   "Шанс, что динозавр появится там, где его ставит игра. 0% - динозавров нет, сцены по сценарию остаются",
   NULL, NULL, NULL, NULL },
   /* on entering a room: one roll per record for the visit */
 { "cheat.enemy_speed", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 200, 10, 100, -0.01f, 0,
   "Dinosaur speed", "Скорость динозавров",
   "Dinosaurs move faster or slower. Frozen: they stand still, shots still hurt them",
   "Динозавры двигаются быстрее или медленнее. Неподвижны - стоят на месте, выстрелы их по-прежнему ранят",
   NULL, NULL, NULL, NULL },
 { "cheat.follow", CHEAT_G_DINOS, CHEAT_LIST, 0, 2, 1, 0, 0, 0,
   "Follow through doors", "Идут за дверь",
   "Whether dinosaurs follow Regina into the next room. Always: every dinosaur chasing her goes through the door",
   "Идут ли динозавры за Региной в следующую комнату. Всегда - каждый динозавр, который её преследует, проходит в дверь",
   cheat_ch_follow_en, cheat_ch_follow_ru, NULL, NULL },
 { "cheat.freeze", CHEAT_G_DINOS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_EDGE,
   "Frozen dinosaurs", "Динозавры стоят",
   "Dinosaurs stand still; shots still hurt them", "Динозавры стоят на месте; выстрелы их по-прежнему ранят",
   NULL, NULL, NULL, NULL },
   /* the dev runtime has actor_hold; on: wins over enemy_speed. 14.12.2026 (S131): no row - the left end of Dinosaur speed
    * (Frozen), as in the game's menu */
 { "cheat.dino_kind", CHEAT_G_DINOS, CHEAT_LIST, 0, 3, 1, 0, 0, CHEAT_EXPERIMENTAL | CHEAT_NEXT_ROOM,
   "Dinosaur kind", "Вид динозавров",
   "Every dinosaur of a room becomes this kind. Random: each one its own kind, the Tyrannosaurus stays",
   "Все динозавры комнаты становятся этим видом. Случайно - у каждого свой вид, тиранозавр остаётся",
   cheat_ch_dino_kind_en, cheat_ch_dino_kind_ru, NULL, NULL },
   /* GS "Dinosaur Transformation" (800AC9A8...); the game has foreign kinds */

 /* --- Game --- */
 { "cheat.freeze_timers", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Freeze timers", "Таймеры стоят",
   "Countdowns stand still, in Operation Wipe Out too", "Отсчёты стоят, в Operation Wipe Out тоже",
   NULL, NULL, NULL, NULL },
   /* GS 800B696C, 800B6970, 800B6974 */
 { "cheat.stop_clock", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Stop play time", "Время игры стоит",
   "The play time of the ranking stands still", "Время игры для рейтинга стоит",
   NULL, NULL, NULL, NULL },
   /* the clear time: a clear in 5 hours or less opens Operation Wipe Out */
 { "cheat.save_any", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_EXPERIMENTAL | CHEAT_HIDDEN,
   "Save at any door", "Сохранение у любой двери",
   "Not used: DC ME has quick saves (F10, F9)", "Не используется: в DC ME есть быстрые сохранения (F10, F9)",
   NULL, NULL, NULL, NULL },
   /* 01.11.2026 (item 21 review): unused, the key kept */
 { "cheat.unlock", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Unlock extras", "Открыть бонусы",
   "A new game offers every costume, Operation Wipe Out and endless grenades, as after the clears. Your own unlocks stay as they are",
   "Новая игра предлагает все костюмы, Operation Wipe Out и бесконечные гранаты, как после прохождений. Свои открытия не меняются",
   NULL, NULL, NULL, NULL },
   /* the flags of the system data in RAM only: masked out when the game writes the memory card */

 /* --- 01.11.2026 evening (the game's menu): the game's order --- */
 { "cheat.enemy_count", CHEAT_G_DINOS, CHEAT_LIST, 0, 9, 1, 0, 0, CHEAT_NEXT_ROOM,
   "Dinosaur count", "Число динозавров",
   "Up to ten times as many dinosaurs in every room, of the kinds already there. A room has places for 10 creatures: as many come as fit",
   "До десяти раз больше динозавров в каждой комнате, тех же видов, что там есть. В комнате 10 мест для существ: придёт столько, сколько поместится",
   cheat_ch_times_en, cheat_ch_times_ru, NULL, NULL },
   /* as many as the creature slots take. 06.12.2026 (S107): 0..9 - x1..x10, as the game's since 02.11 (0..2 held the player's
    * x4..x10 as x3: shown x3, taken so by a preset and put back so by Ctrl+Z after Reset all; a write of another key kept the
    * file's line) */
 { "cheat.rand_items", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_NEXT_ROOM,
   "Random items", "Случайные предметы",
   "Ammo and healing items lying around become other random ones. Key items stay as in the game",
   "Патроны и лечебные предметы, что лежат в комнатах, становятся другими, случайными. Ключевые предметы - как в игре",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, -0.01f, 0,
   "Dinosaur health", "Здоровье динозавров",
   "How much health every dinosaur has: how many hits it takes to fall. One hit: it falls from the first hit, except the Tyrannosaurus",
   "Сколько здоровья у каждого динозавра: сколько попаданий нужно, чтобы он упал. С одного попадания - падает с первого, кроме тиранозавра",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_raptor", CHEAT_G_DINOS, CHEAT_SLIDER, 0, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Raptor health", "Здоровье рапторов",
   "Multiplies Dinosaur health for raptors", "Умножает «Здоровье динозавров» для рапторов",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_ptera", CHEAT_G_DINOS, CHEAT_SLIDER, 0, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Pteranodon health", "Здоровье птеранодонов",
   "Multiplies Dinosaur health for pteranodons", "Умножает «Здоровье динозавров» для птеранодонов",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_trex", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Tyrannosaurus health", "Здоровье тиранозавра",
   "Multiplies Dinosaur health for the Tyrannosaurus: how many hits it takes to drive it away",
   "Умножает «Здоровье динозавров» для тиранозавра: сколько попаданий нужно, чтобы его прогнать",
   NULL, NULL, NULL, NULL },
   /* 14.12.2026 (S131): the kinds' rows from 0 (One hit for that kind: dc_cheats.c one_hit_kind), the Tyrannosaurus' from 10 -
    * it never falls from one hit; as the game's rows */
 { "cheat.dmg_taken_raptor", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, -0.01f, CHEAT_MORE,
   "Damage from raptors", "Урон от рапторов",
   "Multiplies Damage taken for raptor attacks", "Умножает «Получаемый урон» для ударов рапторов",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_ptera", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, -0.01f, CHEAT_MORE,
   "Damage from pteranodons", "Урон от птеранодонов",
   "Multiplies Damage taken for pteranodon attacks", "Умножает «Получаемый урон» для ударов птеранодонов",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_trex", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, -0.01f, CHEAT_MORE,
   "Damage from the Tyrannosaurus", "Урон от тиранозавра",
   "Multiplies Damage taken for Tyrannosaurus attacks", "Умножает «Получаемый урон» для ударов тиранозавра",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_hg", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Handgun damage", "Урон пистолета",
   "Multiplies Damage dealt for the handgun", "Умножает «Наносимый урон» для пистолета",
   NULL, NULL, NULL, NULL },
   /* by the weapon in hand, byte 0xB94CC */
 { "cheat.dmg_sg", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Shotgun damage", "Урон дробовика",
   "Multiplies Damage dealt for the shotgun, except darts", "Умножает «Наносимый урон» для дробовика, кроме дротиков",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_gl", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Grenade gun damage", "Урон гранатомёта",
   "Multiplies Damage dealt for the grenade gun", "Умножает «Наносимый урон» для гранатомёта",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_dart", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Dart damage", "Урон дротиков",
   "Multiplies Damage dealt for darts", "Умножает «Наносимый урон» для дротиков",
   NULL, NULL, NULL, NULL },
   /* load kind 2..5 */

 /* --- 01.11.2026 (item 21 review) --- */
 { "cheat.game_speed", CHEAT_G_GAME, CHEAT_SLIDER, 50, 300, 25, 100, -0.01f, 0,
   "Game speed", "Скорость игры",
   "The whole game runs faster or slower: Regina, dinosaurs, timers and scenes. The sound goes higher or lower with it",
   "Вся игра идёт быстрее или медленнее: Регина, динозавры, таймеры и сцены. Звук вместе с ней звучит выше или ниже",
   NULL, NULL, NULL, NULL },
   /* logic ticks per second x value / 100; check XA and SPU timing */
 { "cheat.inf_continues", CHEAT_G_REGINA, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Unlimited continues", "Бесконечные продолжения",
   "After a death you can always continue in the same room. Normally the game gives 5, then sends you to the last save",
   "После гибели всегда можно продолжить в той же комнате. Обычно игра даёт 5 продолжений, потом - к последнему сохранению",
   NULL, NULL, NULL, NULL },
   /* GS 800C1530 = 0000 (USA, version not known; probably the continues counter) */
 { "cheat.danger_escape", CHEAT_G_REGINA, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Break free at once", "Вырываться сразу",
   "No button mashing when a dinosaur pins Regina or in DANGER scenes: she breaks free by herself",
   "Не нужно жать кнопки, когда динозавр прижал Регину, и в сценах DANGER: она вырывается сама",
   NULL, NULL, NULL, NULL },
   /* the struggle value pushed to full while the prompt is on screen */

 /* --- 06.12.2026 (S105): the game's rows of 02.11 evening (dc_cheats.c; DC_CHEAT_KINDS5=0 - none, they go as raptors) --- */
 { "cheat.enemy_hp_theri", CHEAT_G_DINOS, CHEAT_SLIDER, 0, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Therizinosaurus health", "Здоровье теризинозавра",
   "Multiplies Dinosaur health for the Therizinosaurus", "Умножает «Здоровье динозавров» для теризинозавра",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_compy", CHEAT_G_DINOS, CHEAT_SLIDER, 0, 1000, 10, 100, -0.01f, CHEAT_MORE,
   "Compsognathus health", "Здоровье компсогнатов",
   "Multiplies Dinosaur health for compsognathus", "Умножает «Здоровье динозавров» для компсогнатов",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_theri", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, -0.01f, CHEAT_MORE,
   "Damage from the Therizinosaurus", "Урон от теризинозавра",
   "Multiplies Damage taken for Therizinosaurus attacks", "Умножает «Получаемый урон» для ударов теризинозавра",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_compy", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, -0.01f, CHEAT_MORE,
   "Damage from compsognathus", "Урон от компсогнатов",
   "Multiplies Damage taken for compsognathus attacks", "Умножает «Получаемый урон» для ударов компсогнатов",
   NULL, NULL, NULL, NULL },

 /* --- 06.12.2026 (S105, the player): the health bars (dc_cheats.c; DC_CHEAT_HPBARS=0 - none); (S106) a list: 0 Off, 1 After
  * damage (Regina's hides 5 s after, a dinosaur's 3 s), 2 Always - the game's DC_OPT_ENUM since 06.12 --- */
 { "cheat.hpbar_regina", CHEAT_G_REGINA, CHEAT_LIST, 0, 2, 1, 0, 0, 0,
   "Health bar", "Шкала здоровья",
   "Regina's health as a bar in the top left corner of the screen. After damage: it appears when she is hurt and hides 5 seconds later",
   "Здоровье Регины - шкалой в левом верхнем углу экрана. После урона: шкала видна, когда Регину ранят, и прячется через 5 секунд",
   cheat_ch_hpbar_en, cheat_ch_hpbar_ru, NULL, NULL },
 { "cheat.hpbar_enemy", CHEAT_G_DINOS, CHEAT_LIST, 0, 2, 1, 0, 0, 0,
   "Health bars", "Шкалы здоровья",
   "A bar over every dinosaur shows how much health it has left. After damage: it appears when the dinosaur is hurt and hides 3 seconds later",
   "Над каждым динозавром - шкала оставшегося у него здоровья. После урона: шкала видна, когда динозавра ранят, и прячется через 3 секунды",
   cheat_ch_hpbar_en, cheat_ch_hpbar_ru, NULL, NULL },

 /* --- 14.12.2026 (S135, the game's since 14.12 evening; the player: "Bodies in the release. Turn it off, make it an item in
  * cheats"): killed dinosaurs stay where they fell, also when Regina comes back to the room (dc_cheats.c cp_*; the game's
  * DC_CHEAT_CORPSES=0 - no key, no row); the game's DC_OPT_BOOL, live: off - no new bodies are kept, those lying in the room
  * stay until Regina leaves it; works only with cheat.on, as every cheat --- */
 { "cheat.corpses", CHEAT_G_DINOS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Bodies stay", "Трупы остаются",
   "Killed dinosaurs stay where they fell, also when Regina comes back to the room",
   "Убитые динозавры лежат там, где упали, и когда Регина возвращается в комнату",
   NULL, NULL, NULL, NULL },
};

/* 01.11.2026 (item 21 review): the order of the window (and the menu): what a player looks for first on top of each group, the
 * cosmetic rows last; each CHEAT_MORE row after the row it multiplies. 14.12.2026 (S131): the order of the game's CHEATS tab; a
 * CHEAT_EDGE key just before the row it is an end of (Health before Damage taken) */
const int g_cheat_order[] = {
    CHEAT_ON,
    CHEAT_HEALTH, CHEAT_DMG_TAKEN, CHEAT_DMG_TAKEN_RAPTOR, CHEAT_DMG_TAKEN_PTERA, CHEAT_DMG_TAKEN_TREX, CHEAT_DMG_TAKEN_THERI,
    CHEAT_DMG_TAKEN_COMPY, CHEAT_REGEN, CHEAT_NO_BLEED, CHEAT_HPBAR_REGINA,
    CHEAT_INF_CONTINUES, CHEAT_DANGER_ESCAPE, CHEAT_SPEED, CHEAT_COSTUME, CHEAT_PLAY_AS,
    CHEAT_NO_RELOAD, CHEAT_DMG_DEALT, CHEAT_DMG_HG, CHEAT_DMG_SG, CHEAT_DMG_GL, CHEAT_DMG_DART,
    CHEAT_RAPID_FIRE, CHEAT_ALL_WEAPONS, CHEAT_INF_GL,
    CHEAT_INF_ITEMS, CHEAT_FREE_BOXES, CHEAT_HEAL, CHEAT_INF_AMMO, CHEAT_PICKUP, CHEAT_PICKUP_HG, CHEAT_PICKUP_SG, CHEAT_PICKUP_GL,
    CHEAT_PICKUP_DART, CHEAT_RAND_ITEMS, CHEAT_ALL_MAPS,
    CHEAT_UNSEEN, CHEAT_ONE_HIT, CHEAT_ENEMY_HP, CHEAT_ENEMY_HP_RAPTOR, CHEAT_ENEMY_HP_PTERA, CHEAT_ENEMY_HP_TREX,
    CHEAT_ENEMY_HP_THERI, CHEAT_ENEMY_HP_COMPY, CHEAT_HPBAR_ENEMY, CHEAT_SPAWN,
    CHEAT_ENEMY_COUNT, CHEAT_FOLLOW, CHEAT_CORPSES, CHEAT_FREEZE, CHEAT_ENEMY_SPEED, CHEAT_DINO_KIND,
    CHEAT_FREEZE_TIMERS, CHEAT_STOP_CLOCK, CHEAT_UNLOCK, CHEAT_GAME_SPEED, CHEAT_SAVE_ANY,
};

/* the rows match the enum, the order has each once (a compile error otherwise; the probe checks each is there once) */
typedef char cheat_defs_count_check[(sizeof g_cheat_defs / sizeof g_cheat_defs[0]) == CHEAT_COUNT ? 1 : -1];
typedef char cheat_order_count_check[(sizeof g_cheat_order / sizeof g_cheat_order[0]) == CHEAT_COUNT ? 1 : -1];

#endif /* CHEATS_DEF_IMPL */

#ifdef __cplusplus
}
#endif
#endif /* CHEATS_DEF_H */
