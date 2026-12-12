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
 *
 * The game's settings menu (a CHEATS page, later) can take the table as it is - the fields are those of DcOpt:
 *   id = key, title = title_en, hint = hint_en, page = the CHEATS page, lo / hi / step / def as they are, pct = pct,
 *   type = DC_OPT_BOOL (CHEAT_TOGGLE), DC_OPT_FLOAT (CHEAT_SLIDER), DC_OPT_ENUM (CHEAT_LIST, choices = choices_en);
 *   06.12.2026 (S107 review): but not Fire speed and Dinosaur count - the game's rows are DC_OPT_INT 1..10 with their own get
 *   and set (main.cpp opt_chz_fire_*, opt_chz_count_*): Fire speed's value is not its choice's index;
 *   a DC_OPT_HEADER row with g_cheat_groups[group] before each group; cheat.on (group CHEAT_G_MAIN) first.
 *   01.11.2026 (item 21 review): the rows go in g_cheat_order (the enum keeps the file's and the game's numbers); a CHEAT_MORE
 *   row multiplies the row before it that is not CHEAT_MORE (shown under it, "more" of its group); CHEAT_HIDDEN rows are not
 *   shown (a key kept unused). The _ru strings are the Russian of the studio (dc_tr of the game can take them).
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
    CHEAT_COUNT
};

typedef struct CheatDef {
    const char  *key;                    /* the key in dc_cheats.cfg, "cheat.inf_ammo" */
    int          group;                  /* CheatGroup */
    CheatType    type;
    float        lo, hi, step, def;
    float        pct;                    /* sliders: shown as value x pct with "%" (as DcOpt); 0 - the number and its unit */
    unsigned     flags;                  /* CHEAT_EXPERIMENTAL | CHEAT_NEXT_ROOM | CHEAT_MORE | CHEAT_HIDDEN */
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

static const char *cheat_ch_health_en[] = {"Normal", "Always full", "No damage", NULL};
static const char *cheat_ch_health_ru[] = {"Обычно", "Всегда полное", "Без урона", NULL};
static const char *cheat_ch_costume_en[] = {"As chosen", "Normal", "Army", "Battle", "Ancient", NULL};
static const char *cheat_ch_costume_ru[] = {"Как выбрано", "Обычный", "Армейский", "Боевой", "Древний", NULL};
static const char *cheat_ch_play_as_en[] = {"Regina", "Gail", "Rick", "Kirk", "Tom", NULL};
static const char *cheat_ch_play_as_ru[] = {"Регина", "Гейл", "Рик", "Кирк", "Том", NULL};
static const char *cheat_ch_follow_en[] = {"As in game", "Never", "Always", NULL};
static const char *cheat_ch_follow_ru[] = {"Как в игре", "Никогда", "Всегда", NULL};
static const char *cheat_ch_dino_kind_en[] = {"As in game", "Raptors", "Pteranodons", "Random", NULL};
static const char *cheat_ch_dino_kind_ru[] = {"Как в игре", "Рапторы", "Птеранодоны", "Случайно", NULL};
static const char *cheat_ch_all_weapons_en[] = {"Off", "All", "Best only", NULL};
static const char *cheat_ch_all_weapons_ru[] = {"Выкл.", "Все", "Только лучшие", NULL};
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
    {"Dinosaurs", "Динозавры", "By kind", "По видам"},
    {"Game", "Игра", NULL, NULL},
};

const CheatDef g_cheat_defs[] = {
 { "cheat.on", CHEAT_G_MAIN, CHEAT_TOGGLE, 0, 1, 1, 1, 0, 0,
   "Cheats on", "Читы включены",
   "Off: every cheat is off in the game, the values stay", "Выкл.: в игре все читы выключены, значения остаются",
   NULL, NULL, NULL, NULL },

 /* --- Regina --- */
 { "cheat.health", CHEAT_G_REGINA, CHEAT_LIST, 0, 2, 1, 0, 0, 0,
   "Health", "Здоровье",
   "Always full: health is full again after every hit. No damage: hits do nothing",
   "Всегда полное: после удара здоровье снова полное. Без урона: удары ничего не делают",
   cheat_ch_health_en, cheat_ch_health_ru, NULL, NULL },
   /* every frame to the maximum (GS 800B9574 = 04B0; 800AE1DC = 04B0 - another version); No damage - without the knockback too.
    * Not Normal: wins over dmg_taken (and its kinds); Always full also over regen */
 { "cheat.dmg_taken", CHEAT_G_REGINA, CHEAT_SLIDER, 10, 300, 10, 100, 1, 0,
   "Damage taken", "Получаемый урон",
   "How hard the dinosaurs hit (Health: Normal)", "Сила ударов динозавров (при «Здоровье: Обычно»)",
   NULL, NULL, NULL, NULL },
   /* the health lost in a frame x value / 100 x the attacker's kind row / 100 */
 { "cheat.regen", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 10, 0.5f, 0, 0, 0,
   "Regeneration", "Регенерация",
   "Health comes back by itself, up to full. 1%/s - empty to full in 100 s",
   "Здоровье прибывает само, до полного. 1 %/с - от нуля до полного за 100 с",
   NULL, NULL, "%/s", "%/с" },
   /* 01.11.2026 (item 21 review): a share of full health per second - hp += max x value / 100 per second (was HP/s) */
 { "cheat.no_bleed", CHEAT_G_REGINA, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "No bleeding", "Без кровотечения",
   "Regina never bleeds", "Кровотечения нет",
   NULL, NULL, NULL, NULL },
   /* the bleeding flag cleared every frame */
 { "cheat.speed", CHEAT_G_REGINA, CHEAT_SLIDER, 50, 200, 5, 100, 1, CHEAT_EXPERIMENTAL,
   "Move speed", "Скорость движения",
   "Walking and running faster or slower", "Ходьба и бег быстрее или медленнее",
   NULL, NULL, NULL, NULL },
   /* collisions */
 { "cheat.costume", CHEAT_G_REGINA, CHEAT_LIST, 0, 4, 1, 0, 0, CHEAT_NEXT_ROOM,
   "Costume", "Костюм",
   "The game's own costumes (usually opened by finishing it)", "Костюмы самой игры (обычно открываются прохождением)",
   cheat_ch_costume_en, cheat_ch_costume_ru, NULL, NULL },
 { "cheat.play_as", CHEAT_G_REGINA, CHEAT_LIST, 0, 4, 1, 0, 0, CHEAT_EXPERIMENTAL | CHEAT_NEXT_ROOM,
   "Play as", "Играть за",
   "Another hero's look with Regina's moves", "Облик другого героя с движениями Регины",
   cheat_ch_play_as_en, cheat_ch_play_as_ru, NULL, NULL },
   /* Regina's mesh replaced, as the mods do; not Regina: wins over costume */
 { "cheat.unseen", CHEAT_G_DINOS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_EXPERIMENTAL,
   "Invisible to dinosaurs", "Невидимость для динозавров",
   "Dinosaurs do not notice Regina", "Динозавры не замечают Регину",
   NULL, NULL, NULL, NULL },
   /* the AI */

 /* --- Weapons --- */
 { "cheat.inf_ammo", CHEAT_G_WEAPONS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Infinite ammo", "Бесконечные патроны",
   "Neither the magazine nor the spare ammo runs down", "Не убывают ни магазин, ни запас патронов",
   NULL, NULL, NULL, NULL },
   /* the runtime has dc_ammo_* (memory.c); GS 80062708 patches the code - needs a hook. On: wins over no_reload and pickup */
 { "cheat.no_reload", CHEAT_G_WEAPONS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "No reload", "Без перезарядки",
   "The magazine never empties: each shot takes from the spare ammo, no reloading",
   "Магазин не пустеет: выстрел берёт из запаса, перезаряжать не нужно",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_dealt", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 500, 10, 100, 1, 0,
   "Damage dealt", "Наносимый урон",
   "How hard your shots hit", "Сила своих выстрелов",
   NULL, NULL, NULL, NULL },
   /* the enemy's health lost in a frame x value / 100 x the weapon row / 100 */
 { "cheat.one_hit", CHEAT_G_WEAPONS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "One-hit kills", "С одного попадания",
   "An enemy falls from the first hit. The Tyrannosaurus scenes stay as in the game",
   "Враг падает с первого попадания. Сцены с тиранозавром - как в игре",
   NULL, NULL, NULL, NULL },
   /* on: wins over dmg_dealt, the weapon rows and enemy_hp for every dinosaur but the Tyrannosaurus */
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
   "Weapons at once. Best only: the fully upgraded handgun, shotgun and grenade gun; weapons you have stay",
   "Оружие сразу. Только лучшие: полностью улучшенные пистолет, дробовик и гранатомёт; взятое оружие остаётся",
   cheat_ch_all_weapons_en, cheat_ch_all_weapons_ru, NULL, NULL },
   /* 1: GS 800B6210 = 07FE (all ten entries; CB 800C15A8 = FFFF); 2: HG Custom + Sight, SG Custom + Stock, GG Custom
    * (weapons already held are not taken; game 02.11); held while the cheat is on: applied as soon as the value changes
    * and after every load */
 { "cheat.inf_gl", CHEAT_G_WEAPONS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Endless grenade gun", "Бесконечный гранатомёт",
   "The game's bonus for three clears: the Infinite Grenades item put in the bag now",
   "Бонус игры за три прохождения: бесконечные гранаты кладутся в сумку сейчас",
   NULL, NULL, NULL, NULL },
   /* item 0x1A */

 /* --- Items --- */
 { "cheat.pickup", CHEAT_G_ITEMS, CHEAT_SLIDER, 25, 500, 25, 100, 1, 0,
   "Ammo per pickup", "Патронов с находки",
   "How much ammo one find gives, the first contents of boxes too (not what you stored, not mixing)",
   "Сколько патронов даёт находка, и первое содержимое ящиков (не то, что положил сам, и не смешивание)",
   NULL, NULL, NULL, NULL },
   /* on picking up; the kinds below multiply it; clamp to the carry limit; a box's first contents once */
 { "cheat.pickup_hg", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, 1, CHEAT_MORE,
   "Handgun ammo", "Патроны пистолета",
   "9mm Parabellum and 40S&W", "9mm Parabellum и 40S&W",
   NULL, NULL, NULL, NULL },
 { "cheat.pickup_sg", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, 1, CHEAT_MORE,
   "Shotgun ammo", "Патроны дробовика",
   "SG and Slag bullets", "Патроны SG и Slag",
   NULL, NULL, NULL, NULL },
 { "cheat.pickup_gl", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, 1, CHEAT_MORE,
   "Grenade gun ammo", "Заряды гранатомёта",
   "Grenade and Heat bullets", "Заряды Grenade и Heat",
   NULL, NULL, NULL, NULL },
 { "cheat.pickup_dart", CHEAT_G_ITEMS, CHEAT_SLIDER, 0, 300, 25, 100, 1, CHEAT_MORE,
   "Darts", "Дротики",
   "Anesthetic and poison darts", "Снотворные и ядовитые дротики",
   NULL, NULL, NULL, NULL },
 { "cheat.heal", CHEAT_G_ITEMS, CHEAT_SLIDER, 25, 300, 25, 100, 1, 0,
   "Healing power", "Сила лечения",
   "How much the med paks heal", "Сколько лечат аптечки",
   NULL, NULL, NULL, NULL },
   /* the health added x value / 100 */
 { "cheat.inf_items", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Items not used up", "Предметы не тратятся",
   "Med paks, hemostats, resuscitations and mixing aids are not used up. Mixing still uses them",
   "Аптечки, гемостатики, реанимации и добавки не тратятся. Смешивание их тратит",
   NULL, NULL, NULL, NULL },
   /* plugs: free_boxes */
 { "cheat.free_boxes", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Boxes without plugs", "Ящики без штекеров",
   "Emergency boxes open without a plug, plugs are not used up", "Аварийные ящики открываются без штекера, штекеры не тратятся",
   NULL, NULL, NULL, NULL },
 { "cheat.all_maps", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "All maps", "Все карты",
   "Every map of the facility at once", "Все карты комплекса сразу",
   NULL, NULL, NULL, NULL },
   /* CB 800C15D0-800C15DA = FFFF */

 /* --- Dinosaurs --- */
 { "cheat.spawn", CHEAT_G_DINOS, CHEAT_SLIDER, 0, 100, 10, 100, 1, CHEAT_NEXT_ROOM,
   "Spawn chance", "Шанс появления",
   "Share of the game's dinosaurs that appear: 100% - as in the game, 0% - none. Scripted scenes stay",
   "Доля динозавров игры, которые появляются: 100 % - как в игре, 0 % - ни одного. Сцены по сценарию остаются",
   NULL, NULL, NULL, NULL },
   /* on entering a room: one roll per record for the visit */
 { "cheat.enemy_speed", CHEAT_G_DINOS, CHEAT_SLIDER, 50, 200, 5, 100, 1, CHEAT_EXPERIMENTAL,
   "Dinosaur speed", "Скорость динозавров",
   "Dinosaurs move faster or slower", "Динозавры двигаются быстрее или медленнее",
   NULL, NULL, NULL, NULL },
 { "cheat.follow", CHEAT_G_DINOS, CHEAT_LIST, 0, 2, 1, 0, 0, 0,
   "Follow through doors", "Идут за дверь",
   "Whether dinosaurs follow Regina into the next room", "Идут ли динозавры за Региной в следующую комнату",
   cheat_ch_follow_en, cheat_ch_follow_ru, NULL, NULL },
 { "cheat.freeze", CHEAT_G_DINOS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Frozen dinosaurs", "Динозавры стоят",
   "Dinosaurs stand still", "Динозавры стоят на месте",
   NULL, NULL, NULL, NULL },
   /* the dev runtime has actor_hold; on: wins over enemy_speed */
 { "cheat.dino_kind", CHEAT_G_DINOS, CHEAT_LIST, 0, 3, 1, 0, 0, CHEAT_EXPERIMENTAL | CHEAT_NEXT_ROOM,
   "Dinosaur kind", "Вид динозавров",
   "Every dinosaur of a room becomes this kind. Random: each its own, the Tyrannosaurus stays",
   "Все динозавры комнаты становятся этим видом. Случайно: у каждого свой, тиранозавр остаётся",
   cheat_ch_dino_kind_en, cheat_ch_dino_kind_ru, NULL, NULL },
   /* GS "Dinosaur Transformation" (800AC9A8...); the game has foreign kinds */

 /* --- Game --- */
 { "cheat.freeze_timers", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Freeze countdowns", "Отсчёты стоят",
   "Event countdowns and Operation Wipe Out mission time stand still", "Отсчёты событий и время миссий Operation Wipe Out стоят",
   NULL, NULL, NULL, NULL },
   /* GS 800B696C, 800B6970, 800B6974 */
 { "cheat.stop_clock", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Freeze clear time", "Время прохождения стоит",
   "The clear time does not grow. A clear in 5 hours or less opens Operation Wipe Out",
   "Время прохождения не растёт. Прохождение за 5 часов и быстрее открывает Operation Wipe Out",
   NULL, NULL, NULL, NULL },
 { "cheat.save_any", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_EXPERIMENTAL | CHEAT_HIDDEN,
   "Save at any door", "Сохранение у любой двери",
   "Not used: DC ME has quick saves (F10, F9)", "Не используется: в DC ME есть быстрые сохранения (F10, F9)",
   NULL, NULL, NULL, NULL },
   /* 01.11.2026 (item 21 review): unused, the key kept */
 { "cheat.unlock", CHEAT_G_GAME, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Unlock extras", "Открыть бонусы",
   "Costumes, Operation Wipe Out and the endless grenade gun are open while this is on. Your own unlocks stay as they are",
   "Костюмы, Operation Wipe Out и бесконечный гранатомёт открыты, пока включено. Свои открытия не меняются",
   NULL, NULL, NULL, NULL },
   /* the flags of the system data in RAM only: masked out when the game writes the memory card */

 /* --- 01.11.2026 evening (the game's menu): the game's order --- */
 { "cheat.enemy_count", CHEAT_G_DINOS, CHEAT_LIST, 0, 9, 1, 0, 0, CHEAT_NEXT_ROOM,
   "Dinosaur count", "Число динозавров",
   "Up to ten times as many dinosaurs in every room, of the kinds already there. A room has places for 10 creatures: as many come as fit",
   "В каждой комнате до десяти раз больше динозавров тех же видов. В комнате 10 мест для существ: появляется столько, сколько поместится",
   cheat_ch_times_en, cheat_ch_times_ru, NULL, NULL },
   /* as many as the creature slots take. 06.12.2026 (S107): 0..9 - x1..x10, as the game's since 02.11 (0..2 held the player's
    * x4..x10 as x3: shown x3, taken so by a preset and put back so by Ctrl+Z after Reset all; a write of another key kept the
    * file's line) */
 { "cheat.rand_items", CHEAT_G_ITEMS, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_NEXT_ROOM,
   "Random items", "Случайные предметы",
   "The ammo and healing items lying in rooms are other, random ones. Key items stay",
   "Патроны и лечебные предметы в комнатах - другие, случайные. Ключевые предметы как в игре",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, 0,
   "Dinosaur health", "Здоровье динозавров",
   "How many hits a dinosaur takes to fall", "Сколько попаданий нужно, чтобы динозавр упал",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_raptor", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Raptor health", "Здоровье рапторов",
   "Raptors only", "Только рапторы",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_ptera", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Pteranodon health", "Здоровье птеранодонов",
   "Pteranodons only", "Только птеранодоны",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_trex", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Tyrannosaurus health", "Здоровье тиранозавра",
   "How many hits drive it away", "Сколько попаданий, чтобы прогнать",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_raptor", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, 1, CHEAT_MORE,
   "Damage from raptors", "Урон от рапторов",
   "Raptors only", "Только рапторы",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_ptera", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, 1, CHEAT_MORE,
   "Damage from pteranodons", "Урон от птеранодонов",
   "Pteranodons only", "Только птеранодоны",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_trex", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, 1, CHEAT_MORE,
   "Damage from the Tyrannosaurus", "Урон от тиранозавра",
   "The Tyrannosaurus only", "Только тиранозавр",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_hg", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Handgun damage", "Урон пистолета",
   "The handgun only", "Только пистолет",
   NULL, NULL, NULL, NULL },
   /* by the weapon in hand, byte 0xB94CC */
 { "cheat.dmg_sg", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Shotgun damage", "Урон дробовика",
   "The shotgun, without darts", "Дробовик, без дротиков",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_gl", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Grenade gun damage", "Урон гранатомёта",
   "The grenade gun only", "Только гранатомёт",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_dart", CHEAT_G_WEAPONS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Dart damage", "Урон дротиков",
   "Darts (the shotgun fires them)", "Дротики (их стреляет дробовик)",
   NULL, NULL, NULL, NULL },
   /* load kind 2..5 */

 /* --- 01.11.2026 (item 21 review) --- */
 { "cheat.game_speed", CHEAT_G_GAME, CHEAT_SLIDER, 50, 300, 25, 100, 1, CHEAT_EXPERIMENTAL,
   "Game speed", "Скорость игры",
   "The whole game runs faster or slower: Regina, dinosaurs, timers. Sound may drift",
   "Вся игра быстрее или медленнее: Регина, динозавры, таймеры. Звук может отставать",
   NULL, NULL, NULL, NULL },
   /* logic ticks per second x value / 100; check XA and SPU timing */
 { "cheat.inf_continues", CHEAT_G_REGINA, CHEAT_TOGGLE, 0, 1, 1, 0, 0, 0,
   "Unlimited continues", "Бесконечные продолжения",
   "After a death you always continue in the same room. The game gives 5, then sends you to the last save",
   "После гибели всегда продолжаешь в той же комнате. В игре 5 продолжений, потом - к последнему сохранению",
   NULL, NULL, NULL, NULL },
   /* GS 800C1530 = 0000 (USA, version not known; probably the continues counter) */
 { "cheat.danger_escape", CHEAT_G_REGINA, CHEAT_TOGGLE, 0, 1, 1, 0, 0, CHEAT_EXPERIMENTAL,
   "Break free at once", "Вырываться сразу",
   "DANGER button mashing is won at once", "Сцены DANGER (жать кнопки) проходятся сразу",
   NULL, NULL, NULL, NULL },
   /* the struggle value pushed to full while the prompt is on screen */

 /* --- 06.12.2026 (S105): the game's rows of 02.11 evening (dc_cheats.c; DC_CHEAT_KINDS5=0 - none, they go as raptors) --- */
 { "cheat.enemy_hp_theri", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Therizinosaurus health", "Здоровье теризинозавра",
   "The Therizinosaurus only", "Только теризинозавр",
   NULL, NULL, NULL, NULL },
 { "cheat.enemy_hp_compy", CHEAT_G_DINOS, CHEAT_SLIDER, 10, 1000, 10, 100, 1, CHEAT_MORE,
   "Compsognathus health", "Здоровье компсогнатов",
   "Compsognathi only", "Только компсогнаты",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_theri", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, 1, CHEAT_MORE,
   "Damage from the Therizinosaurus", "Урон от теризинозавра",
   "The Therizinosaurus only", "Только теризинозавр",
   NULL, NULL, NULL, NULL },
 { "cheat.dmg_taken_compy", CHEAT_G_REGINA, CHEAT_SLIDER, 0, 300, 10, 100, 1, CHEAT_MORE,
   "Damage from compsognathi", "Урон от компсогнатов",
   "Compsognathi only", "Только компсогнаты",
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
};

/* 01.11.2026 (item 21 review): the order of the window (and the menu): what a player looks for first on top of each group, the
 * cosmetic rows last; each CHEAT_MORE row after the row it multiplies */
const int g_cheat_order[] = {
    CHEAT_ON,
    CHEAT_HEALTH, CHEAT_DMG_TAKEN, CHEAT_DMG_TAKEN_RAPTOR, CHEAT_DMG_TAKEN_PTERA, CHEAT_DMG_TAKEN_TREX, CHEAT_DMG_TAKEN_THERI,
    CHEAT_DMG_TAKEN_COMPY, CHEAT_REGEN, CHEAT_NO_BLEED, CHEAT_HPBAR_REGINA,
    CHEAT_INF_CONTINUES, CHEAT_DANGER_ESCAPE, CHEAT_SPEED, CHEAT_COSTUME, CHEAT_PLAY_AS,
    CHEAT_INF_AMMO, CHEAT_NO_RELOAD, CHEAT_ONE_HIT, CHEAT_DMG_DEALT, CHEAT_DMG_HG, CHEAT_DMG_SG, CHEAT_DMG_GL, CHEAT_DMG_DART,
    CHEAT_RAPID_FIRE, CHEAT_ALL_WEAPONS, CHEAT_INF_GL,
    CHEAT_INF_ITEMS, CHEAT_FREE_BOXES, CHEAT_HEAL, CHEAT_PICKUP, CHEAT_PICKUP_HG, CHEAT_PICKUP_SG, CHEAT_PICKUP_GL, CHEAT_PICKUP_DART,
    CHEAT_RAND_ITEMS, CHEAT_ALL_MAPS,
    CHEAT_FREEZE, CHEAT_UNSEEN, CHEAT_ENEMY_HP, CHEAT_ENEMY_HP_RAPTOR, CHEAT_ENEMY_HP_PTERA, CHEAT_ENEMY_HP_TREX,
    CHEAT_ENEMY_HP_THERI, CHEAT_ENEMY_HP_COMPY, CHEAT_HPBAR_ENEMY, CHEAT_SPAWN,
    CHEAT_ENEMY_COUNT, CHEAT_FOLLOW, CHEAT_ENEMY_SPEED, CHEAT_DINO_KIND,
    CHEAT_GAME_SPEED, CHEAT_FREEZE_TIMERS, CHEAT_STOP_CLOCK, CHEAT_UNLOCK, CHEAT_SAVE_ANY,
};

/* the rows match the enum, the order has each once (a compile error otherwise; the probe checks each is there once) */
typedef char cheat_defs_count_check[(sizeof g_cheat_defs / sizeof g_cheat_defs[0]) == CHEAT_COUNT ? 1 : -1];
typedef char cheat_order_count_check[(sizeof g_cheat_order / sizeof g_cheat_order[0]) == CHEAT_COUNT ? 1 : -1];

#endif /* CHEATS_DEF_IMPL */

#ifdef __cplusplus
}
#endif
#endif /* CHEATS_DEF_H */
