// Selectors share the list/detail layout and the same keyboard and mouse
// actions. Only spawn selectors offer a route back to team selection.
#include "ui/ingame_style.h"

#define W 500
#define H (CHOICE_HEIGHT+112)

{
  menuDef
  {
    name CHOICE_MENU
    visible MENU_FALSE
    fullscreen MENU_FALSE
    outOfBoundsClick
    rect (320-(W/2)) (240-(H/2)) W H
    aspectBias ALIGN_CENTER
    focusColor UI_INK
    style WINDOW_STYLE_FILLED
    backcolor UI_PANEL
    popup
    onOpen { uiScript CHOICE_LOAD; setFocus list }

    itemDef
    {
      name accent
      rect 16 13 32 2
      style WINDOW_STYLE_FILLED
      backcolor UI_CYAN
      visible MENU_TRUE
      decoration
    }

    itemDef
    {
      name title
      type ITEM_TYPE_TEXT
      text CHOICE_TITLE
      rect 16 17 468 32
      textalign ALIGN_LEFT
      textvalign VALIGN_CENTER
      textscale .46
      forecolor UI_LIGHT
      visible MENU_TRUE
      decoration
    }

    itemDef
    {
      name list
      rect 16 54 184 CHOICE_HEIGHT
      type ITEM_TYPE_LISTBOX
      style WINDOW_STYLE_FILLED
      elementwidth 180
      elementheight CHOICE_ROW
      textscale CHOICE_SCALE
      elementtype LISTBOX_TEXT
      feeder CHOICE_FEEDER
      border WINDOW_BORDER_FULL
      bordercolor UI_LINE
      forecolor UI_LIGHT
      backcolor UI_SURFACE
      outlinecolor UI_ROW
      visible MENU_TRUE
      onFocus { setcolor bordercolor UI_CYAN }
      leaveFocus { setcolor bordercolor UI_LINE }
      doubleclick
      {
        play "sound/misc/menu1.wav";
        uiScript CHOICE_ACTION;
        close CHOICE_MENU
      }
    }

    itemDef
    {
      name infopane
      ownerdraw CHOICE_INFO
      style WINDOW_STYLE_FILLED
      rect 210 54 274 CHOICE_HEIGHT
      textscale .32
      textalign ALIGN_LEFT
      textvalign VALIGN_TOP
      textalignx 12
      textaligny 11
      forecolor UI_LIGHT
      backcolor UI_PREVIEW
      visible MENU_TRUE
      decoration
    }

    itemDef
    {
      name back
      text "CHANGE TEAM"
      type ITEM_TYPE_BUTTON
      style WINDOW_STYLE_FILLED
      rect 16 (H-46) 128 30
      textalign ALIGN_CENTER
      textvalign VALIGN_CENTER
      textscale .29
      forecolor UI_LIGHT
      backcolor UI_SURFACE
      onFocus { setcolor backcolor UI_CYAN }
      leaveFocus { setcolor backcolor UI_SURFACE }
      visible CHOICE_BACK
      action
      {
        play "sound/misc/menu4.wav";
        close CHOICE_MENU;
        open tremulous_teamselect
      }
    }

    itemDef
    {
      name confirm
      text CHOICE_BUTTON
      type ITEM_TYPE_BUTTON
      style WINDOW_STYLE_FILLED
      rect 270 (H-46) 116 30
      textalign ALIGN_CENTER
      textvalign VALIGN_CENTER
      textscale .34
      forecolor UI_CYAN
      backcolor UI_ACTION
      onFocus { setcolor backcolor UI_CYAN }
      leaveFocus { setcolor backcolor UI_ACTION }
      visible MENU_TRUE
      action
      {
        play "sound/misc/menu1.wav";
        uiScript CHOICE_ACTION;
        close CHOICE_MENU
      }
    }

    itemDef
    {
      name cancel
      text "CANCEL"
      type ITEM_TYPE_BUTTON
      style WINDOW_STYLE_FILLED
      rect 394 (H-46) 90 30
      textalign ALIGN_CENTER
      textvalign VALIGN_CENTER
      textscale .30
      forecolor UI_MUTE
      backcolor UI_SURFACE
      onFocus { setcolor backcolor UI_CYAN }
      leaveFocus { setcolor backcolor UI_SURFACE }
      visible MENU_TRUE
      action
      {
        play "sound/misc/menu3.wav";
        close CHOICE_MENU
      }
    }
  }
}
