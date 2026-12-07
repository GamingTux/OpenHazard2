/*
===========================================================================
Copyright (C) 2015 the OpenMoHAA team

This file is part of OpenMoHAA source code.

OpenMoHAA source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

OpenMoHAA source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with OpenMoHAA source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ui_local.h"
#include "../qcommon/q_version.h"
#include "../qcommon/stringresource.h"



MenuManager menuManager;

Event EV_PushMenu
(
    "pushmenu",
    EV_DEFAULT,
    "s",
    "menuname",
    "Pushes the menu on the stack"
);

Event EV_LockMenus
(
    "lock",
    EV_DEFAULT,
    NULL,
    NULL,
    "Lock out the menu from receiving input"
);

Event EV_UnlockMenus
(
    "unlock",
    EV_DEFAULT,
    NULL,
    NULL,
    "Unlock the menu from receiving input"
);

Event EV_ShowMenu
(
    "showmenu",
    EV_DEFAULT,
    "B",
    "activate",
    "Shows the menu."
);

Event EV_HideMenu
(
    "hidemenu",
    EV_DEFAULT,
    NULL,
    NULL,
    "Hides the menu."
);

CLASS_DECLARATION(Listener, Menu, NULL) {
    {&EV_HideMenu, &Menu::HideMenu},
    {&EV_ShowMenu, &Menu::ShowMenu},
    {NULL,         NULL           }
};

Menu::Menu()
{
    menuManager.AddMenu(this);
    m_fullscreen = qfalse;
    m_linksCvars = qfalse;
}

Menu::Menu(str name)
{
    setName(name);
    m_fullscreen = qfalse;
    m_linksCvars = qfalse;
    menuManager.AddMenu(this);
}

void Menu::AddMenuItem(UIWidget *item)
{
    m_itemlist.AddObject(item);

    for (int i = 1; i <= item->m_children.NumObjects(); i++) {
        m_itemlist.AddObject(item->m_children.ObjectAt(i));
    }
}

void Menu::DeleteMenuItem(UIWidget *item)
{
    for (int i = item->m_children.NumObjects(); i > 0; i--) {
        m_itemlist.RemoveObject(item->m_children.ObjectAt(i));
    }

    m_itemlist.RemoveObject(item);
}

void Menu::setName(str name)
{
    m_name = name;
}

void Menu::ShowMenu(Event *ev)
{
    qboolean activate;
    int      i;
    int      n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (wid->isEnabled()) {
            wid->setShow(true);
            wid->ResetMotion(MOTION_IN);
            wid->UpdateUIElement();
            wid->UpdateData();
            wid->ExecuteShowCommands();
            wid->CancelEventsOfType(EV_Widget_Hide);
        }
    }

    if (ev && ev->NumArgs() > 0) {
        activate = ev->GetBoolean(1);
    } else {
        activate = qtrue;
    }


    if (n && activate) {
        UIWidgetContainer *widcon = (UIWidgetContainer *)m_itemlist.ObjectAt(1);
        uWinMan.ActivateControl(widcon);
        widcon->SetLastActiveWidgetOrderNum();
    }

    uWinMan.setFirstResponder(NULL);
}

void Menu::HideMenu(Event *ev)
{
    int   i, n;
    bool  force = false;
    float maxtime;

    maxtime = GetMaxMotionTime();

    if (ev->NumArgs() > 0) {
        force = ev->GetBoolean(1);
    }

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (wid->getMotionType() != MOTION_OUT) {
            wid->ResetMotion(MOTION_OUT);
            if (!force) {
                Event *event = new Event("hide");
                wid->PostEvent(event, maxtime);
            } else {
                wid->setShow(false);
            }
        }
    }
}

void Menu::ForceShow(void)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (!wid->getShow()) {
            wid->ResetMotion(MOTION_IN);
        }

        wid->ExecuteShowCommands();

        if (wid->isEnabled()) {
            wid->setShow(true);
        }
    }
}

void Menu::ForceHide(void)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (wid->getShow()) {
            wid->ResetMotion(MOTION_OUT);
        }

        wid->setShow(false);
    }
}

UIWidget *Menu::GetContainerWidget(void)
{
    if (m_itemlist.NumObjects() > 0) {
        return m_itemlist.ObjectAt(1);
    } else {
        return NULL;
    }
}

int Menu::GetWidgetCount(void)
{
    return m_itemlist.NumObjects();
}

UIWidget *Menu::GetWidget(int index)
{
    return m_itemlist.ObjectAt(index);
}

qboolean Menu::isNoEscape(void)
{
    UIWidget *w = GetContainerWidget();

    if (!w || !w->isSubclassOf(UIWidgetContainer)) {
        return qfalse;
    }

    return ((UIWidgetContainer *)w)->getNoEscape();
}

bool Menu::CheckNoMouse(void)
{
    UIWidget *w = GetContainerWidget();

    if (!w || !w->isSubclassOf(UIWidgetContainer)) {
        return false;
    }

    return ((UIWidgetContainer *)w)->CheckNoMouse();
}

bool Menu::allowGameFocus(void)
{
    UIWidget *w = GetContainerWidget();

    if (!w || !w->isSubclassOf(UIWidgetContainer)) {
        return false;
    }

    return ((UIWidgetContainer *)w)->getAllowGameFocus();
}

UIWidget *Menu::GetNamedWidget(const char *pszName)
{
    int       i;
    UIWidget *pWidget;

    for (i = 1; i <= m_itemlist.NumObjects(); i++) {
        pWidget = m_itemlist.ObjectAt(i);
        if (!stricmp(pszName, pWidget->getName())) {
            return pWidget;
        }
    }

    return NULL;
}

void Menu::Update(void)
{
    int       i;
    int       n;
    UIWidget *wid;
    UIWidget *cont = GetContainerWidget();
    bool      showBefore;
    bool      showAfter;

    if (!cont) {
        return;
    }

    showBefore = cont->IsVisible();

    cont->update();

    showAfter = cont->IsVisible();

    if (showAfter != true || showBefore) {
        if (!showAfter && showBefore) {
            n = m_itemlist.NumObjects();
            for (i = 1; i <= n; i++) {
                wid = m_itemlist.ObjectAt(i);
                if (wid->getShow()) {
                    wid->ResetMotion(MOTION_OUT);
                }
                wid->setShow(false);
            }
        }
    } else {
        n = m_itemlist.NumObjects();
        for (i = 1; i <= n; i++) {
            wid = m_itemlist.ObjectAt(i);
            if (!wid->getShow()) {
                wid->ResetMotion(MOTION_IN);
            }
            wid->UpdateUIElement();
            wid->UpdateData();
            wid->ExecuteShowCommands();
            if (wid->isEnabled()) {
                wid->setShow(true);
            }
        }
    }
}

void Menu::RealignWidgets(void)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);
        wid->Realign();
    }
}

float Menu::GetMaxMotionTime(void)
{
    int   i;
    int   n;
    float maxtime = 0.0;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);
        if (maxtime < wid->getMotionTime()) {
            maxtime = wid->getMotionTime();
        }
    }

    return maxtime;
}

void Menu::ActivateMenu(void)
{
    if (m_itemlist.NumObjects()) {
        UIWidgetContainer *widcon = (UIWidgetContainer *)m_itemlist.ObjectAt(1);
        uWinMan.ActivateControl(widcon);
        widcon->SetLastActiveWidgetOrderNum();
        uWinMan.setFirstResponder(NULL);
        widcon->BringToFrontPropogated();
    }
}

qboolean Menu::isFullscreen(void)
{
    return m_fullscreen;
}

void Menu::setFullscreen(qboolean bFullScreen)
{
    m_fullscreen = bFullScreen;
}

int Menu::getVidMode(void)
{
    return m_vidmode;
}

void Menu::setVidMode(int iMode)
{
    m_vidmode = iMode;
}

void Menu::NotifyPushMenu(void)
{
    UIWidget *widcon = GetContainerWidget();

    if (widcon) {
        widcon->ExecutePushCommands();
    }
}

void Menu::NotifyPopMenu(void)
{
    UIWidget *widcon = GetContainerWidget();

    if (widcon) {
        widcon->ExecutePopCommands();
    }

    /* The handheld is swiped away rather than quit, so the exit write is not a
       reliable archive: a page that owns settings writes them as it closes, one
       file, once per page.  The renderer row writes its own the moment it
       changes, because it must survive even a page left open. */
    if (m_linksCvars) {
        uii.Cmd_Stuff("writeconfig\n");
    }
}

qboolean Menu::isVisible(void)
{
    UIWidget *wid = GetContainerWidget();
    if (wid) {
        return wid->IsVisible();
    }

    return false;
}

/* A row whose value belongs to the next process start, not to this page: the
   renderer row writes the archive and prompts, and a page restore would put the
   old module name back the moment the page closed. */
static qboolean MenuCvarOwnedByPlayer(const char *cvar)
{
    return (Q_stricmp(cvar, "cl_renderer") == 0) ? qtrue : qfalse;
}

void Menu::SaveCVars(void)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (wid->m_cvarname.length()) {
            const char *ret;

            m_linksCvars = qtrue;

            if (MenuCvarOwnedByPlayer(wid->m_cvarname.c_str())) {
                wid->m_cvarvalue = "";   /* nothing snapshotted, nothing to put back */
                continue;
            }

            ret = UI_GetCvarString(wid->m_cvarname, NULL);
            if (ret && *ret) {
                wid->m_cvarvalue = ret;
            } else {
                wid->m_cvarvalue = "";
            }
        }
    }
}

void Menu::RestoreCVars(void)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (wid->m_cvarname.length()) {
            if (MenuCvarOwnedByPlayer(wid->m_cvarname.c_str())) {
                continue;
            }

            // Cvar_Set2("") zeroes the cvar: an empty save must not round-trip.
            if (!wid->m_cvarvalue.length()) {
                continue;
            }
            uii.Cvar_Set(wid->m_cvarname, wid->m_cvarvalue);
        }
    }
}

void Menu::ResetCVars(void)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (wid->m_cvarname.length()) {
            /* the dlight hunt: a reset lands on the cvar's reset string, which a
               pak `setd' may have rewritten -- name the pair */

            uii.Cvar_Reset(wid->m_cvarname);
        }
    }
}

void Menu::PassEventToWidget(str name, Event *ev)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);
        if (wid->getName() == name && wid->ValidEvent(ev->getName())) {
            wid->ProcessEvent(ev);
            return;
        }
    }

    delete ev;
}

void Menu::PassEventToAllWidgets(Event& ev)
{
    int i;
    int n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);
        if (wid->ValidEvent(ev.getName())) {
            wid->ProcessEvent(ev);
        }
    }
}

void Menu::CheckRestart(void)
{
    cvar_t  *cvar;
    qboolean do_restart     = false;
    qboolean do_snd_restart = false;
    qboolean do_ter_restart = false;
    int      i;
    int      n;

    n = m_itemlist.NumObjects();
    for (i = 1; i <= n; i++) {
        UIWidget *wid = m_itemlist.ObjectAt(i);

        if (wid->m_cvarname.length()) {
            cvar = uii.Cvar_Find(wid->m_cvarname);
            if (cvar && cvar->latchedString) {
                if (str::icmp(wid->m_cvarvalue, cvar->latchedString)) {
                    if (cvar->flags & CVAR_LATCH) {
                        do_restart = true;
                    } else if (cvar->flags & CVAR_SOUND_LATCH) {
                        do_snd_restart = true;
                    } else if (cvar->flags & CVAR_TERRAIN_LATCH) {
                        do_ter_restart = true;
                    }
                }
            }
        }
    }


    // Retail: LATCH -> vid_restart (CheckRestart @0x0006DEB0); the old Android arm dropped it.
    if (do_restart) {
        uii.Cmd_Stuff("vid_restart\n");
    }

    if (do_snd_restart) {
        uii.Cmd_Stuff("snd_restart\n");
    }

    if (do_ter_restart) {
        uii.Cmd_Stuff("ter_restart\n");
    }
}

CLASS_DECLARATION(Listener, MenuManager, NULL) {
    {&EV_PushMenu,    &MenuManager::PushMenu},
    {&EV_LockMenus,   &MenuManager::Lock    },
    {&EV_UnlockMenus, &MenuManager::Unlock  },
    {NULL,            NULL                  }
};

MenuManager::MenuManager()
{
    m_lock = false;
}

void MenuManager::RealignMenus(void)
{
    int i;
    int num;

    num = m_menulist.NumObjects();
    for (i = 1; i <= num; i++) {
        m_menulist.ObjectAt(i)->RealignWidgets();
    }
}

void MenuManager::ChangeResolution(void)
{
    int i;
    int j;
    int num;
    int n;

    num = m_menulist.NumObjects();
    for (i = 1; i <= num; i++) {
        Menu     *menu = m_menulist.ObjectAt(i);
        UIWidget *cont = menu->GetContainerWidget();
        float     hudScale = cont ? cont->getHudScale() : 1.0f;
        /* A full-screen HUD overlay keeps retail geometry; the draw scope still grows its text.
           Everything else is laid out in the HUD scope and keeps its declared corner. The scope is
           entered whenever the menu is a HUD menu at all, so a factor that returns to 1.0 restores
           the authored geometry rather than leaving the last factor in place. */
        bool      bHudScale = cont && cont->isHudScaleSet() && !cont->isHudFullScreen();

        /* The scope wraps the whole item list so a child's own ChangeResolution call, which this
           loop issues after the container's, resolves the same space as the container. */
        if (bHudScale) {
            UIWidget::HudScalePush(hudScale);
        }

        n = menu->m_itemlist.NumObjects();
        for (j = 1; j <= n; j++) {
            UIWidget *wid = menu->m_itemlist.ObjectAt(j);

            if (wid) {
                wid->ChangeResolution();
            }
        }

        if (bHudScale) {
            UIWidget::HudScalePop();
        }
    }
}

void MenuManager::AddMenu(Menu *m)
{
    m_menulist.AddObject(m);
}

void MenuManager::DeleteMenu(Menu *m)
{
    m_menulist.RemoveObject(m);
}

void MenuManager::DeleteAllMenus(void)
{
    for (int i = m_menulist.NumObjects(); i > 0; i--) {
        Menu *menu = m_menulist.ObjectAt(i);
        delete menu;
    }

    m_menulist.FreeObjectList();

    m_menustack.Clear();
    m_showmenustack.Clear();
}

Menu *MenuManager::FindMenu(str name)
{
    int i;
    int count;

    count = m_menulist.NumObjects();

    for (i = 1; i <= count; i++) {
        Menu *m = m_menulist.ObjectAt(i);

        if (!str::icmp(m->m_name, name)) {
            return m;
        }
    }

    return NULL;
}

/* What each latched cvar read when the page was built: the auto-apply restarts the
   renderer only for a row that left it, which is retail's own CheckRestart test. */
typedef struct {
    const char *cvar;
    char        value[32];
} settingsBaseline_s;

#define SETTINGS_BASELINE_MAX 16
static settingsBaseline_s s_settingsBaseline[SETTINGS_BASELINE_MAX];
static int                s_settingsBaselineCount;

static void SettingsBaselineClear(void)
{
    s_settingsBaselineCount = 0;
}

static void SettingsBaselineRecord(const char *cvar)
{
    cvar_t *var;
    int     i;

    if (!cvar || !cvar[0] || s_settingsBaselineCount >= SETTINGS_BASELINE_MAX) {
        return;
    }

    for (i = 0; i < s_settingsBaselineCount; i++) {
        if (!stricmp(s_settingsBaseline[i].cvar, cvar)) {
            return;
        }
    }

    var = uii.Cvar_Find(cvar);
    if (!var) {
        return;
    }

    s_settingsBaseline[s_settingsBaselineCount].cvar = cvar;
    Q_strncpyz(s_settingsBaseline[s_settingsBaselineCount].value,
               var->latchedString ? var->latchedString : var->string,
               sizeof(s_settingsBaseline[0].value));
    s_settingsBaselineCount++;
}

/* The write retail left to the Apply button.  A row calls this on every write it
   makes, so the restart it owes waits for the writes to stop: a slider drags at frame
   rate, and the renderer comes down once, SETTLE_MSEC after the last one. */
#define SET_AUTOAPPLY_SETTLE_MSEC 900

static int s_settingsRestartPending;
static int s_settingsRestartAt;

void UI_SettingsAutoApply(void)
{
    int changed = 0;
    int i;

    for (i = 0; i < s_settingsBaselineCount; i++) {
        settingsBaseline_s *base = &s_settingsBaseline[i];
        cvar_t             *var  = uii.Cvar_Find(base->cvar);
        const char         *now  = var ? (var->latchedString ? var->latchedString
                                                              : var->string) : NULL;

        if (!now || !stricmp(now, base->value)) {
            continue;
        }

        if (!s_settingsRestartPending) {
        }
        changed++;
    }

    if (changed) {
        s_settingsRestartPending = 1;
        s_settingsRestartAt = Sys_Milliseconds();
    }
}

void UI_SettingsAutoApplyFrame(void)
{
    if (!s_settingsRestartPending) {
        return;
    }

    if (Sys_Milliseconds() - s_settingsRestartAt < SET_AUTOAPPLY_SETTLE_MSEC) {
        return;
    }

    s_settingsRestartPending = 0;
    uii.Cmd_Stuff("vid_restart\n");
}

/* the shipped video page carries only the 2003 4:3 rows (menu_video.urc bakes six SwitchBox options and six reslist addpopups, all "set r_mode N"); both rows
   are rebuilt here from this table at menu open, so the shipped data in the pak stays untouched.  The indices are the renderer's r_vidModes (renderervulkan/tr_init.c):
   0-11 are retail's, 12-14 this port's widescreen additions; keep the two in step. */
typedef struct {
    int         mode;
    const char *label;
} vidMenuRow_t;

static const vidMenuRow_t s_videoModeRows[] = {
    { -2, "Desktop Native" },
    { 3,  "640 x 480" },
    { 4,  "800 x 600" },
    { 6,  "1024 x 768" },
    { 7,  "1152 x 864" },
    { 12, "1280 x 720 (wide)" },
    { 8,  "1280 x 1024" },
    { 13, "1600 x 900 (wide)" },
    { 9,  "1600 x 1200" },
    { 14, "1920 x 1080 (wide)" },
    { 10, "2048 x 1536" },
    { 15, "2560 x 1440 (wide)" },
    { 16, "3840 x 2160 (wide)" },
};

static void MENU3DVideoMenuResolutionFixup(Menu *m)
{
    UIWidget *menu3dcont;
    UIWidget *menu3dw;

    if (!m || Q_stricmp(m->m_name.c_str(), "video")) {
        return;
    }

    menu3dcont = m->GetContainerWidget();
    if (!menu3dcont) {
        return;
    }

    menu3dw = menu3dcont->getFirstChild();

    while (menu3dw) {
        const char *menu3dcvar  = menu3dw->getCvarName();
        const char *menu3dtitle = menu3dw->getTitle();
        const char *menu3dname  = menu3dw->getName();
        int         i;

        /* the page also carries a hidden r_mode label and the rebuilt SettingsAdaptVideo
           SwitchBox (VidL_r_mode, which already carries compact labels and auto-apply);
           only touch retail's own display and pulldown widgets here. */
        if (menu3dcvar && menu3dcvar[0] && !Q_stricmp(menu3dcvar, "r_mode")
            && (!menu3dtitle || strcmp(menu3dtitle, "$$Hidden$$"))
            && (!menu3dname || strncmp(menu3dname, "Vid", 3) != 0)) {
            menu3dw->ProcessEvent(new Event("clearoptions"));

            for (i = 0; i < ( int )( sizeof( s_videoModeRows ) / sizeof( s_videoModeRows[0] ) ); i++) {
                Event *option = new Event("option");

                option->AddString(s_videoModeRows[i].label);
                option->AddString(va("set r_mode %d", s_videoModeRows[i].mode));
                option->AddString(va("%d", s_videoModeRows[i].mode));
                menu3dw->ProcessEvent(option);
            }
        } else if (menu3dname && !Q_stricmp(menu3dname, "reslist")) {
            menu3dw->ProcessEvent(new Event("clearpopups"));

            for (i = 0; i < ( int )( sizeof( s_videoModeRows ) / sizeof( s_videoModeRows[0] ) ); i++) {
                Event *popup = new Event("addpopup");

                popup->AddString("MENU");
                popup->AddString(s_videoModeRows[i].label);
                popup->AddString("command");
                popup->AddString(va("set r_mode %d", s_videoModeRows[i].mode));
                menu3dw->ProcessEvent(popup);
            }
        }

        menu3dw = menu3dw->getNextSibling();
    }
}

/* the main menu's lower-left version corner: menu_main.urc ships it as a pair of serpentinelight-10 labels and this port's shortversion is its own number, so retail's
   text is replaced in place -- the pair collapses onto the first label, re-titled to the banner string, the second disabled, and menu_main.urc keeps its bytes.  The frame
   must move AND re-justify: widgets draw centered in their own frame, the label clips to it, and the banner is wider than the 25 authored for "EF2", so the draw is left-justified. */
static void MENUVersionCornerFixup(Menu *m)
{
    UIWidget *maincont;
    UIWidget *mainw;

    if (!m || Q_stricmp(m->m_name.c_str(), "main")) {
        return;
    }

    maincont = m->GetContainerWidget();
    if (!maincont) {
        return;
    }

    mainw = maincont->getFirstChild();

    while (mainw) {
        const char *maincvar  = mainw->getCvarName();
        const char *maintitle = mainw->getTitle();

        if (maincvar && maincvar[0] && !Q_stricmp(maincvar, "shortversion")) {
            /* Its draw reads the cvar ahead of the title (uilabel.cpp tries
               m_labelText, then m_cvarname, then m_title), so a blank title
               cannot silence it; the established hide is the only thing that
               can.  The cvar link goes too: the corner never draws or
               round-trips cfg state, it stamps the compiled number. */
            mainw->LinkCvar(str());
            mainw->setTitle(str(PRODUCT_VERSION_FULL));
            mainw->Disable();
        } else if (maintitle && !strcmp(maintitle, "EF2")) {
            Event *rect = new Event(EV_Layout_Rect);

            mainw->setTitle(str(PRODUCT_NAME " ") + PRODUCT_VERSION_FULL);
            mainw->setFontHorizontalAlignment(FONT_JUSTHORZ_LEFT);

            /* the authored `rect' path, and with the FIFTH argument: a 4-arg rect moves the live frame but leaves m_authoredFrame holding the urc's 25-wide
               "EF2" frame, and every menu re-derive runs ChangeResolution, which re-derives the frame FROM m_authoredFrame -- the widened width died on the next
               menu open.  The fifth arg makes LayoutRect drop the latch; 320 holds the longest banner string, and the draw is left-justified. */
            rect->AddFloat(20.0f);
            rect->AddFloat(455.0f);
            rect->AddFloat(320.0f);
            rect->AddFloat(16.0f);
            rect->AddFloat(1.0f);
            mainw->ProcessEvent(rect);
        }

        mainw = mainw->getNextSibling();
    }
}


bool MenuManager::PushMenu(str name)
{
    Menu *m;
    float maxouttime = 0.0;
    float maxintime;
    Menu *head;

    if (m_lock) {
        return false;
    }

    m = FindMenu(name);
    if (!m) {
        uii.Sys_Printf("Couldn't find menu %s\n", name.c_str());
        return false;
    }

    head = m_menustack.Head();
    if (head == m) {
        return false;
    }

    MENU3DVideoMenuResolutionFixup(m);
    MENUVersionCornerFixup(m);

    m->SaveCVars();

    if (head) {
        maxouttime = head->GetMaxMotionTime();
        head->ProcessEvent(Event("hidemenu"));
    }

    if (maxouttime == 0.0) {
        m->ProcessEvent(Event("showmenu"));
    } else {
        m->PostEvent(Event("showmenu"), maxouttime);
    }

    maxintime = m->GetMaxMotionTime();

    Lock(NULL);
    PostEvent(EV_UnlockMenus, maxintime + maxouttime);

    m->NotifyPushMenu();

    m_menustack.Push(m);

    return true;
}

bool MenuManager::TransitionMenu(str name)
{
    Menu *m;
    Menu *head;
    float maxouttime = 0.0;
    float maxintime;

    if (m_lock) {
        return false;
    }

    m = FindMenu(name);
    if (!m) {
        uii.Sys_Printf("Couldn't find menu %s\n", name.c_str());
        return false;
    }

    head = m_menustack.Head();
    if (head == m) {
        return false;
    }

    if (head) {
        m_menustack.Pop();
        maxouttime = head->GetMaxMotionTime();
        /* the page leaving through a transition owns the same popcommand retail's
           PopMenu runs; skipping it leaves the shipped ui_hidemouse undelivered */
        head->NotifyPopMenu();
        head->ProcessEvent(Event("hidemenu"));
    }

    MENU3DVideoMenuResolutionFixup(m);
    MENUVersionCornerFixup(m);

    m->SaveCVars();

    if (maxouttime == 0.0) {
        m->ProcessEvent(Event("showmenu"));
    } else {
        m->PostEvent(Event("showmenu"), maxouttime);
    }

    maxintime = m->GetMaxMotionTime();

    Lock(NULL);
    PostEvent(EV_UnlockMenus, maxintime + maxouttime);

    m->NotifyPushMenu();

    m_menustack.Push(m);

    return true;
}

bool MenuManager::ShowMenu(str name)
{
    Menu *m;
    float maxintime;


    if (m_lock) {
        return false;
    }

    m = FindMenu(name);
    if (!m) {
        uii.Sys_Printf("Couldn't find menu %s\n", name.c_str());
        return false;
    }

    MENU3DVideoMenuResolutionFixup(m);
    MENUVersionCornerFixup(m);

    m->SaveCVars();
    m->ProcessEvent(new Event("showmenu"));


    maxintime = m->GetMaxMotionTime();

    Lock(NULL);
    PostEvent(EV_UnlockMenus, maxintime);

    m->NotifyPushMenu();

    m_showmenustack.Push(m);

    return true;
}

bool MenuManager::HideMenu(str name)
{
    Menu *m;

    if (m_lock) {
        return false;
    }

    m = FindMenu(name);
    if (!m) {
        uii.Sys_Printf("Couldn't find menu %s\n", name.c_str());
        return false;
    }

    m->ForceHide();

    return true;
}

void MenuManager::HideAllMenus(void)
{
    int i;

    for (i = 1; i <= m_menulist.NumObjects(); i++) {
        m_menulist.ObjectAt(i)->ForceHide();
    }

    m_showmenustack.Clear();
    m_menustack.Clear();
}

void MenuManager::PushMenu(Event *ev)
{
    if (!ui_pLoadingMenu || CurrentMenu() != ui_pLoadingMenu) {
        PushMenu(ev->GetString(1));
    }
}

void MenuManager::PopMenu(qboolean restore_cvars)
{
    Menu *top;
    Menu *head;
    float maxtime = 0.0;

    if (m_lock) {
        return;
    }

    top = m_showmenustack.Pop();
    if (top) {
        if (restore_cvars) {
            top->RestoreCVars();
        }

        top->NotifyPopMenu();

        top->ProcessEvent(Event("hidemenu"));
    } else {
        top = m_menustack.Pop();
        if (top) {
            if (restore_cvars) {
                top->RestoreCVars();
            }

            maxtime = top->GetMaxMotionTime();

            top->NotifyPopMenu();
            top->ProcessEvent(Event("hidemenu"));

            head = m_menustack.Head();
            if (head) {
                head->PostEvent(Event("showmenu"), maxtime);
            }
        }

        Lock(NULL);
        PostEvent(EV_UnlockMenus, maxtime);
    }
}

/* Push, Pop, Show and Transition all show the head they install and hide the one
   they retire, so once the motion lock has dropped a hidden head is a stack entry
   left behind -- and answering for it holds the catcher, the touch overlay and the
   pointer with nothing on screen. */
Menu *MenuManager::CurrentMenu(void)
{
    Stack<Menu *> *stacks[2] = { &m_showmenustack, &m_menustack };
    Menu          *head;
    int            i;

    for (i = 0; i < 2; i++) {
        while (!m_lock) {
            head = stacks[i]->Head();
            if (!head) {
                break;
            }
            if (!head->GetContainerWidget() || head->isVisible()) {
                return head;
            }
            stacks[i]->Pop();
        }

        head = stacks[i]->Head();
        if (head) {
            return head;
        }
    }

    return NULL;
}

bool MenuManager::ClearMenus(bool force)
{
    Menu *top;
    Menu *menu;
    float maxtime;
    float newmaxtime;

    maxtime = 0.0;
    if (m_lock) {
        if (!force) {
            return false;
        }
        m_lock = false;
    }

    // ⚠️ Two lesser divergences deliberately left alone here, for the UI row: retail calls
    if (m_showmenustack.Head()) {
        top = m_showmenustack.Head();
        while (!m_showmenustack.Empty()) {
            menu       = m_showmenustack.Pop();
            newmaxtime = top->GetMaxMotionTime();
            if (maxtime < newmaxtime) {
                maxtime = newmaxtime;
            }

            if (force) {
                menu->ForceHide();
                continue;
            }

            menu->ProcessEvent(new Event("hidemenu"));
        }
    }

    if (!m_menustack.Head()) {
        return true;
    }

    top = m_menustack.Head();
    while (!m_menustack.Empty()) {
        menu       = m_menustack.Pop();
        newmaxtime = top->GetMaxMotionTime();
        if (maxtime < newmaxtime) {
            maxtime = newmaxtime;
        }

        if (force) {
            menu->ForceHide();
            continue;
        }

        menu->ProcessEvent(new Event("hidemenu"));
    }


    if (!force) {
        Lock(NULL);
        PostEvent(EV_UnlockMenus, maxtime);
    }

    return true;
}

void MenuManager::ListMenus(void)
{
    int i;
    int num;

    num = m_menulist.NumObjects();
    for (i = 1; i <= num; i++) {
        Menu *menu = m_menulist.ObjectAt(i);
        uii.Sys_Printf("%s\n", menu->m_name.c_str());
    }
}

void MenuManager::reloadStrings(void)
{
    int i, j;

    for (i = 1; i <= m_menulist.NumObjects(); i++) {
        Menu *menu = m_menulist.ObjectAt(i);
        if (!menu) {
            continue;
        }

        for (j = 1; j <= menu->m_itemlist.NumObjects(); j++) {
            UIWidget *widget = menu->m_itemlist.ObjectAt(j);
            if (widget) {
                widget->reloadStrings();
            }
        }
    }
}

void MenuManager::UpdateAllMenus(void)
{
    int i;
    int num;

    num = m_menulist.NumObjects();

    for (i = 1; i <= num; i++) {
        Menu     *menu = m_menulist.ObjectAt(i);
        menu->Update();
    }
}

void MenuManager::Lock(Event *ev)
{
    m_lock = true;
}

void MenuManager::Unlock(Event *ev)
{
    m_lock = false;
}

void MenuManager::PassEventToWidget(str name, Event *ev)
{
    Menu *head = CurrentMenu();

    if (head) {
        head->PassEventToWidget(name, ev);
    } else {
        delete ev;
    }
}

void MenuManager::PassEventToAllWidgets(Event& ev)
{
    int i;
    int iMenuCount;

    iMenuCount = m_menulist.NumObjects();
    for (i = 1; i <= iMenuCount; i++) {
        Menu *pMenu = m_menulist.ObjectAt(i);
        pMenu->PassEventToAllWidgets(ev);
    }
}

void MenuManager::ResetCVars(void)
{
    Menu *head = CurrentMenu();

    if (head) {
        head->ResetCVars();
    }
}

void MenuManager::CheckRestart(void)
{
    Menu *head = CurrentMenu();

    if (head) {
        head->CheckRestart();
    }
}

bool MenuManager::ForceMenu(str name)
{
    Menu *m;
    Menu *head;

    m = FindMenu(name);
    if (!m) {
        uii.Sys_Printf("Couldn't find menu %s\n", name.c_str());
        return false;
    }

    head = m_menustack.Head();
    if (head == m) {
        return false;
    }

    m->SaveCVars();

    if (head) {
        head->ForceHide();
    }

    m->ProcessEvent(Event("showmenu"));
    m_menustack.Push(m);

    return true;
}

// The handheld adaptation of the shipped settings pages: a row leaves its page
// through the same `disable' the shipped data issues itself (menu_controls.urc
// showcommands), and is named by what its own file already carries.

struct adaptRow_s {
    const char *menu;    // the shipped `menu' name
    const char *token;   // the row label's string token
    const char *cvar;    // the row control's linked cvar
    const char *name;    // the row's pulldown, where the file names it
    const char *shader;  // a widget the file leaves unnamed carries
};

static adaptRow_s s_adaptRows[] = {
    {"advancedvideo", "$$FullScreenAntialiasing$$", "r_arb_multisample",           NULL,          NULL              },
    {"advancedvideo", "$$NvidiaAntiAliasing$$",     "r_ext_nv_multisample_filter", NULL,          NULL              },
    {"audio",         "$$SoundDriver$$",            "s_milesdriver",               "sounddriver", NULL              },
    {"controls",      NULL,                         NULL,                          NULL,          "menu/mp/bar-fix" },
};

static void AdaptHideRow(UIWidget *container, const adaptRow_s *row) {
    Container<UIWidget *>& children = container->getChildren();
    str                    title;
    int                    i;

    if (row->token && isStringResource(row->token)) {
        title = getStringResource(row->token);
    }

    for (i = 1; i <= children.NumObjects(); i++) {
        UIWidget   *wid  = children.ObjectAt(i);
        const char *cvar = wid->getCvarName();
        const char *mat  = wid->getMaterialName();

        if ((row->name && !strcmp(wid->getName(), row->name))
            || (row->cvar && *cvar && !stricmp(cvar, row->cvar))
            || (row->shader && mat && !stricmp(mat, row->shader))
            || (title.length() && !strcmp(wid->getTitle(), title.c_str()))) {
            wid->Disable();   // only enabled widgets are ever re-shown
        }
    }
}

/* Widget builders the rebuilt pages own.  Gating the builders themselves, rather
   than a cvar presence, means a stray config can never re-inject a section. */
static UIWidget *AdaptWidget(
    UIWidget *parent, const char *resource, const char *name, float x, float y, float w, float h
)
{
    const char *translated = uii.Client_TranslateWidgetName(resource);
    str         classname  = "UI";
    UIWidget   *wid;

    classname += translated ? translated : resource;

    ClassDef *widgetclass = getClass(classname.c_str());
    if (!widgetclass) {
        return NULL;
    }

    wid = (UIWidget *)widgetclass->newInstance();
    if (!wid) {
        return NULL;
    }

    wid->InitFrame(parent, x, y, w, h, -1, "serpentinemedium-10");
    wid->setName(str(name));

    return wid;
}

static void AdaptCommand(UIWidget *wid, const char *command, ...)
{
    Event      *ev;
    va_list     args;
    const char *arg;

    if (!wid || !wid->ValidEvent(command)) {
        return;
    }

    ev = new Event(command);

    va_start(args, command);
    while ((arg = va_arg(args, const char *)) != NULL) {
        ev->AddToken(arg);
    }
    va_end(args);

    wid->ProcessEvent(ev);
}

/* The description bar each page ships at its lower left; the video page's is
   tooltip_video, the controls page's tooltip_controls. */
static const char *s_settingsTooltipBar = "tooltip_controls";

static void AdaptTouchTooltip(UIWidget *wid, const char *tooltip)
{
    AdaptCommand(wid, "hovercommand", va("globalwidgetcommand %s title \"%s\"", s_settingsTooltipBar, tooltip), NULL);
    AdaptCommand(wid, "hoverexitcommand", va("globalwidgetcommand %s title \"\"", s_settingsTooltipBar), NULL);
}

/* The two settings pages the handheld owns, built from one row table each.  A row is
   label + control, and the control is one of the three widget classes the shipped
   data already styles.  A section opens a header plus the panel box behind its rows.

   DESIGN-MENU-GRAMMAR.md part II carries the kept/deleted lists and the file:line that kills each one.
   Nothing here introduces a cvar: every row drives one the engine already registers,
   so the per-boot launcher override chain cannot re-pin it out from under itself. */

struct settingsRow_s {
    const char *section;        /* opens a header when set */
    const char *label;
    const char *cvar;           /* NULL for a section-only row */
    const char *widget;         /* SwitchBox | CheckBox | Slider | NULL */
    const char *opt[12][3];     /* SwitchBox: label, command, cvar value */
    int         nopt;
    float       lo, hi, step;   /* Slider */
    const char *type;           /* Slider: "float" | "integer" */
    int         latched;        /* CVAR_LATCH: the write schedules the renderer restart */
    const char *tooltip;
};

/* The shipped pages' own LCARS palette (menu_video.urc / menu_advancedvideo.urc). */
#define SET_COL_NAVY    "0.122", "0.157", "0.251"
#define SET_COL_PANEL   "0.278", "0.365", "0.510"
#define SET_COL_ORANGE  "0.953", "0.667", "0.271"

/* both shipped faces (menu_video.urc 86, tri_keypad.urc); one step up from the -10 built rows inherited */
#define SET_FONT_ROW  "serpentinemedium-12"
#define SET_FONT_HEAD "serpentinemedium-14"

/* One row is label + value, and the value is the same widget frame whichever of the
   three it is, so the checkbox mark, the pulldown value and the slider thumb all start
   on the same x.  The page is two such columns under a full-width section header. */
struct settingsGeom_s {
    const char *prefix;   /* the row widgets' name space; the widget lookup is global */
    float labelx;
    float labelw;
    float valx;
    float valw;
    float boxx;
    float boxw;
    float pitch;          /* band pitch: one label+value pair per band, two per band */
    float rowh;
};

/* FILL-THE-BAND LAW, this port's own: pitch = the page's band budget over its own bands,
   floored, remainder in the last panel's tail.  Budget = 87..396 less the headers, tails
   and gaps: video (309-3x18-3x4-2x4)/9 -> 26, controls (309-2x18-2x4-1x4)/9 -> 29.
   Row = pitch - 4, so video lands 395 with 22-tall rows, controls 396 with 25. */
#define SET_HEAD_H   18.0f
#define SET_HEAD_GAP 0.0f
#define SET_BOX_PAD  4.0f
#define SET_SECT_GAP 4.0f

/* the content band: the tab row ends at 87, 396 is 8 above the description bar at 403 */
#define SET_PAGE_Y      87.0f
#define SET_PAGE_BOTTOM 396.0f
#define SET_ROW_GAP     4.0f

/* the controls page's own five-slot tab row (menu_controls.urc tabs 46 87, 16 tall) */
#define SET_TAB_X   46.0f
#define SET_TAB_Y   87.0f
#define SET_TAB_W   64.0f
#define SET_TAB_H   16.0f
#define SET_TAB_GAP 1.0f

#define SET_VIDEO_PITCH 26.0f
#define SET_CTL_PITCH   29.0f
#define SET_VIDEO_ROW_H (SET_VIDEO_PITCH - SET_ROW_GAP)
#define SET_CTL_ROW_H   (SET_CTL_PITCH - SET_ROW_GAP)

/* x 34..606 and the 4-unit label pad are the shipped pages' own content band
   (menu_gameoption.urc 34 103 320 104 / 359 103 247 104, labels at 38; menu_advancedvideo
   34/251).  The left column's own control ends 12 before the right column's first label --
   the shipped two-column pages' seam (menu_gameoption.urc value 194..350 against label 362,
   menu_advancedvideo.urc value+arrow 223..379 against label 391) -- so valx+valw pins that
   edge. */
static const settingsGeom_s s_videoCol[2] = {
    {"VidL", 38.0f, 160.0f, 198.0f, 117.0f, 34.0f, 283.0f, SET_VIDEO_PITCH, SET_VIDEO_ROW_H},
    {"VidR", 327.0f, 160.0f, 487.0f, 115.0f, 323.0f, 283.0f, SET_VIDEO_PITCH, SET_VIDEO_ROW_H}
};

/* the label column is one width everywhere; the longest label in the page's own font
   sets it, so a translated string can never be cut by a width this table guessed.
   The value box opens on the label box's own right edge: the shipped two-column pages
   run the pair edge to edge (menu_advancedvideo 38+185=223 with its value at 223,
   menu_gameoption 38+156=194 with its value at 194; menu_video/menu_audio leave 4). */
#define SET_LABEL_PAD 8.0f
#define SET_LABEL_GAP 0.0f

static void SettingsRect(UIWidget *wid, float x, float y, float w, float h)
{
    Event *ev = new Event(EV_Layout_Rect);

    /* the fifth arg drops the authored-frame latch (see MENUVersionCornerFixup) */
    ev->AddFloat(x);
    ev->AddFloat(y);
    ev->AddFloat(w);
    ev->AddFloat(h);
    ev->AddFloat(1.0f);
    wid->ProcessEvent(ev);
}

/* getTitleWidth answers in the unit the widget draws its text in: a virtual widget is
   authored in 640x480 and its font metrics come back multiplied by the display scale,
   while every frame here is authored.  Dividing the metric back is what keeps the label
   column a 640x480 width instead of a screen-pixel one. */
static float SettingsTitleWidth(UIWidget *wid)
{
    float w = wid->getTitleWidth();

    if (w > 0.0f && wid->isResizeable()) {
        w /= uid.scaleRes[0];
    }

    return w;
}

static UIWidget *SettingsHeader(
    UIWidget *container, const char *name, const char *title, float x, float y, float w
)
{
    UIWidget *wid = AdaptWidget(container, "Label", name, x, y, w, SET_HEAD_H);

    AdaptCommand(wid, "font", SET_FONT_HEAD, NULL);
    AdaptCommand(wid, "title", title, NULL);
    AdaptCommand(wid, "fgcolor", "1.000", "1.000", "1.000", "1.000", NULL);
    AdaptCommand(wid, "bgcolor", SET_COL_PANEL, "1.000", NULL);
    AdaptCommand(wid, "borderstyle", "3D_BORDER", NULL);
    return wid;
}

static UIWidget *SettingsPanel(
    UIWidget *container, const char *name, float x, float y, float w, float h
)
{
    UIWidget *wid = AdaptWidget(container, "Widget", name, x, y, w, h);

    AdaptCommand(wid, "fgcolor", "1", "1", "1", "1", NULL);
    AdaptCommand(wid, "bgcolor", "0.000", "0.000", "0.000", "0.750", NULL);
    AdaptCommand(wid, "borderstyle", "OUTLINE_BORDER", NULL);
    AdaptCommand(wid, "borderwidth", "1", NULL);
    AdaptCommand(wid, "bordercolor", SET_COL_PANEL, "1.000", NULL);
    return wid;
}

static UIWidget *SettingsRowLabel(
    UIWidget *container, const char *name, const char *title, float x, float y, float w, float h
)
{
    UIWidget *wid = AdaptWidget(container, "Label", name, x, y, w, h);

    AdaptCommand(wid, "font", SET_FONT_ROW, NULL);
    AdaptCommand(wid, "title", title, NULL);
    AdaptCommand(wid, "fgcolor", "1.00", "1.00", "1.00", "1.00", NULL);
    AdaptCommand(wid, "bgcolor", SET_COL_NAVY, "1.000", NULL);
    AdaptCommand(wid, "borderstyle", "3D_BORDER", NULL);
    AdaptCommand(wid, "horizontaljustify", "right", NULL);
    return wid;
}

static UIWidget *SettingsSwitchBox(
    UIWidget *container, const settingsRow_s *row, const char *name, float x, float y, float w, float h
)
{
    UIWidget *wid = AdaptWidget(container, "SwitchBox", name, x, y, w, h);
    int       i;

    AdaptCommand(wid, "linkcvar", row->cvar, NULL);
    AdaptCommand(wid, "font", SET_FONT_ROW, NULL);
    AdaptCommand(wid, "fgcolor", "1.00", "1.00", "1.00", "1.00", NULL);
    AdaptCommand(wid, "bgcolor", "0.000", "0.000", "0.000", "0.750", NULL);
    AdaptCommand(wid, "borderstyle", "OUTLINE_BORDER", NULL);
    AdaptCommand(wid, "bordercolor", SET_COL_PANEL, "1.000", NULL);
    AdaptCommand(wid, "horizontaljustify", "left", NULL);
    wid->ProcessEvent(new Event("clearoptions"));

    for (i = 0; i < row->nopt; i++) {
        Event *opt = new Event("option");

        opt->AddString(row->opt[i][0]);
        opt->AddString(row->latched ? va("%s;ui_settingsautoapply", row->opt[i][1])
                                    : row->opt[i][1]);
        opt->AddString(row->opt[i][2]);
        wid->ProcessEvent(opt);
    }

    return wid;
}

static UIWidget *SettingsCheckBox(
    UIWidget *container, const settingsRow_s *row, const char *name, float x, float y, float w, float h
)
{
    UIWidget *wid = AdaptWidget(container, "CheckBox", name, x, y, w, h);

    AdaptCommand(wid, "title", "", NULL);    /* the row label carries the text */
    AdaptCommand(wid, "linkcvar", row->cvar, NULL);
    AdaptCommand(wid, "font", SET_FONT_ROW, NULL);
    AdaptCommand(wid, "fgcolor", "1.00", "1.00", "1.00", "1.00", NULL);
    AdaptCommand(wid, "bgcolor", "0.50", "0.50", "0.50", "0.00", NULL);
    AdaptCommand(wid, "shadercolor", SET_COL_ORANGE, "1.000", NULL);
    AdaptCommand(wid, "hovershadercolor", SET_COL_ORANGE, "1.000", NULL);
    AdaptCommand(wid, "armedshadercolor", SET_COL_ORANGE, "1.000", NULL);
    AdaptCommand(wid, "selectedshadercolor", SET_COL_ORANGE, "1.000", NULL);
    AdaptCommand(wid, "borderstyle", "NONE", NULL);
    AdaptCommand(wid, "checked_shader", "textures/menu/checkbox_checked", NULL);
    AdaptCommand(wid, "unchecked_shader", "textures/menu/checkbox_unchecked", NULL);
    AdaptCommand(wid, "hovershader", "menu/generic/button-hover", NULL);
    AdaptCommand(wid, "armedshader", "menu/generic/button-press", NULL);
    AdaptCommand(wid, "horizontaljustify", "left", NULL);
    AdaptCommand(wid, "clicksound", "sound/misc/menu/click.wav", NULL);

    /* the mark is retail's own 16 in the shipped page's own 16-tall row, and it
       starts at the cvar: a row built from a table has no state of its own */
    if (wid->isSubclassOf(UICheckBox)) {
        ((UICheckBox *)wid)->UpdateData();
    }

    if (row->latched) {
        /* the cvar write is immediate, so the hook only has to follow it */
        AdaptCommand(wid, "checked_command", "ui_settingsautoapply", NULL);
        AdaptCommand(wid, "unchecked_command", "ui_settingsautoapply", NULL);
    }

    return wid;
}

static UIWidget *SettingsSlider(
    UIWidget *container, const settingsRow_s *row, const char *name, float x, float y, float w, float h
)
{
    char     lo[32];
    char     hi[32];
    char     step[32];
    UIWidget *wid;

    Com_sprintf(lo, sizeof(lo), "%g", row->lo);
    Com_sprintf(hi, sizeof(hi), "%g", row->hi);
    Com_sprintf(step, sizeof(step), "%g", row->step);

    wid = AdaptWidget(container, "Slider", name, x, y, w, h);

    AdaptCommand(wid, "linkcvar", row->cvar, NULL);
    AdaptCommand(wid, "font", SET_FONT_ROW, NULL);
    AdaptCommand(wid, "fgcolor", "1.00", "1.00", "1.00", "1.00", NULL);
    AdaptCommand(wid, "bgcolor", "0.000", "0.000", "0.000", "0.750", NULL);
    AdaptCommand(wid, "borderstyle", "OUTLINE_BORDER", NULL);
    AdaptCommand(wid, "bordercolor", SET_COL_PANEL, "1.000", NULL);
    AdaptCommand(wid, "setrange", lo, hi, NULL);
    AdaptCommand(wid, "stepsize", step, NULL);
    AdaptCommand(wid, "slidertype", row->type, NULL);
    AdaptCommand(wid, "clicksound", "sound/misc/menu/click.wav", NULL);

    if (row->latched) {
        /* the slider's own command runs on every write; the settle window in
           UI_SettingsAutoApplyFrame is what makes it one restart, not one a frame */
        AdaptCommand(wid, "command", "ui_settingsautoapply", NULL);
    }

    return wid;
}

/* Builds one page: a full-width section header, then its rows as label+value pairs
   flowing down two aligned columns.  `g` is the left column, `g+1` the right; a page
   with one column passes the same pointer twice and gets a single column.
   Every widget name carries the page prefix, because the named lookup walks every
   menu in the tree and the first hit wins. */
#define SET_ROWS_MAX 32

static int SettingsBuildRows(
    UIWidget             *container,
    const settingsRow_s  *rows,
    int                   count,
    const settingsGeom_s *cols,
    int                   ncols,
    float                 y,
    float                *bottom
)
{
    UIWidget *panel    = NULL;
    UIWidget *labels[SET_ROWS_MAX];
    UIWidget *ctls[SET_ROWS_MAX];
    float     rowy[SET_ROWS_MAX];
    int       rowcol[SET_ROWS_MAX];
    float     labelw   = 0.0f;
    float     paneltop = 0.0f;
    float     boxh;
    int       i;
    int       built   = 0;
    int       section = 0;
    int       secrow  = 0;
    int       bands   = 0;
    float     rowtop  = 0.0f;

    for (i = 0; i < count; i++) {
        const settingsRow_s  *row = &rows[i];
        const settingsGeom_s *g;
        char                  name[64];
        int                   band;
        int                   col;
        UIWidget             *ctl;
        UIWidget             *label;

        if (row->section) {
            if (panel) {
                boxh = bands * cols[0].pitch + SET_BOX_PAD;
                SettingsRect(panel, cols[0].boxx, paneltop, cols[1].boxx + cols[1].boxw - cols[0].boxx,
                             boxh);
                y = paneltop + boxh + SET_SECT_GAP;
            }

            SettingsHeader(container, va("%sHead%d", cols[0].prefix, ++section), row->section,
                           cols[0].boxx, y, cols[1].boxx + cols[1].boxw - cols[0].boxx);
            y += SET_HEAD_H + SET_HEAD_GAP;
            paneltop = y;
            panel = SettingsPanel(container, va("%sBox%d", cols[0].prefix, section),
                                  cols[0].boxx, paneltop,
                                  cols[1].boxx + cols[1].boxw - cols[0].boxx, 10.0f);
            secrow = 0;
            bands  = 0;
        }

        if (!row->widget || built >= SET_ROWS_MAX) {
            continue;
        }

        /* one column walks every row down the page; two fill a band left then right */
        col  = (ncols > 1) ? (secrow & 1) : 0;
        band = (ncols > 1) ? (secrow >> 1) : secrow;
        g    = &cols[col];

        /* the row sits the shipped 4 inside its panel and the tail is the same 4 under it */
        rowtop = paneltop + SET_BOX_PAD + band * g->pitch;

        Com_sprintf(name, sizeof(name), "%s_%s_label", g->prefix, row->cvar);
        label = SettingsRowLabel(container, name, row->label, g->labelx, rowtop, g->labelw, g->rowh);
        AdaptTouchTooltip(label, row->tooltip);

        Com_sprintf(name, sizeof(name), "%s_%s", g->prefix, row->cvar);

        if (!strcmp(row->widget, "SwitchBox")) {
            ctl = SettingsSwitchBox(container, row, name, g->valx, rowtop, g->valw, g->rowh);
        } else if (!strcmp(row->widget, "CheckBox")) {
            ctl = SettingsCheckBox(container, row, name, g->valx, rowtop, g->valw, g->rowh);
        } else {
            ctl = SettingsSlider(container, row, name, g->valx, rowtop, g->valw, g->rowh);
        }

        AdaptTouchTooltip(ctl, row->tooltip);

        if (row->latched) {
            SettingsBaselineRecord(row->cvar);
        }

        labels[built] = label;
        ctls[built]   = ctl;
        rowy[built]   = rowtop;
        rowcol[built] = col;
        built++;
        secrow++;
        bands = (ncols > 1) ? (secrow + 1) / 2 : secrow;
    }

    /* One width for the label column, taken from the longest label the page carries.
       The row keeps the slot the build pass gave it -- the slot is read back out of
       rowy/rowcol, never recounted, so a section boundary cannot move a row. */
    for (i = 0; i < built; i++) {
        float w = SettingsTitleWidth(labels[i]);

        if (w > labelw) {
            labelw = w;
        }
    }
    labelw += SET_LABEL_PAD;

    if (labelw > cols[0].labelw) {
    }

    for (i = 0; i < built; i++) {
        const settingsGeom_s *g = &cols[rowcol[i]];
        float                 valx = g->labelx + labelw + SET_LABEL_GAP;

        SettingsRect(labels[i], g->labelx, rowy[i], labelw, g->rowh);
        SettingsRect(ctls[i], valx, rowy[i], g->valx + g->valw - valx, g->rowh);
    }

    if (panel) {
        boxh = bands * cols[0].pitch + SET_BOX_PAD;
        SettingsRect(panel, cols[0].boxx, paneltop, cols[1].boxx + cols[1].boxw - cols[0].boxx,
                     boxh);
        y = paneltop + boxh;
    }

    *bottom = y;
    return built;
}

/* The video page is rebuilt, so everything stays hidden except the page switcher,
   the description bar, the page's own LCARS chrome and the Main Menu pair.  getTitle
   hands back the translated string, not the $$token$$ the page data carries, so the
   keep list is compared both ways. */
static const char *const s_videoKeepTitles[] = {
    "$$Controls$$", "$$Video$$", "$$Audio$$", "$$GameOptions$$", "$$MainMenu$$", NULL
};

/* background.inc's panels and logo: Widget resources with no title, so the title test
   dropped them and this page alone lost its LCARS art. */
static const char *const s_videoKeepNames[] = {
    "main_bkg_01", "main_bkg_02", "main_bkg_03",
    "main_bkg_04", "main_bkg_05", "main_bkg_06",
    "logo", "tooltip_video", NULL
};

static qboolean SettingsNameKeeps(const char *name)
{
    int j;

    if (!name || !name[0]) {
        return qfalse;
    }

    for (j = 0; s_videoKeepNames[j]; j++) {
        if (!strcmp(name, s_videoKeepNames[j])) {
            return qtrue;
        }
    }

    return qfalse;
}

/* A row keeps its page slot only when its title is one of the five above.  The
   comparison is against the translated string getTitle hands back AND against the
   token the page data carries, because a token that resolves to nothing leaves the
   title empty and an empty title must never keep a row. */
static qboolean SettingsVideoKeeps(UIWidget *wid)
{
    const char *title;
    int         j;

    if (SettingsNameKeeps(wid->getName())) {
        return qtrue;
    }

    title = wid->getTitle();
    if (!title || !title[0]) {
        return qfalse;
    }

    for (j = 0; s_videoKeepTitles[j]; j++) {
        const char *want = s_videoKeepTitles[j];

        if (!stricmp(title, want)) {
            return qtrue;
        }

        if (isStringResource(want)) {
            const char *resolved = getStringResource(want);

            if (resolved && !stricmp(title, resolved)) {
                return qtrue;
            }
        }
    }

    return qfalse;
}

static void SettingsHideVideoRetail(UIWidget *container)
{
    Container<UIWidget *>& children = container->getChildren();
    int                    i;

    for (i = 1; i <= children.NumObjects(); i++) {
        UIWidget   *wid  = children.ObjectAt(i);
        const char *name = wid->getName();

        if (SettingsNameKeeps(name)) {
            /* the chrome a rebuild has to leave standing: the row names it, so a boot
               proves the art is still there instead of assuming it */
            continue;
        }

        if (!SettingsVideoKeeps(wid)) {
            wid->Disable();
        }
    }

}

static settingsRow_s s_videoRows[] = {
    /* Desktop display mode & quality (4 bands = 7 rows; total 9 bands lands at y=395). */
    {"Display & Quality", "$$VideoMode$$", "r_mode", "SwitchBox",
     {{"Native", "set r_mode -2", "-2"},
      {"Custom", "set r_mode -1", "-1"},
      {"1024x768", "set r_mode 6", "6"},
      {"1280x720", "set r_mode 12", "12"},
      {"1280x1024", "set r_mode 8", "8"},
      {"1600x900", "set r_mode 13", "13"},
      {"1600x1200", "set r_mode 9", "9"},
      {"1920x1080", "set r_mode 14", "14"},
      {"2560x1440", "set r_mode 15", "15"},
      {"3840x2160", "set r_mode 16", "16"}},
     10, 0, 0, 0, NULL, 1, "$$SetVideoResolution$$"},

    /* retail's own row (menu_video.urc rect 162 188 120 16, linkcvar r_fullscreen):
       CVAR_LATCH, so a change lands when the auto-apply restarts the renderer. */
    {NULL, "$$FullScreen$$", "r_fullscreen", "SwitchBox",
     {{"Full Screen", "set r_fullscreen 1", "1"},
      {"Windowed", "set r_fullscreen 0", "0"}},
     2, 0, 0, 0, NULL, 1, "$$SetFullScreen$$"},

    {NULL, "VSync", "r_swapInterval", "SwitchBox",
     {{"$$Off$$", "set r_swapInterval 0", "0"},
      {"Mailbox", "set r_swapInterval 1", "1"},
      {"FIFO", "set r_swapInterval 2", "2"}},
     3, 0, 0, 0, NULL, 0, "Tear-free Mailbox triple-buffered VSync (default), strict FIFO, or Off."},

    {NULL, "Frame Rate Limit", "com_maxfps", "SwitchBox",
     {{"$$Off$$", "set com_maxfps 0", "0"},
      {"60", "set com_maxfps 60", "60"},
      {"120", "set com_maxfps 120", "120"},
      {"144", "set com_maxfps 144", "144"}},
     4, 0, 0, 0, NULL, 0, "The most frames a second the engine will draw.  Off is uncapped."},

    {NULL, "$$Brightness$$", "r_gamma", "Slider",
     {{0}}, 0, 0.5f, 3.0f, 0.1f, "float", 1,
     "How bright everything is.  Changing it re-bakes the textures, so it restarts."},

    {NULL, "$$TextureQuality$$", "r_picmip", "SwitchBox",
     {{"$$Low$$", "set r_picmip 2", "2"},
      {"$$Medium$$", "set r_picmip 1", "1"},
      {"$$High$$", "set r_picmip 0", "0"}},
     3, 0, 0, 0, NULL, 1, "How far textures are shrunk.  Changing it restarts the renderer."},

    {NULL, "FPS Counter", "cg_drawFPS", "CheckBox",
     {{0}}, 0, 0, 0, 0, NULL, 0, "The frames-per-second readout in the corner"},

    {NULL, "Anti-Aliasing", "r_ext_multisample", "SwitchBox",
     {{"$$Off$$", "set r_ext_multisample 0", "0"},
      {"2x MSAA", "set r_ext_multisample 2", "2"},
      {"4x MSAA", "set r_ext_multisample 4", "4"}},
     3, 0, 0, 0, NULL, 1, "Hardware multisample edge smoothing.  Changing it restarts the renderer."},

    /* Cut, both targets: Simple Lighting (r_light_simple), Simple Lighting Reach
       (r_light_simple_dist) and Vertex Lighting (r_vertexLight) are off the page.  They
       are the flat-light path and the page offers the lit one; the cvars stay registered
       in the renderers with their own flags and defaults, and the seed keeps pinning
       r_light_simple 0 / r_light_simple_dist 5000, so an install that archived the flat
       path still lands on the lit path.  Curving a bad value back is the only thing this
       page ever did with them, and nothing renders from this table. */

    {"Lighting", "$$DynamicLights$$", "r_dynamiclight", "CheckBox",
     {{0}}, 0, 0, 0, 0, NULL, 0, "The weapon and muzzle lights"},

    /* both option lists are the shipped pages' own (menu_advancedvideo.urc: shadows
       447..449, flares 527..529), in the shipped order and at the shipped values.
       Flares is the one deliberate cut: two of the shipped three, the half tier
       dropped (see DESIGN-MENU-GRAMMAR.md). */
    {NULL, "$$Shadows$$", "cg_shadows", "SwitchBox",
     {{"$$None$$", "set cg_shadows 0", "0"},
      {"$$Simple$$", "set cg_shadows 1", "1"},
      {"$$Stencil$$", "set cg_shadows 2", "2"}},
     3, 0, 0, 0, NULL, 0, "The blob under a character"},

    {NULL, "$$Flares$$", "r_flares", "SwitchBox",
     {{"$$None$$", "set r_flares 0", "0"},
      {"$$Precise$$", "set r_flares 2", "2"}},
     2, 0, 0, 0, NULL, 0, "The light halos"},

    {NULL, "Direct-FX", "r_directFx", "SwitchBox",
     {{"Classic", "set r_directFx 0", "0"},
      {"Enhanced", "set r_directFx 1", "1"}},
     2, 0, 0, 0, NULL, 0, "OpenHazard2 zero-FBO lighting, bloom halos, light shafts & atmosphere (F8)."},

    {"Effects & Detail", "Geometry Detail", "r_subdivisions", "SwitchBox",
     {{"$$Low$$", "set r_subdivisions 8", "8"},
      {"$$Medium$$", "set r_subdivisions 4", "4"},
      {"$$High$$", "set r_subdivisions 2", "2"}},
     3, 0, 0, 0, NULL, 1, "How finely curves are cut.  Changing it restarts the renderer."},

    {NULL, "Effect Detail", "cg_effectdetail", "SwitchBox",
     {{"$$Low$$", "set cg_effectdetail 0.5", "0.5"},
      {"$$Medium$$", "set cg_effectdetail 0.8", "0.8"},
      {"$$High$$", "set cg_effectdetail 1.0", "1.0"}},
     3, 0, 0, 0, NULL, 0, "How many effect sprites spawn"},

    /* Curve Detail is cut, both targets: r_lodCurveError is CVAR_CHEAT
       (tr_init.c) and Cvar_SetCheatState resets it on every server connect. */

    {NULL, "$$DeformGeometry$$", "r_allowGeometryDeforms", "CheckBox",
     {{0}}, 0, 0, 0, 0, NULL, 0, "Surfaces that wave and bulge"},

    {NULL, "$$DetailSurfaces$$", "r_detailSurfaces", "CheckBox",
     {{0}}, 0, 0, 0, 0, NULL, 0, "The extra detail pass on some surfaces"},

    {NULL, "$$DetailTextures$$", "r_detailtextures", "CheckBox",
     {{0}}, 0, 0, 0, 0, NULL, 1, "The close-up grain on walls and floors"},

    {NULL, "$$WallDecals$$", "cg_marks", "CheckBox",
     {{0}}, 0, 0, 0, 0, NULL, 0, "Bullet holes and scorch marks"},
};

static void SettingsAdaptVideo(UIWidget *container)
{
    float bottom = 0.0f;

    s_settingsTooltipBar = "tooltip_video";

    /* the first section header: a real widget, so the guard actually holds */
    if (container->FindWidget(va("%sHead1", s_videoCol[0].prefix))) {
        return;    // built once; a reload re-runs the pass
    }

    SettingsBaselineClear();
    SettingsHideVideoRetail(container);

    SettingsBuildRows(container, s_videoRows,
                              (int)(sizeof(s_videoRows) / sizeof(s_videoRows[0])),
                              s_videoCol, 2, SET_PAGE_Y, &bottom);
}


/* ---- the save and load pages ----

   Retail's two slot pages: a 536-wide list of 16-tall rows that stops at 378 of the
   396 the band holds, 16-tall text buttons under it, and an activation that always
   detours through a confirmation page.  This pass retires the retail widgets and
   builds the page the settings pages are built by.

   Band 87..396 (the shipped pages' own content band, the settings pages' too).  The
   list takes the left 384, the screenshot and the three actions the right 142.
   FILL-THE-BAND LAW, the settings pages': itemheight = (309 - 18 - 4) / 8 = 35, and
   the remainder is the tail under the list.  A slot row holds two lines of the level
   name, so the faces step down one and each column states its own requirement at its
   own face, the name taking what is left; UITable::LayoutHeader frames the headers
   from the same widths. */

#define SV_ROWS        8
#define SV_HEAD_H      18.0f
#define SV_BOX_PAD     4.0f
#define SV_BAR_W       12.0f
#define SV_LIST_X      46.0f
#define SV_LIST_W      384.0f
#define SV_SIDE_X      440.0f
#define SV_SIDE_W      142.0f
#define SV_TIME_W      118.0f
#define SV_DATE_W      113.0f
#define SV_NAME_MIN    86.0f
#define SV_NAME_MAX    200.0f
#define SV_BTN_H       50.0f
#define SV_BTN_GAP     6.0f

/* the shipped pages' own palette and faces (menu_loadgame.urc 143/155), one step
   down from the settings law because the row band holds two lines; the three
   actions are 50-tall thumb targets and keep the settings law's own pair. */
#define SV_COL_NAVY    "0.122", "0.157", "0.251"
#define SV_COL_PANEL   "0.278", "0.365", "0.510"
#define SV_COL_ORANGE  "0.953", "0.667", "0.271"
#define SV_FONT_ROW    "serpentinemedium-10"
#define SV_FONT_HEAD   "serpentinemedium-12"
#define SV_FONT_BTN    "serpentinemedium-14"

/* background.inc and mp-background.inc, the pages' own LCARS art */
static const char *const s_svKeepNames[] = {
    "main_bkg_01", "main_bkg_02", "main_bkg_03",
    "main_bkg_04", "main_bkg_05", "main_bkg_06",
    "mp_bkg_01", "mp_bkg_02", "mp_bkg_03",
    "mp_bkg_04", "mp_bkg_05", "mp_bkg_06",
    "logo", NULL
};

static qboolean SaveLoadNameKeeps(const char *name)
{
    int j;

    if (!name || !name[0]) {
        return qfalse;
    }

    for (j = 0; s_svKeepNames[j]; j++) {
        if (!strcmp(name, s_svKeepNames[j])) {
            return qtrue;
        }
    }

    return qfalse;
}

/* The page's own title is kept by title, both ways, the video page's rule: the shipped
   data carries the $$token$$ and getTitle hands back the translated string. */
static qboolean SaveLoadTitleKeeps(UIWidget *wid, const char *token)
{
    const char *title = wid->getTitle();
    const char *want[2];
    int         i;

    if (!title || !title[0]) {
        return qfalse;
    }

    want[0] = token;
    want[1] = isStringResource(token) ? getStringResource(token) : NULL;

    for (i = 0; i < 2; i++) {
        if (want[i] && !stricmp(title, want[i])) {
            return qtrue;
        }
    }

    return qfalse;
}

static void SaveLoadRetireRetail(UIWidget *container, const char *tooltip, const char *titleToken)
{
    Container<UIWidget *>& children = container->getChildren();
    int                    i;

    for (i = 1; i <= children.NumObjects(); i++) {
        UIWidget *wid = children.ObjectAt(i);

        if (SaveLoadNameKeeps(wid->getName())) {
            continue;
        }

        if (tooltip && !strcmp(wid->getName(), tooltip)) {
            continue;
        }

        if (SaveLoadTitleKeeps(wid, titleToken)) {
            continue;
        }

        /* Disable alone does not hold: the update walk re-Enables any widget whose
           shipped visibilityProperty still reads true, and the main-menu ship came
           back through it to draw behind the rebuilt page */
        wid->clearGameplayProperty();
        wid->Disable();
    }
}

static UIWidget *SaveLoadTemplate(
    UIWidget *container, const char *name, const char *font, const char *justify, qboolean header
)
{
    UIWidget *wid = AdaptWidget(container, "Label", name, 0.0f, 0.0f, 100.0f, SV_HEAD_H);

    AdaptCommand(wid, "font", font, NULL);
    AdaptCommand(wid, "horizontaljustify", justify, NULL);

    if (header) {
        AdaptCommand(wid, "title", "", NULL);
        AdaptCommand(wid, "fgcolor", "1.000", "1.000", "1.000", "1.000", NULL);
        AdaptCommand(wid, "bgcolor", SV_COL_PANEL, "1.000", NULL);
        AdaptCommand(wid, "borderstyle", "3D_BORDER", NULL);
        AdaptCommand(wid, "verticaljustify", "center", NULL);
    } else {
        /* the shipped list's own cell palette (menu_loadgame.urc 143-148) */
        AdaptCommand(wid, "fgcolor", SV_COL_PANEL, "1.000", NULL);
        AdaptCommand(wid, "hoverfgcolor", SV_COL_PANEL, "1.000", NULL);
        AdaptCommand(wid, "hoverbgcolor", SV_COL_ORANGE, "0.500", NULL);
        AdaptCommand(wid, "selectedfgcolor", "1.000", "1.000", "1.000", "1.000", NULL);
        AdaptCommand(wid, "selectedbgcolor", SV_COL_PANEL, "0.750", NULL);
        AdaptCommand(wid, "clicksound", "sound/misc/menu/click.wav", NULL);
    }

    return wid;
}

static UIWidget *SaveLoadButton(
    UIWidget *container, const char *name, const char *title, const char *command,
    float x, float y, const char *font
)
{
    UIWidget *wid = AdaptWidget(container, "Button", name, x, y, SV_SIDE_W, SV_BTN_H);

    AdaptCommand(wid, "title", title, NULL);
    AdaptCommand(wid, "font", font, NULL);
    AdaptCommand(wid, "fgcolor", "1.000", "1.000", "1.000", "1.000", NULL);
    AdaptCommand(wid, "bgcolor", SV_COL_NAVY, "1.000", NULL);
    AdaptCommand(wid, "borderstyle", "3D_BORDER", NULL);
    AdaptCommand(wid, "hovershader", "menu/generic/button-hover", NULL);
    AdaptCommand(wid, "pressedshader", "menu/generic/button-press", NULL);
    AdaptCommand(wid, "clicksound", "sound/misc/menu/click.wav", NULL);
    AdaptCommand(wid, "stuffcommand", command, NULL);

    return wid;
}

static void SaveLoadAdapt(UIWidget *container, qboolean isSave)
{
    const char *listname = isSave ? "SaveSlotList" : "LoadSlotList";
    const char *tooltip  = isSave ? "tooltip_savegame" : "tooltip_loadgame";
    const char *titleTok = isSave ? "$$SaveGame$$" : "$$LoadGame$$";
    const char *action   = isSave ? "ui_savegame" : "ui_loadgame";
    char        cell[64];
    char        head[64];
    char        scroll[64];
    char        shotname[64];
    UIWidget   *list;
    UIWidget   *shot;
    UIWidget   *shothead;
    float       itemh;
    float       datew;
    float       namew;
    float       y;

    if (container->FindWidget(listname)) {
        return;    // built once
    }

    Com_sprintf(cell, sizeof(cell), "%sCell", listname);
    Com_sprintf(head, sizeof(head), "%sHead", listname);
    Com_sprintf(scroll, sizeof(scroll), "%sScroll", isSave ? "save" : "load");
    Com_sprintf(shotname, sizeof(shotname), "%sShotHead", listname);

    SaveLoadRetireRetail(container, tooltip, titleTok);

    SaveLoadTemplate(container, cell, SV_FONT_ROW, "left", qfalse);
    SaveLoadTemplate(container, head, SV_FONT_HEAD, "left", qtrue);

    itemh = ((SET_PAGE_BOTTOM - SET_PAGE_Y) - SV_HEAD_H - SV_BOX_PAD) / (float)SV_ROWS;
    itemh = (float)(int)itemh;

    list = AdaptWidget(container, "Table", listname, SV_LIST_X, SET_PAGE_Y, SV_LIST_W,
                       SV_HEAD_H + itemh * SV_ROWS + SV_BOX_PAD);

    AdaptCommand(list, "fgcolor", "1.00", "1.00", "1.00", "1.00", NULL);
    AdaptCommand(list, "bgcolor", "0.000", "0.000", "0.000", "0.750", NULL);
    AdaptCommand(list, "borderstyle", "OUTLINE_BORDER", NULL);
    AdaptCommand(list, "bordercolor", SV_COL_ORANGE, "1.000", NULL);
    AdaptCommand(list, "headerheight", "18", NULL);
    AdaptCommand(list, "itemheight", va("%d", (int)itemh), NULL);
    AdaptCommand(list, "allowusersort", "0", NULL);
    AdaptCommand(list, "scrollbartemplate", scroll, NULL);
    AdaptCommand(list, "scrollbar_width", "12", NULL);

    /* one geometry: the two columns that state their own requirement take it, the name
       takes what is left and never drops under the widest word the data puts in it */
    datew = SV_DATE_W;
    namew = SV_LIST_W - SV_BAR_W - SV_TIME_W - datew;

    if (namew < SV_NAME_MIN) {
        datew -= SV_NAME_MIN - namew;
        namew = SV_NAME_MIN;
    }

    AdaptCommand(list, "tablecolumn", cell, va("%g", namew), "alpha", head, "$$Name$$", NULL);
    AdaptCommand(list, "tablecolumn", cell, va("%g", SV_TIME_W), "alpha", head, "$$ElapsedTime$$", NULL);
    AdaptCommand(list, "tablecolumn", cell, va("%g", datew), "alpha", head, "$$DateTime$$", NULL);
    AdaptCommand(list, "tablecolumn", cell, "0", "alpha", head, "FileName", NULL);
    AdaptCommand(list, "tablecolumn", cell, "0", "int", head, "Timestamp", NULL);

    /* Standard desktop interaction: single-click selects a slot (updating the
       screenshot preview and enabling Delete/Save/Load), double-click or the
       action button activates it. */
    AdaptCommand(list, "selectedcommand", "ui_getsavegameinfo", "4", NULL);
    AdaptCommand(list, "activatecommand", action, NULL);
    AdaptCommand(list, "autofit", "1", "3", va("%g", SV_NAME_MAX), NULL);

    AdaptCommand(list, "hovercommand",
                 va("globalwidgetcommand %s title \"$$SelectSaveGame$$\"", tooltip), NULL);
    AdaptCommand(list, "hoverexitcommand", va("globalwidgetcommand %s title \"\"", tooltip), NULL);

    /* the page fills its own list on show: retail's showcommand, the new list's name */
    container->ClearShowCommands();
    AdaptCommand(container, "showcommand",
                 va("globalwidgetcommand %s deleteallitems;ui_setloadsavegamelist %s %d;"
                    "ui_getsavegames\n",
                    listname, listname, isSave ? 1 : 0),
                 NULL);

    /* the screenshot, the shipped panel one size up from retail's 124x92 */
    shothead = AdaptWidget(container, "Label", shotname, SV_SIDE_X, SET_PAGE_Y, SV_SIDE_W, SV_HEAD_H);
    AdaptCommand(shothead, "font", SV_FONT_HEAD, NULL);
    AdaptCommand(shothead, "title", "$$Screenshot$$", NULL);
    AdaptCommand(shothead, "fgcolor", "1.000", "1.000", "1.000", "1.000", NULL);
    AdaptCommand(shothead, "bgcolor", SV_COL_PANEL, "1.000", NULL);
    AdaptCommand(shothead, "borderstyle", "3D_BORDER", NULL);

    shot = AdaptWidget(container, "Label", va("%sShot", listname), SV_SIDE_X, SET_PAGE_Y + SV_HEAD_H,
                       SV_SIDE_W, 106.0f);
    AdaptCommand(shot, "bgcolor", "0.000", "0.000", "0.000", "0.500", NULL);
    AdaptCommand(shot, "borderstyle", "OUTLINE_BORDER", NULL);
    AdaptCommand(shot, "bordercolor", "0.125", "0.157", "0.251", "1.000", NULL);
    AdaptCommand(shot, "shader", "sysimg/2d/default-map-screen.tga", NULL);
    AdaptCommand(shot, "shaderProperty", "LoadSaveGame", "ScreenShotShader", NULL);

    y = SET_PAGE_Y + SV_HEAD_H + 106.0f + 8.0f;

    SaveLoadButton(container, va("%sAction", listname), isSave ? "$$Save$$" : "$$Load$$", action,
                   SV_SIDE_X, y, SV_FONT_BTN);
    SaveLoadButton(container, va("%sDelete", listname), "$$Delete$$", "showmenu deletesavegame",
                   SV_SIDE_X, y + SV_BTN_H + SV_BTN_GAP, SV_FONT_HEAD);
    SaveLoadButton(container, va("%sBack", listname), "$$Back$$", "popmenu 1", SV_SIDE_X,
                   y + 2 * (SV_BTN_H + SV_BTN_GAP), SV_FONT_HEAD);
}


void UI_AdaptSettingsMenus(void)
{
    const int rowCount = (int)(sizeof(s_adaptRows) / sizeof(s_adaptRows[0]));
    int       i;

    for (i = 1; i <= uWinMan.GetChildCount(); i++) {
        UIWidget *container = uWinMan.GetChild(i);
        int       j;

        if (!container || !container->isSubclassOf(UIWidgetContainer)) {
            continue;
        }

        for (j = 0; j < rowCount; j++) {
            if (!stricmp(container->getName(), s_adaptRows[j].menu)) {
                AdaptHideRow(container, &s_adaptRows[j]);
            }
        }

        if (!stricmp(container->getName(), "video")) {
            SettingsAdaptVideo(container);
        } else if (!stricmp(container->getName(), "loadgame")) {
            SaveLoadAdapt(container, qfalse);
        } else if (!stricmp(container->getName(), "savegame")) {
            SaveLoadAdapt(container, qtrue);
        }
    }
}
