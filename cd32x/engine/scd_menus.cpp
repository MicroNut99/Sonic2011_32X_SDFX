// SDFX R19 (the owner's videos of 29 Dec, 17:17 and 17:18): the entries of the game's own menus that the 2011 game left
// to its PC or phone. On the console LEADERBOARDS, ACHIEVEMENTS, HOW TO PLAY, CONTROLS and SETTINGS did nothing, and EXIT
// GAME ended the program: "MAIN RETURNED" on a black screen. Now:
//   HOW TO PLAY   the game's Help screen (the 2011 engine has it commented out)
//   CONTROLS      the Help screen, at its page of the controls
//   SETTINGS      the port's Options Menu (B there: the Main Menu)
//   LEADERBOARDS  the Time Attack screen: the best times are there
//   ACHIEVEMENTS  the game's twelve, with those that are done - kept in the save (its slot 47, free in the 2011 game)
//   EXIT GAME     the title screen: a cartridge has nothing to exit to
// As scd_movie.cpp: behind the rest of the engine in the cart, whose code stays where it was (docs/SDFX.md R18): the
// Makefile gives the engine's own functions other names (..._r17) and these take their places.
#include "../../engine/RetroEngine.hpp"
#define MN_FN __attribute__((section("movie_text"), noinline))
#define MN_TX __attribute__((section("movie_data")))
void callback_r17(RetroEngine *e, int id) __asm__("__ZN11RetroEngine12Callback_r17Ei");
void ReadUserdata_r17();
void SetAchievement_r17(int id, int done);
void LoadTextFile_r17(TextMenu *menu, const char *filePath, byte mapCode);
void ProcessStageSelect_r17();
/* a word past the engine's zeroed arrays (engine_sdfx.ld): not cleared at the start - the upper half says it is in use */
#define MN_WORD (*(volatile unsigned int *)0x0603D3F8)
#define MN_TAG 0x4D4E0000u
enum { MN_DONE = 0x0FFF /* achievements the save has not yet */, MN_CONTROLS = 0x1000, MN_LIST = 0x2000, MN_MADE = 0x4000 };
static const int mnSlot = 47;
static const char mnNames[12][24] MN_TX = {
    "88 Miles Per Hour", "Just One Hug is Enough", "Paradise Found", "Take the High Road", "King of the Rings", "Statue Saviour",
    "Heavy Metal", "All Stages Clear", "Treasure Hunter", "Dr Eggman Got Served", "Just In Time", "Saviour of the Planet",
};
static const char mnText[3][16] MN_TX = { "ACHIEVEMENTS", " ", "B: MAIN MENU" };
static const char mnAttract[] MN_TX = "Options.AttractMode";
MN_FN static unsigned int mn_word()
{
    const unsigned int w = MN_WORD;
    return (w & 0xFFFF0000u) == MN_TAG ? w : MN_TAG;
}
MN_FN static void mn_go(int position) /* a scene of the presentation list: 0 title, 1 menu, 2 time attack, 6 help */
{
    activeStageList   = STAGELIST_PRESENTATION;
    stageListPosition = position;
    stageMode         = STAGEMODE_LOAD;
    Engine.gameMode   = ENGINE_MAINGAME;
}
MN_FN void RetroEngine::Callback(int id)
{
    switch (id) {
        case CALLBACK_RETURNSTORE_SELECTED:
        case CALLBACK_EXIT_SELECTED:
        case CALLBACK_BUY_FULL_GAME_SELECTED: mn_go(0); break;
        case CALLBACK_PRIVACY_SELECTED: MN_WORD = mn_word() | MN_CONTROLS; mn_go(6); break; /* (on the PC: Controls) */
        case CALLBACK_TERMS_SELECTED: MN_WORD = mn_word() & ~MN_CONTROLS; mn_go(6); break;  /* (on the PC: How to play) */
        case CALLBACK_SETTINGS_SELECTED: gameMode = ENGINE_INITDEVMENU; break;
        default: callback_r17(this, id); break;
    }
}
/* the scripts' LoadOnlineMenu (Userdata.hpp: both kinds end here), else the engine's own at the start */
MN_FN void ReadUserdata()
{
    if (Engine.gameMode != ENGINE_MAINGAME || activeStageList != STAGELIST_PRESENTATION || stageListPosition != 1 || stageMode == STAGEMODE_LOAD) {
        ReadUserdata_r17();
        return;
    }
    if (scriptEng.operands[0] == ONLINEMENU_LEADERBOARDS)
        mn_go(2);
    else {
        MN_WORD         = (mn_word() | MN_LIST) & ~(unsigned int)MN_MADE;
        Engine.gameMode = ENGINE_SCRIPTERROR; /* (the engine's page of text; ProcessStageSelect below) */
    }
}
MN_FN void SetAchievement(int id, int done)
{
    if (GetGlobalVariableByName(mnAttract)) /* (a demo of the title earns nothing) */
        return;
    if (!Engine.trialMode && !debugMode && id >= 0 && id < 12 && done >= 100 && !(saveRAM[mnSlot] >> id & 1))
        MN_WORD = mn_word() | 1u << id;
    SetAchievement_r17(id, done);
}
/* (scd_movie.cpp, a scene's load begins) what was earned goes into the save there: the screen is dark, no frame waits */
MN_FN void scd_menus_loading()
{
    const unsigned int w = mn_word();
    if (!(w & MN_DONE))
        return;
    ReadSaveRAMData();
    saveRAM[mnSlot] |= (int)(w & MN_DONE);
    WriteSaveRAMData();
    MN_WORD = w & ~(unsigned int)MN_DONE;
}
MN_FN void LoadTextFile(TextMenu *menu, const char *filePath, byte mapCode)
{
    const unsigned int w = mn_word();
    /* "Data/Game/EN_Help/SCD_Pg1_EN.txt": the Help starts - CONTROLS wants its page 4 */
    if ((w & MN_CONTROLS) && filePath[22] == 'P' && filePath[23] == 'g' && filePath[24] == '1') {
        MN_WORD = w & ~(unsigned int)MN_CONTROLS;
        ((char *)filePath)[24]               = '4';
        objectEntityList[objectLoop].values[3] = 3;
        objectEntityList[objectLoop].values[2] = 3 * 512;
        yScrollOffset                          = 3 * 512;
    }
    LoadTextFile_r17(menu, filePath, mapCode);
}
MN_FN static void mn_list()
{
    ReadSaveRAMData();
    const unsigned int done = (unsigned int)saveRAM[mnSlot] | (mn_word() & MN_DONE);
    SetupTextMenu(&gameMenu[0], 0);
    AddTextMenuEntry(&gameMenu[0], mnText[0]);
    AddTextMenuEntry(&gameMenu[0], mnText[1]);
    for (int i = 0; i < 12; ++i) {
        char line[32];
        int n = 0;
        for (; mnNames[i][n]; ++n) line[n] = mnNames[i][n];
        while (n < 26) line[n++] = ' ';
        const bool d = done >> i & 1;
        line[n++] = d ? 'D' : ' ', line[n++] = d ? 'O' : '-', line[n++] = d ? 'N' : '-', line[n++] = d ? 'E' : ' ', line[n] = 0;
        AddTextMenuEntry(&gameMenu[0], line);
        AddTextMenuEntry(&gameMenu[0], mnText[1]);
    }
    AddTextMenuEntry(&gameMenu[0], mnText[2]);
    gameMenu[0].alignment        = 2;
    gameMenu[0].selectionCount   = 1;
    gameMenu[0].selection1       = 0;
    gameMenu[0].visibleRowCount  = 0;
    gameMenu[0].visibleRowOffset = 0;
}
MN_FN void ProcessStageSelect()
{
    const int was = stageMode;
    if (was != DEVMENU_SCRIPTERROR || !(mn_word() & MN_LIST)) {
        ProcessStageSelect_r17();
        if (was == DEVMENU_MAIN && stageMode == DEVMENU_MAIN && Engine.gameMode == ENGINE_DEVMENU && keyPress.B) { /* (B did
                                                                       nothing in the Options Menu) */
            ClearGraphicsData();
            ClearAnimationData();
            mn_go(1);
        }
        return;
    }
    ClearScreen(0xF0);
    plat_menu_clear();
    keyDown.start = keyDown.B = keyDown.up = keyDown.down = false;
    CheckKeyDown(&keyDown, 0xFF);
    CheckKeyPress(&keyPress, 0xFF);
    if (!(mn_word() & MN_MADE)) { /* (its first frame) */
        mn_list();
        MN_WORD = mn_word() | MN_MADE;
    }
    DrawTextMenu(&gameMenu[0], SCREEN_CENTERX, 8);
    if (keyPress.B || keyPress.A || keyPress.C || keyPress.start) {
        MN_WORD = mn_word() & ~(unsigned int)(MN_LIST | MN_MADE);
        ClearGraphicsData();
        ClearAnimationData();
        mn_go(1);
    }
}
