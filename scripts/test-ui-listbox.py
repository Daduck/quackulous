"""Run UI input/selection checks with cl (Developer Shell) or gcc, no game process."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SHARED = (ROOT / "src/ui/ui_shared.c").read_text(encoding="utf-8")
MAIN = (ROOT / "src/ui/ui_main.c").read_text(encoding="utf-8")


def functions(source, names):
    """Use production functions directly, with no renderer, engine or VM linkage."""
    for name in names.split():
        match = re.search(r"^[\w ]+\b" + name + r"\([^;{]*?\)\s*\{.*?^\}", source, re.M | re.S)
        if not match:
            raise ValueError(f"Missing function {name}")
        yield match[0]


HARNESS = r"""
#include "src/ui/ui_local.h"
#include <stdio.h>

uiInfo_t uiInfo;
displayContextDef_t *DC = &uiInfo.uiDC;
static itemDef_t *g_comboBoxItem, *itemCapture;
static float oldComboBoxY, oldComboBoxH;
static int count = 4, selected, actions, commands, failures;
static const char *cvar;
static const char *stages;
static menuDef_t focused;
static int reloads, closed;

#define CHECK(expr) do { if (!(expr)) { ++failures; fprintf(stderr, "FAIL %s\n", #expr); } } while (0)
static int Count(int id) { return count; }
static int Initial(int id) { return 0; }
static void Select(int id, int index) { CHECK(index >= 0 && index < count); selected = index; }
static void Item_RunScript(itemDef_t *item, const char *script) { actions++; }
void trap_Cvar_VariableStringBuffer(const char *name, char *out, int len) {
    snprintf(out, len, "%s", stages && !strcmp(name, "ui_stages") ? stages : cvar);
}
void trap_Cmd_ExecuteText(int mode, const char *text) {
    CHECK(mode == EXEC_APPEND && text && *text);
    commands++;
}

menuDef_t *Menu_GetFocused(void) { return &focused; }
int Q_stricmp(const char *a, const char *b) { return strcmp(a, b); }
void Q_strncpyz(char *dest, const char *src, int len) { snprintf(dest, len, "%s", src); }
static void UI_SetActiveMenu(uiMenuCommand_t menu) { CHECK(menu == UIMENU_NONE); closed++; }
static void UI_LoadHumanArmouryBuys(void) { reloads++; }
static void UI_LoadAlienUpgrades(void) { uiInfo.alienUpgradeCount = 0; }
const weaponAttributes_t *BG_Weapon(weapon_t id) {
    static weaponAttributes_t weapon;
    weapon.name = id == WP_MACHINEGUN ? "rifle" : "shotgun";
    return &weapon;
}
const upgradeAttributes_t *BG_Upgrade(upgrade_t id) {
    static upgradeAttributes_t upgrade;
    upgrade.name = id == UP_LIGHTARMOUR ? "larmour" : "helmet";
    return &upgrade;
}
char *QDECL va(char *format, ...) {
    static char buffer[64];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return buffer;
}
const char *String_Alloc(const char *text) {
    static char commands[8][64];
    int i;
    for (i = 0; i < ARRAY_LEN(commands); i++) {
        if (!commands[i][0]) Q_strncpyz(commands[i], text, sizeof(commands[i]));
        if (!strcmp(commands[i], text)) return commands[i];
    }
    abort();
}
"""

CASES = r"""
static menuItem_t choice;
static int choices = 1;
static void RemoveChoice(void) { choices = 0; }
static void ReplaceChoice(void) { choice.cmd = "cmd build egg\n"; }

int main(void) {
    itemDef_t item = {0};
    listBoxDef_t list = {0};
    scrollInfo_t scroll = {0};
    int from, credits, i;
    const char *invalid[] = {"", "W3", "U2 ", "W3 $junk", "W3 U999999999999999999 $",
                             "U-1 $", "W0 $", "W32 $", "X1 $", "W1 W2 $"};
    DC->feederCount = Count;
    DC->feederInitialise = Initial;
    DC->feederSelection = Select;
    DC->aspectScale = 1;
    item.window.flags = WINDOW_HASFOCUS | WINDOW_VISIBLE;
    item.window.rect.w = 180;
    item.window.rect.h = 82;
    item.type = ITEM_TYPE_LISTBOX;
    item.typeData.list = &list;
    list.elementHeight = 20;
    list.doubleClick = "activate";
    Item_ListBox_Update(&item);

    // The full painted row should work when all four rows fit.
    DC->cursorx = 172;
    DC->cursory = 31;
    Item_ListBox_HandleKey(&item, K_MOUSE1, qtrue, qfalse);
    CHECK(selected == 1 && actions == 0);

    count = 12;
    Item_ListBox_Update(&item);
    DC->cursorx = 30;
    DC->cursory = 12;
    Item_ListBox_HandleKey(&item, K_MOUSE1, qtrue, qfalse);
    Item_ListBox_HandleKey(&item, K_MWHEELDOWN, qtrue, qfalse);
    Item_ListBox_HandleKey(&item, K_MOUSE1, qtrue, qfalse);
    CHECK(selected == 1 && actions == 0);
    Item_ListBox_HandleKey(&item, K_MOUSE2, qtrue, qfalse);
    CHECK(actions == 0);
    Item_ListBox_HandleKey(&item, K_MOUSE2, qtrue, qfalse);
    CHECK(actions == 1);
    Item_ListBox_HandleKey(&item, K_MOUSE2, qtrue, qfalse);
    DC->realTime += DOUBLE_CLICK_DELAY;
    Item_ListBox_HandleKey(&item, K_MOUSE2, qtrue, qfalse);
    CHECK(actions == 1);

    // Auto-repeat and a thumb dragged sideways over a row cannot activate it.
    scroll.item = itemCapture = &item;
    _Scroll_ListBox_AutoFunc(&scroll);
    CHECK(list.startPos == 2);
    DC->cursory = 55;
    _Scroll_ListBox_ThumbFunc(&scroll);
    DC->realTime++;
    _Scroll_ListBox_ThumbFunc(&scroll);
    CHECK(list.startPos > 2 && actions == 1 && selected == 1);
    itemCapture = NULL;

    // Enter after scrolling first reveals a hidden selection.
    DC->cursorx = 300;
    Item_ListBox_HandleKey(&item, K_ENTER, qtrue, qfalse);
    CHECK(list.startPos <= selected && actions == 1);
    Item_ListBox_HandleKey(&item, K_PGDN, qtrue, qfalse);
    Item_ListBox_HandleKey(&item, K_DOWNARROW, qtrue, qfalse);
    CHECK(selected == 6 && selected >= list.startPos && selected < list.endPos);
    Item_ListBox_HandleKey(&item, K_KP_ENTER, qtrue, qfalse);
    CHECK(actions == 2);
    count = 2;
    Item_ListBox_Update(&item);
    CHECK(selected == 1 && item.cursorPos == 1);
    count = 0;
    Item_ListBox_Update(&item);
    Item_ListBox_HandleKey(&item, K_ENTER, qtrue, qfalse);
    CHECK(actions == 2);
    count = 3;
    Item_ListBox_Update(&item);
    CHECK(selected == 0 && item.cursorPos == 0);

    item.type = ITEM_TYPE_COMBOBOX;
    list.dropItems = 2;
    DC->cursorx = 30;
    DC->cursory = 92;
    CHECK(Item_ComboBox_HandleKey(&item, K_ENTER, qtrue, qfalse));
    CHECK(Item_ComboBox_HandleKey(&item, K_MWHEELDOWN, qtrue, qfalse));
    CHECK(list.startPos == 1 && g_comboBoxItem == &item);
    CHECK(Item_ComboBox_HandleKey(&item, K_ENTER, qtrue, qfalse));
    CHECK(g_comboBoxItem == &item && actions == 2 && list.startPos == 0);
    CHECK(Item_ComboBox_HandleKey(&item, K_ENTER, qtrue, qfalse));
    CHECK(!g_comboBoxItem && actions == 3);

    cvar = "W10 U1 U2 $";
    CHECK(UI_ParseCarriageList() && uiInfo.weapons == (1 << 10) && uiInfo.upgrades == 6);
    for (i = 0; i < ARRAY_LEN(invalid); ++i) {
        cvar = invalid[i];
        CHECK(!UI_ParseCarriageList() && !uiInfo.weapons && !uiInfo.upgrades);
    }
    cvar = "$";
    CHECK(UI_ParseCarriageList() && !uiInfo.weapons && !uiInfo.upgrades);
    cvar = "1 2";
    CHECK(UI_GetCurrentStage(TEAM_ALIENS) == S2 && UI_GetCurrentStage(TEAM_HUMANS) == S3);
    cvar = "0 35";
    CHECK(UI_GetCurrentStage(TEAM_HUMANS) == S1);
    cvar = "1 400";
    CHECK(UI_GetEvolutionState(&from, &credits) && from == 1 && credits == 400);
    cvar = "1";
    CHECK(!UI_GetEvolutionState(&from, &credits));
    cvar = "99 400";
    CHECK(!UI_GetEvolutionState(&from, &credits));
    cvar = "1 2147483647";
    CHECK(!UI_GetEvolutionState(&from, &credits));

    CHECK(!UI_ExecuteSelection(&choice, &choices, 0, NULL));
    choice.cmd = "";
    CHECK(!UI_ExecuteSelection(&choice, &choices, 0, NULL));
    choice.cmd = "cmd buy rifle\n";
    CHECK(!UI_ExecuteSelection(&choice, &choices, -1, NULL));
    CHECK(!UI_ExecuteSelection(&choice, &choices, 1, NULL));
    CHECK(!UI_ExecuteSelection(&choice, &choices, 0, RemoveChoice));
    CHECK(!UI_ExecuteSelection(&choice, &choices, 0, NULL));
    choices = 1;
    choice.cmd = "cmd class level1\n";
    CHECK(!UI_ExecuteSelection(&choice, &choices, 0, ReplaceChoice));
    CHECK(UI_ExecuteSelection(&choice, &choices, 0, ReplaceChoice));
    CHECK(commands == 1);

    // Real refresh and sell-list code. A second click must not sell the
    // replacement weapon just because it has the same row number.
    focused.window.name = "tremulous_humanarmoury";
    stages = "0 1";
    cvar = "W10 U1 $";
    UI_RefreshEquipmentMenu();
    count = uiInfo.humanArmourySellCount;
    CHECK(count == 2 && !strcmp(uiInfo.humanArmourySellList[0].cmd, "cmd sell rifle\n"));
    item.type = ITEM_TYPE_LISTBOX;
    item.feederID = FEEDER_TREMHUMANARMOURYSELL;
    list.resetonfeederchange = qtrue;
    Item_ListBox_Update(&item);
    DC->cursory = 12;
    Item_ListBox_HandleKey(&item, K_MOUSE1, qtrue, qfalse);
    cvar = "W12 U1 $";
    UI_RefreshEquipmentMenu();
    CHECK(uiInfo.humanArmourySellCount == count);
    CHECK(!strcmp(uiInfo.humanArmourySellList[0].cmd, "cmd sell shotgun\n"));
    Item_ListBox_Update(&item);
    Item_ListBox_HandleKey(&item, K_MOUSE1, qtrue, qfalse);
    CHECK(actions == 3 && lastClickedList == &item);

    // Other feeders, other rows and a stage-only refresh must preserve it.
    UI_SetEquipmentCommand(uiInfo.humanArmouryBuyList, FEEDER_TREMHUMANARMOURYBUY, 0, "cmd buy rifle\n");
    cvar = "W12 U2 $";
    UI_RefreshEquipmentMenu();
    stages = "0 2";
    UI_RefreshEquipmentMenu();
    UI_RefreshEquipmentMenu();
    CHECK(reloads == 4 && lastClickedList == &item);
    Item_ListBox_HandleKey(&item, K_MOUSE1, qtrue, qfalse);
    CHECK(actions == 4);
    focused.window.name = "tremulous_alienupgrade";
    cvar = "10 0";
    UI_RefreshEquipmentMenu();
    CHECK(closed == 1);
    return failures != 0;
}
"""


def main():
    parts = [
        HARNESS,
        SHARED[SHARED.index("#define SCROLL_TIME_START"):SHARED.index("static scrollInfo_t scrollInfo")],
        SHARED[SHARED.index("#define DOUBLE_CLICK_DELAY"):SHARED.index("itemDataType_t Item_DataType")],
        *functions(SHARED, """Rect_ContainsPoint Item_ListBox_NumItemsForItemHeight
            Item_ListBox_MaxScroll Item_ListBox_SetStartPos Item_ListBox_ThumbPosition
            Item_ListBox_HasScrollbar Item_ListBox_OverLB Item_ListBox_MouseEnter Menu_InvalidateFeederClick
            Item_ListBox_HandleKey
            Item_ListBox_HeightForNumItems Item_ComboBox_MaybeCastToListBox
            Item_ComboBox_MaybeUnCastFromListBox Item_ComboBox_HandleKey
            _Scroll_ListBox_AutoFunc _Scroll_ListBox_ThumbFunc Item_ListBox_Update"""),
        *functions(MAIN, """UI_ReadNumber UI_GetCurrentStage UI_GetEvolutionState
            UI_ParseCarriageList UI_ExecuteSelection UI_SetEquipmentCommand
            UI_LoadHumanArmourySells UI_LoadHumanArmoury UI_RefreshEquipmentMenu"""),
        CASES,
    ]
    folder = ROOT / "build/ui-check"
    folder.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        source = Path(temp) / "check.c"
        binary = Path(temp) / "check.exe"
        source.write_text("\n".join(parts), encoding="utf-8")
        if shutil.which("cl"):
            command = ["cl", "/nologo", "/std:c11", '/DARCH_STRING="x86_64"',
                       f"/I{ROOT}", source, f"/Fe:{binary}"]
        else:
            command = ["gcc", "-std=gnu11", f"-I{ROOT}", source, "-o", binary]
        subprocess.run(command, cwd=temp, env=dict(os.environ, TMP=temp, TEMP=temp), check=True)
        subprocess.run([binary], cwd=temp, check=True)
    print("UI listbox and selection checks passed")


if __name__ == "__main__":
    main()
