/*
 * Copyright (C) 2008 Vincent Povirk
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define COBJMACROS
#include <windows.h>
#include <shellapi.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include "wine/debug.h"
#include "wine/list.h"
#include "explorer_private.h"
#include "resource.h"
#include <stdlib.h>
#include <uxtheme.h>
#include <vssym32.h>
static void show_classic_startmenu(HWND hwnd);

WINE_DEFAULT_DEBUG_CHANNEL(explorer);

struct menu_item
{
    struct list entry;
    LPWSTR displayname;

    /* parent information */
    struct menu_item* parent;
    LPITEMIDLIST pidl; /* relative to parent; absolute if parent->pidl is NULL */

    /* folder information */
    IShellFolder* folder;
    struct menu_item* base;
    HMENU menuhandle;
    BOOL menu_filled;
    HBITMAP hbitmap;
};

static struct list items = LIST_INIT(items);

static struct menu_item root_menu;
static struct menu_item public_startmenu;
static struct menu_item user_startmenu;

extern IShellLinkW *load_shelllink(const WCHAR *path);
extern HICON extract_icon(IShellLinkW *link, BOOL large_icon);

#define MENU_ID_RUN 1
#define MENU_ID_EXIT 2

static ULONG copy_pidls(struct menu_item* item, LPITEMIDLIST dest)
{
    ULONG item_size;
    ULONG bytes_copied = 2;

    if (item->parent->pidl)
    {
        bytes_copied = copy_pidls(item->parent, dest);
    }

    item_size = ILGetSize(item->pidl);

    if (dest)
        memcpy(((char*)dest) + bytes_copied - 2, item->pidl, item_size);

    return bytes_copied + item_size - 2;
}

static LPITEMIDLIST build_pidl(struct menu_item* item)
{
    ULONG length;
    LPITEMIDLIST result;

    length = copy_pidls(item, NULL);

    result = CoTaskMemAlloc(length);

    copy_pidls(item, result);

    return result;
}

static void exec_item(struct menu_item* item)
{
    LPITEMIDLIST abs_pidl;
    SHELLEXECUTEINFOW sei;

    abs_pidl = build_pidl(item);

    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_IDLIST;
    sei.nShow = SW_SHOWNORMAL;
    sei.lpIDList = abs_pidl;

    ShellExecuteExW(&sei);

    CoTaskMemFree(abs_pidl);
}

static HRESULT pidl_to_shellfolder(LPITEMIDLIST pidl, LPWSTR *displayname, IShellFolder **out_folder)
{
    IShellFolder* parent_folder=NULL;
    LPCITEMIDLIST relative_pidl=NULL;
    STRRET strret;
    HRESULT hr;

    hr = SHBindToParent(pidl, &IID_IShellFolder, (void**)&parent_folder, &relative_pidl);

    if (displayname)
    {
        if (SUCCEEDED(hr))
            hr = IShellFolder_GetDisplayNameOf(parent_folder, relative_pidl, SHGDN_INFOLDER, &strret);

        if (SUCCEEDED(hr))
            hr = StrRetToStrW(&strret, NULL, displayname);
    }

    if (SUCCEEDED(hr))
        hr = IShellFolder_BindToObject(parent_folder, relative_pidl, NULL, &IID_IShellFolder, (void**)out_folder);

    if (parent_folder)
        IShellFolder_Release(parent_folder);

    return hr;
}

static BOOL shell_folder_is_empty(IShellFolder* folder)
{
    IEnumIDList* enumidl;
    LPITEMIDLIST pidl=NULL;

    if (IShellFolder_EnumObjects(folder, NULL, SHCONTF_NONFOLDERS, &enumidl) == S_OK)
    {
        if (IEnumIDList_Next(enumidl, 1, &pidl, NULL) == S_OK)
        {
            CoTaskMemFree(pidl);
            IEnumIDList_Release(enumidl);
            return FALSE;
        }

        IEnumIDList_Release(enumidl);
    }

    if (IShellFolder_EnumObjects(folder, NULL, SHCONTF_FOLDERS, &enumidl) == S_OK)
    {
        BOOL found = FALSE;
        IShellFolder *child_folder;

        while (!found && IEnumIDList_Next(enumidl, 1, &pidl, NULL) == S_OK)
        {
            if (IShellFolder_BindToObject(folder, pidl, NULL, &IID_IShellFolder, (void *)&child_folder) == S_OK)
            {
                if (!shell_folder_is_empty(child_folder))
                    found = TRUE;

                IShellFolder_Release(child_folder);
            }

            CoTaskMemFree(pidl);
        }

        IEnumIDList_Release(enumidl);

        if (found)
            return FALSE;
    }

    return TRUE;
}

static HBITMAP icon_to_bitmap(HICON hicon)
{
    ICONINFO iconInfo;
    BITMAP bitmapInfo;
    HBITMAP hbitmap;
    HDC hdc = NULL;
    BITMAPINFO bmi;
    void* bits = NULL;

    if (!GetIconInfo(hicon, &iconInfo))
    {
        DestroyIcon(hicon);
        return NULL;
    }

    if (iconInfo.hbmColor)
        GetObjectW(iconInfo.hbmColor, sizeof(BITMAP), &bitmapInfo);
    else if (iconInfo.hbmMask)
        GetObjectW(iconInfo.hbmMask, sizeof(BITMAP), &bitmapInfo);
    else
    {
        DeleteObject(iconInfo.hbmColor);
        DeleteObject(iconInfo.hbmMask);
        DestroyIcon(hicon);
        return NULL;
    }

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bitmapInfo.bmWidth;
    bmi.bmiHeader.biHeight = -bitmapInfo.bmHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    hdc = GetDC(NULL);
    hbitmap = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, hdc);

    if (hbitmap && bits)
        ZeroMemory(bits, bitmapInfo.bmWidth * bitmapInfo.bmHeight * 4);

    hdc = CreateCompatibleDC(NULL);
    if (hbitmap) SelectObject(hdc, hbitmap);
    DrawIconEx(hdc, 0, 0, hicon, bitmapInfo.bmWidth, bitmapInfo.bmHeight, 0, NULL, DI_NORMAL);
    DeleteDC(hdc);

    if (iconInfo.hbmColor) DeleteObject(iconInfo.hbmColor);
    if (iconInfo.hbmMask) DeleteObject(iconInfo.hbmMask);
    DestroyIcon(hicon);
    return hbitmap;
}

static int get_icon_index(WCHAR *name, BOOL folder)
{
    int iconIndex;

    if (!lstrcmpW(L"Control Panel", name))
    {
        iconIndex = 36;
    }
    else if (!lstrcmpW(L"Programs", name))
    {
        iconIndex = 513;
    }
    else if (!lstrcmpW(L"Internet Settings", name))
    {
        iconIndex = 14;
    }
    else if (!lstrcmpW(L"System Tools", name))
    {
        iconIndex = 37;
    }
    else if (!lstrcmpW(L"Game Controllers", name))
    {
        iconIndex = 514;
    }
    else if (!lstrcmpW(L"Add/Remove Programs", name))
    {
        iconIndex = 148;
    }
    else if (!lstrcmpW(L"Display Settings", name))
    {
        iconIndex = 177;
    }
    else
    {
        iconIndex = folder ? 4 : 30;
    }

    return -iconIndex;
}

/* add an individual file or folder to the menu, takes ownership of pidl */
static struct menu_item* add_shell_item(struct menu_item* parent, LPITEMIDLIST pidl)
{
    struct menu_item* item;
    MENUITEMINFOW mii;
    HMENU parent_menu;
    int existing_item_count, i;
    BOOL match = FALSE;
    SFGAOF flags;

    item = calloc( 1, sizeof(struct menu_item) );

    if (parent->pidl == NULL)
    {
        pidl_to_shellfolder(pidl, &item->displayname, &item->folder);
    }
    else
    {
        STRRET strret;

        if (SUCCEEDED(IShellFolder_GetDisplayNameOf(parent->folder, pidl, SHGDN_INFOLDER, &strret)))
            StrRetToStrW(&strret, NULL, &item->displayname);

        flags = SFGAO_FOLDER;
        IShellFolder_GetAttributesOf(parent->folder, 1, (LPCITEMIDLIST*)&pidl, &flags);

        if (flags & SFGAO_FOLDER)
            IShellFolder_BindToObject(parent->folder, pidl, NULL, &IID_IShellFolder, (void *)&item->folder);
    }

    if (item->folder && shell_folder_is_empty(item->folder))
    {
        IShellFolder_Release(item->folder);
        free( item->displayname );
        free( item );
        CoTaskMemFree(pidl);
        return NULL;
    }

    parent_menu = parent->menuhandle;

    item->parent = parent;
    item->pidl = pidl;
    item->hbitmap = NULL;

    existing_item_count = GetMenuItemCount(parent_menu);
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_SUBMENU|MIIM_DATA;

    /* search for an existing menu item with this name or the spot to insert this item */
    if (parent->pidl != NULL)
    {
        for (i=0; i<existing_item_count; i++)
        {
            struct menu_item* existing_item;
            int cmp;

            GetMenuItemInfoW(parent_menu, i, TRUE, &mii);
            existing_item = ((struct menu_item*)mii.dwItemData);

            if (!existing_item)
                continue;

            /* folders before files */
            if (existing_item->folder && !item->folder)
                continue;
            if (!existing_item->folder && item->folder)
                break;

            cmp = CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, item->displayname, -1, existing_item->displayname, -1);

            if (cmp == CSTR_LESS_THAN)
                break;

            if (cmp == CSTR_EQUAL)
            {
                match = TRUE;
                break;
            }
        }
    }
    else
        /* This item manually added to the root menu, so put it at the end */
        i = existing_item_count;

    if (!match)
    {
        HICON hicon = NULL;
        WCHAR wszPath[MAX_PATH];
        LPITEMIDLIST abs_pidl;
        IShellLinkW *link;        

        /* no existing item with the same name; just add it */
        mii.fMask = MIIM_STRING|MIIM_DATA|MIIM_BITMAP;
        mii.dwTypeData = item->displayname;
        mii.dwItemData = (ULONG_PTR)item;

        abs_pidl = build_pidl(item);
        SHGetPathFromIDListW(abs_pidl, wszPath);
        CoTaskMemFree(abs_pidl);

        if (item->folder)
        {
            MENUINFO mi;
            item->menuhandle = CreatePopupMenu();
            mii.fMask |= MIIM_SUBMENU;
            mii.hSubMenu = item->menuhandle;

            mi.cbSize = sizeof(mi);
            mi.fMask = MIM_MENUDATA|MIM_STYLE;
            mi.dwStyle = MNS_CHECKORBMP;
            mi.dwMenuData = (ULONG_PTR)item;
            SetMenuInfo(item->menuhandle, &mi);
        }
        else if ((link = load_shelllink(wszPath))) 
        {
            hicon = extract_icon(link, FALSE);
            IShellLinkW_Release(link);
        }        

        if (!hicon)
        {
            int iconIndex = get_icon_index(item->displayname, item->folder ? TRUE : FALSE);
            ExtractIconExA("shell32.dll", iconIndex, NULL, &hicon, 1);
        }

        item->hbitmap = icon_to_bitmap(hicon);
        mii.hbmpItem = item->hbitmap;
        InsertMenuItemW(parent->menuhandle, i, TRUE, &mii);

        list_add_tail(&items, &item->entry);
    }
    else if (item->folder)
    {
        /* there is an existing folder with the same name, combine them */
        MENUINFO mi;

        item->base = (struct menu_item*)mii.dwItemData;
        item->menuhandle = item->base->menuhandle;

        mii.dwItemData = (ULONG_PTR)item;
        SetMenuItemInfoW(parent_menu, i, TRUE, &mii);

        mi.cbSize = sizeof(mi);
        mi.fMask = MIM_MENUDATA|MIM_STYLE;
        mi.dwStyle = MNS_CHECKORBMP;
        mi.dwMenuData = (ULONG_PTR)item;
        SetMenuInfo(item->menuhandle, &mi);

        list_add_tail(&items, &item->entry);
    }
    else {
        /* duplicate shortcut, do nothing */
        free( item->displayname );
        free( item );
        CoTaskMemFree(pidl);
        item = NULL;
    }

    return item;
}

static void add_folder_contents(struct menu_item* parent)
{
    IEnumIDList* enumidl;

    if (IShellFolder_EnumObjects(parent->folder, NULL,
        SHCONTF_FOLDERS|SHCONTF_NONFOLDERS, &enumidl) == S_OK)
    {
        LPITEMIDLIST rel_pidl=NULL;
        while (S_OK == IEnumIDList_Next(enumidl, 1, &rel_pidl, NULL))
        {
            add_shell_item(parent, rel_pidl);
        }

        IEnumIDList_Release(enumidl);
    }
}

static void destroy_menus(void)
{
    if (!root_menu.menuhandle)
        return;

    DestroyMenu(root_menu.menuhandle);
    root_menu.menuhandle = NULL;

    if (root_menu.hbitmap)
    {
        DeleteObject(root_menu.hbitmap);
        root_menu.hbitmap = NULL;
    }    

    while (!list_empty(&items))
    {
        struct menu_item* item;

        item = LIST_ENTRY(list_head(&items), struct menu_item, entry);

        if (item->folder)
            IShellFolder_Release(item->folder);

        if (item->hbitmap)
        {
            DeleteObject(item->hbitmap);
            item->hbitmap = NULL;            
        }

        CoTaskMemFree(item->pidl);
        CoTaskMemFree(item->displayname);

        list_remove(&item->entry);
        free( item );
    }
}

static void fill_menu(struct menu_item* item)
{
    if (!item->menu_filled)
    {
        add_folder_contents(item);

        if (item->base)
        {
            fill_menu(item->base);
        }

        item->menu_filled = TRUE;
    }
}

static void run_dialog(void)
{
    void (WINAPI *pRunFileDlg)(HWND owner, HICON icon, const char *dir,
                               const char *title, const char *desc, DWORD flags);
    HMODULE hShell32;

    hShell32 = LoadLibraryW(L"shell32");
    pRunFileDlg = (void*)GetProcAddress(hShell32, (LPCSTR)61);

    pRunFileDlg(NULL, NULL, NULL, NULL, NULL, 0);

    FreeLibrary(hShell32);
}

static void shut_down(HWND hwnd)
{
    WCHAR prompt[256];
    int ret;

    LoadStringW(NULL, IDS_EXIT_PROMPT, prompt, ARRAY_SIZE(prompt));
    ret = MessageBoxW(hwnd, prompt, L"Wine", MB_YESNO|MB_ICONQUESTION|MB_SYSTEMMODAL);
    if (ret == IDYES)
        ExitWindows(0, 0);
}

LRESULT menu_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg)
    {
    case WM_INITMENUPOPUP:
        {
            HMENU hmenu = (HMENU)wparam;
            struct menu_item* item;
            MENUINFO mi;

            mi.cbSize = sizeof(mi);
            mi.fMask = MIM_MENUDATA;
            GetMenuInfo(hmenu, &mi);
            item = (struct menu_item*)mi.dwMenuData;

            if (item)
                fill_menu(item);
            return 0;
        }
        break;

    case WM_MENUCOMMAND:
        {
            HMENU hmenu = (HMENU)lparam;
            struct menu_item* item;
            MENUITEMINFOW mii;

            mii.cbSize = sizeof(mii);
            mii.fMask = MIIM_DATA|MIIM_ID;
            GetMenuItemInfoW(hmenu, wparam, TRUE, &mii);
            item = (struct menu_item*)mii.dwItemData;

            if (item)
                exec_item(item);
            else if (mii.wID == MENU_ID_RUN)
                run_dialog();
            else if (mii.wID == MENU_ID_EXIT)
                shut_down(hwnd);

            destroy_menus();

            return 0;
        }
    }

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

/* ------------------------------------------------------------------
 * XP-style Start panel (full two-column panel)
 * ------------------------------------------------------------------ */

typedef struct panel_item
{
    RECT rect;
    WCHAR label[128];
    HBITMAP icon;
    int type; /* 0=program 1=allprograms 2=folder 3=command */
    struct menu_item* mi;
    int cmd;  /* MENU_ID_RUN / MENU_ID_EXIT for commands */
} panel_item;

static panel_item* panel_items = NULL;
static int panel_item_count = 0;
static int panel_item_cap = 0;
static HWND panel_hwnd = NULL;
static HWND panel_owner = NULL;
static int panel_width = 390;
static int panel_height = 470;
static int panel_left_w = 195;
static int header_h = 52;
static int footer_h = 40;
static BOOL panel_registered = FALSE;

static int hover_item = -1;
static int hover_footer = 0; /* 0 none, 1 logoff, 2 shutdown */
static int pressed_footer = 0; /* 0 none, 1 logoff, 2 shutdown */
static RECT rc_logoff, rc_shutdown;
static TRACKMOUSEEVENT tme_panel;
static HICON icon_logoff = NULL;
static HICON icon_shutdown = NULL;

static void panel_add_item(const WCHAR* label, HBITMAP icon, int type,
                           struct menu_item* mi, int cmd)
{
    if (panel_item_count == panel_item_cap)
    {
        panel_item_cap = panel_item_cap ? panel_item_cap*2 : 64;
        panel_items = realloc(panel_items, panel_item_cap*sizeof(panel_item));
    }
    ZeroMemory(&panel_items[panel_item_count], sizeof(panel_item));
    lstrcpynW(panel_items[panel_item_count].label, label, 128);
    panel_items[panel_item_count].icon = icon;
    panel_items[panel_item_count].type = type;
    panel_items[panel_item_count].mi = mi;
    panel_items[panel_item_count].cmd = cmd;
    panel_item_count++;
}

static void panel_clear_items(void)
{
    free(panel_items);
    panel_items = NULL;
    panel_item_count = 0;
    panel_item_cap = 0;
    hover_item = -1;
    hover_footer = 0;
    pressed_footer = 0;
}

static HBITMAP panel_icon_from_shell32(int index)
{
    HICON hicon = NULL;
    ExtractIconExA("shell32.dll", index, NULL, &hicon, 1);
    if (!hicon) return NULL;
    return icon_to_bitmap(hicon);
}

static HBITMAP panel_icon_resource(int resId)
{
    HICON hicon = NULL;
    ExtractIconExA("shell32.dll", resId, NULL, &hicon, 1);
    if (!hicon) return NULL;
    return icon_to_bitmap(hicon);
}

static HICON panel_icon_handle(int resId)
{
    HICON hicon = NULL;
    ExtractIconExA("shell32.dll", resId, NULL, &hicon, 1);
    return hicon;
}

static void panel_collect_programs(struct menu_item* parent)
{
    int i, count;
    HMENU m;
    MENUITEMINFOW mii;

    if (!parent || !parent->menuhandle) return;
    m = parent->menuhandle;
    count = GetMenuItemCount(m);
    for (i = 0; i < count; i++)
    {
        struct menu_item* it;
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_DATA | MIIM_STRING;
        mii.dwTypeData = NULL;
        mii.cch = 0;
        GetMenuItemInfoW(m, i, TRUE, &mii);
        if (mii.cch > 0)
        {
            WCHAR* buf = malloc((mii.cch+1)*sizeof(WCHAR));
            mii.dwTypeData = buf;
            mii.cch++;
            GetMenuItemInfoW(m, i, TRUE, &mii);
            mii.fMask = MIIM_DATA;
            GetMenuItemInfoW(m, i, TRUE, &mii);
            it = (struct menu_item*)mii.dwItemData;
            if (it && !it->folder)
            {
                panel_add_item(buf, it->hbitmap, 0, it, 0);
            }
            free(buf);
        }
    }
}

static void panel_paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);

    HTHEME theme = OpenThemeData(hwnd, L"STARTPANEL");

    /* header (user pane) */
    RECT hr = {0, 0, panel_width, header_h};
    if (theme) DrawThemeBackground(theme, hdc, SPP_USERPANE, 0, &hr, NULL);
    else { HBRUSH b=CreateSolidBrush(RGB(0,50,150)); FillRect(hdc,&hr,b); DeleteObject(b); }

    /* user picture */
    RECT picr = {8, 4, 8+48, 4+48};
    if (theme) DrawThemeBackground(theme, hdc, SPP_USERPICTURE, 0, &picr, NULL);

    /* left list */
    RECT lr = {0, header_h, panel_left_w, panel_height - footer_h};
    if (theme) DrawThemeBackground(theme, hdc, SPP_PROGLIST, 0, &lr, NULL);
    else { HBRUSH b=CreateSolidBrush(RGB(240,240,240)); FillRect(hdc,&lr,b); DeleteObject(b); }

    /* right list */
    RECT rr = {panel_left_w, header_h, panel_width, panel_height - footer_h};
    if (theme) DrawThemeBackground(theme, hdc, SPP_PLACESLIST, 0, &rr, NULL);
    else { HBRUSH b=CreateSolidBrush(RGB(230,235,245)); FillRect(hdc,&rr,b); DeleteObject(b); }

    /* vertical separator */
    RECT vr = {panel_left_w - 2, header_h, panel_left_w + 2, panel_height - footer_h};
    if (theme) DrawThemeBackground(theme, hdc, SPP_PLACESLISTSEPARATOR, 0, &vr, NULL);

    /* footer */
    RECT fr = {0, panel_height - footer_h, panel_width, panel_height};
    if (theme) DrawThemeBackground(theme, hdc, SPP_LOGOFF, 0, &fr, NULL);
    else { HBRUSH b=CreateSolidBrush(RGB(40,80,180)); FillRect(hdc,&fr,b); DeleteObject(b); }

    SetBkMode(hdc, TRANSPARENT);

    /* username */
    WCHAR username[256];
    DWORD un = 256;
    GetUserNameW(username, &un);
    COLORREF userColor = RGB(255,255,255);
    if (theme)
    {
        COLORREF c;
        if (SUCCEEDED(GetThemeColor(theme, SPP_USERPANE, 0, TMT_TEXTCOLOR, &c)))
            userColor = c;
    }
    HFONT hfont = CreateFontW(16,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                              DEFAULT_PITCH|FF_SWISS, L"Tahoma");
    HFONT oldFont = SelectObject(hdc, hfont);
    SetTextColor(hdc, userColor);
    RECT htr = {60, 4, panel_width-12, header_h-4};
    DrawTextW(hdc, username, -1, &htr, DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    SelectObject(hdc, oldFont);
    DeleteObject(hfont);

    /* items */
    int i;
    for (i = 0; i < panel_item_count; i++)
    {
        RECT r = panel_items[i].rect;
        if (i == hover_item)
        {
            if (theme) DrawThemeBackground(theme, hdc, SPP_OPENBOX, SPOB_HOT, &r, NULL);
            else { HBRUSH hb = CreateSolidBrush(RGB(180,200,240)); FillRect(hdc, &r, hb); DeleteObject(hb); }
        }
        if (panel_items[i].type == 1 && theme)
        {
            RECT sr = {r.left, r.top - 4, r.right, r.top};
            DrawThemeBackground(theme, hdc, SPP_PROGLISTSEPARATOR, 0, &sr, NULL);
        }
        if (panel_items[i].icon)
        {
            HDC md = CreateCompatibleDC(hdc);
            SelectObject(md, panel_items[i].icon);
            BITMAP bm; GetObjectW(panel_items[i].icon, sizeof(bm), &bm);
            int iw = min(16, bm.bmWidth);
            int ih = min(16, bm.bmHeight);
            BitBlt(hdc, r.left+4, r.top+(22-ih)/2, iw, ih, md, 0,0, SRCCOPY);
            DeleteDC(md);
        }
        if (panel_items[i].type == 1 && theme)
        {
            int arrowState = (i == hover_item) ? SPS_HOT : SPS_NORMAL;
            RECT ar = {r.right - 16, r.top + 4, r.right - 2, r.bottom - 4};
            DrawThemeBackground(theme, hdc, SPP_MOREPROGRAMSARROW, arrowState, &ar, NULL);
        }
        RECT tr = r; tr.left += 26; tr.right -= 20;
        SetTextColor(hdc, RGB(0,0,0));
        HFONT f = CreateFontW(11,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                              DEFAULT_PITCH|FF_SWISS, L"Tahoma");
        HFONT of = SelectObject(hdc, f);
        DrawTextW(hdc, panel_items[i].label, -1, &tr, DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        SelectObject(hdc, of);
        DeleteObject(f);
    }

    /* footer button rects */
    rc_logoff.left = 8; rc_logoff.top = panel_height - footer_h + 6;
    rc_logoff.right = 120; rc_logoff.bottom = panel_height - 6;
    rc_shutdown.right = panel_width - 8; rc_shutdown.top = panel_height - footer_h + 6;
    rc_shutdown.left = panel_width - 120; rc_shutdown.bottom = panel_height - 6;

    int stLogoff = (pressed_footer==1) ? SPLS_PRESSED : ((hover_footer==1) ? SPLS_HOT : SPLS_NORMAL);
    int stShutdown = (pressed_footer==2) ? SPLS_PRESSED : ((hover_footer==2) ? SPLS_HOT : SPLS_NORMAL);

    if (theme)
    {
        DrawThemeBackground(theme, hdc, SPP_LOGOFFBUTTONS, stLogoff, &rc_logoff, NULL);
        DrawThemeBackground(theme, hdc, SPP_LOGOFFBUTTONS, stShutdown, &rc_shutdown, NULL);
    }
    else
    {
        HBRUSH hb;
        hb = CreateSolidBrush((hover_footer==1||pressed_footer==1)?RGB(100,140,220):RGB(60,100,200));
        FillRect(hdc, &rc_logoff, hb); DeleteObject(hb);
        hb = CreateSolidBrush((hover_footer==2||pressed_footer==2)?RGB(100,140,220):RGB(60,100,200));
        FillRect(hdc, &rc_shutdown, hb); DeleteObject(hb);
    }

    /* footer icons */
    if (icon_logoff)
    {
        int iy = rc_logoff.top + (rc_logoff.bottom - rc_logoff.top - 16) / 2;
        DrawIconEx(hdc, rc_logoff.left + 6, iy, icon_logoff, 16, 16, 0, NULL, DI_NORMAL);
    }
    if (icon_shutdown)
    {
        int iy = rc_shutdown.top + (rc_shutdown.bottom - rc_shutdown.top - 16) / 2;
        DrawIconEx(hdc, rc_shutdown.left + 6, iy, icon_shutdown, 16, 16, 0, NULL, DI_NORMAL);
    }

    /* footer text */
    HFONT f2 = CreateFontW(12,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                           DEFAULT_PITCH|FF_SWISS, L"Tahoma");
    HFONT of2 = SelectObject(hdc, f2);
    RECT lr2 = rc_logoff; lr2.left += 28;
    RECT sr2 = rc_shutdown; sr2.left += 28; sr2.right -= 4;
    if (theme)
    {
        DrawThemeText(theme, hdc, SPP_LOGOFFBUTTONS, stLogoff, L"Log Off", -1,
                      DT_LEFT|DT_VCENTER|DT_SINGLELINE, 0, &lr2);
        DrawThemeText(theme, hdc, SPP_LOGOFFBUTTONS, stShutdown, L"Shut Down", -1,
                      DT_LEFT|DT_VCENTER|DT_SINGLELINE, 0, &sr2);
    }
    else
    {
        SetTextColor(hdc, RGB(255,255,255));
        DrawTextW(hdc, L"Log Off", -1, &lr2, DT_LEFT|DT_VCENTER|DT_SINGLELINE);
        DrawTextW(hdc, L"Shut Down", -1, &sr2, DT_LEFT|DT_VCENTER|DT_SINGLELINE);
    }
    SelectObject(hdc, of2);
    DeleteObject(f2);

    if (theme) CloseThemeData(theme);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK panel_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_PAINT:
        panel_paint(hwnd);
        return 0;
    case WM_MOUSEMOVE:
        {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            int new_hover = -1;
            int new_footer = 0;
            int i;
            for (i = 0; i < panel_item_count; i++)
            {
                if (PtInRect(&panel_items[i].rect, pt)) { new_hover = i; break; }
            }
            if (new_hover == -1)
            {
                if (PtInRect(&rc_logoff, pt)) new_footer = 1;
                else if (PtInRect(&rc_shutdown, pt)) new_footer = 2;
            }
            if (new_hover != hover_item || new_footer != hover_footer)
            {
                hover_item = new_hover;
                hover_footer = new_footer;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (!tme_panel.cbSize)
            {
                tme_panel.cbSize = sizeof(tme_panel);
                tme_panel.dwFlags = TME_LEAVE;
                tme_panel.hwndTrack = hwnd;
                TrackMouseEvent(&tme_panel);
            }
            return 0;
        }
    case WM_MOUSELEAVE:
        if (hover_item != -1 || hover_footer != 0 || pressed_footer != 0)
        {
            hover_item = -1;
            hover_footer = 0;
            pressed_footer = 0;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        tme_panel.cbSize = 0;
        return 0;
    case WM_LBUTTONDOWN:
        {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            if (PtInRect(&rc_logoff, pt)) { pressed_footer = 1; InvalidateRect(hwnd, NULL, FALSE); }
            else if (PtInRect(&rc_shutdown, pt)) { pressed_footer = 2; InvalidateRect(hwnd, NULL, FALSE); }
            return 0;
        }
    case WM_LBUTTONUP:
        {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            int i;
            for (i = 0; i < panel_item_count; i++)
            {
                if (PtInRect(&panel_items[i].rect, pt))
                {
                    if (panel_items[i].type == 0 && panel_items[i].mi)
                        exec_item(panel_items[i].mi);
                    else if (panel_items[i].type == 1)
                    {
                        DestroyWindow(hwnd);
                        panel_hwnd = NULL;
                        show_classic_startmenu(panel_owner);
                        return 0;
                    }
                    else if (panel_items[i].type == 3)
                    {
                        if (panel_items[i].cmd == MENU_ID_RUN) run_dialog();
                        else if (panel_items[i].cmd == MENU_ID_EXIT) shut_down(panel_owner);
                    }
                    DestroyWindow(hwnd);
                    panel_hwnd = NULL;
                    return 0;
                }
            }
            if (PtInRect(&rc_logoff, pt))
            {
                DestroyWindow(hwnd);
                panel_hwnd = NULL;
                ExitWindowsEx(EWX_LOGOFF, 0);
                return 0;
            }
            if (PtInRect(&rc_shutdown, pt))
            {
                DestroyWindow(hwnd);
                panel_hwnd = NULL;
                shut_down(panel_owner);
                return 0;
            }
            DestroyWindow(hwnd);
            panel_hwnd = NULL;
            return 0;
        }
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE)
        {
            DestroyWindow(hwnd);
            panel_hwnd = NULL;
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE)
        {
            DestroyWindow(hwnd);
            panel_hwnd = NULL;
        }
        return 0;
    case WM_DESTROY:
        panel_clear_items();
        panel_hwnd = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void panel_register_class(void)
{
    if (panel_registered) return;
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = panel_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"WineStartPanel";
    wc.hbrBackground = (HBRUSH)(COLOR_MENU+1);
    RegisterClassExW(&wc);
    panel_registered = TRUE;
}

static void show_classic_startmenu(HWND hwnd)
{
    LPITEMIDLIST pidl;
    MENUINFO mi;
    MENUITEMINFOW mii;
    RECT rc={0,0,0,0};
    TPMPARAMS tpm;
    HICON hicon = NULL;
    WCHAR label[64];

    destroy_menus();

    root_menu.menuhandle = public_startmenu.menuhandle = user_startmenu.menuhandle = CreatePopupMenu();
    if (!root_menu.menuhandle) return;

    user_startmenu.parent = public_startmenu.parent = &root_menu;
    user_startmenu.base = &public_startmenu;
    user_startmenu.menu_filled = public_startmenu.menu_filled = FALSE;

    if (!user_startmenu.pidl) SHGetSpecialFolderLocation(NULL, CSIDL_STARTMENU, &user_startmenu.pidl);
    if (!user_startmenu.folder) pidl_to_shellfolder(user_startmenu.pidl, NULL, &user_startmenu.folder);
    if (!public_startmenu.pidl) SHGetSpecialFolderLocation(NULL, CSIDL_COMMON_STARTMENU, &public_startmenu.pidl);
    if (!public_startmenu.folder) pidl_to_shellfolder(public_startmenu.pidl, NULL, &public_startmenu.folder);

    if ((user_startmenu.folder && !shell_folder_is_empty(user_startmenu.folder)) ||
        (public_startmenu.folder && !shell_folder_is_empty(public_startmenu.folder)))
    {
        fill_menu(&user_startmenu);
        AppendMenuW(root_menu.menuhandle, MF_SEPARATOR, 0, NULL);
    }

    if (SUCCEEDED(SHGetSpecialFolderLocation(NULL, CSIDL_CONTROLS, &pidl)))
        add_shell_item(&root_menu, pidl);

    LoadStringW(NULL, IDS_RUN, label, ARRAY_SIZE(label));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_STRING|MIIM_ID|MIIM_BITMAP;
    mii.dwTypeData = label;
    mii.wID = MENU_ID_RUN;
    ExtractIconExA("shell32.dll", -515, NULL, &hicon, 1);
    root_menu.hbitmap = icon_to_bitmap(hicon);
    mii.hbmpItem = root_menu.hbitmap;
    InsertMenuItemW(root_menu.menuhandle, -1, TRUE, &mii);

    mii.fMask = MIIM_FTYPE;
    mii.fType = MFT_SEPARATOR;
    InsertMenuItemW(root_menu.menuhandle, -1, TRUE, &mii);

    LoadStringW(NULL, IDS_EXIT_LABEL, label, ARRAY_SIZE(label));
    mii.fMask = MIIM_STRING|MIIM_ID|MIIM_BITMAP;
    mii.dwTypeData = label;
    mii.wID = MENU_ID_EXIT;
    ExtractIconExA("shell32.dll", -28, NULL, &hicon, 1);
    root_menu.hbitmap = icon_to_bitmap(hicon);
    mii.hbmpItem = root_menu.hbitmap;
    InsertMenuItemW(root_menu.menuhandle, -1, TRUE, &mii);

    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_STYLE;
    mi.dwStyle = MNS_NOTIFYBYPOS|MNS_CHECKORBMP;
    SetMenuInfo(root_menu.menuhandle, &mi);

    GetWindowRect(hwnd, &rc);
    tpm.cbSize = sizeof(tpm);
    tpm.rcExclude = rc;
    TrackPopupMenuEx(root_menu.menuhandle,
        TPM_LEFTALIGN|TPM_BOTTOMALIGN|TPM_VERTICAL,
        rc.left, rc.top, hwnd, &tpm);
}

void do_startmenu(HWND hwnd)
{
    RECT rc;
    if (panel_hwnd && IsWindow(panel_hwnd))
    {
        DestroyWindow(panel_hwnd);
        panel_hwnd = NULL;
        panel_clear_items();
        return;
    }
    panel_owner = hwnd;
    panel_clear_items();

    if (!icon_logoff) icon_logoff = panel_icon_handle(-45);
    if (!icon_shutdown) icon_shutdown = panel_icon_handle(-28);

    destroy_menus();

    root_menu.menuhandle = public_startmenu.menuhandle = user_startmenu.menuhandle = CreatePopupMenu();
    if (root_menu.menuhandle)
    {
        user_startmenu.parent = public_startmenu.parent = &root_menu;
        user_startmenu.base = &public_startmenu;
        user_startmenu.menu_filled = public_startmenu.menu_filled = FALSE;
        if (!user_startmenu.pidl) SHGetSpecialFolderLocation(NULL, CSIDL_STARTMENU, &user_startmenu.pidl);
        if (!user_startmenu.folder) pidl_to_shellfolder(user_startmenu.pidl, NULL, &user_startmenu.folder);
        if (!public_startmenu.pidl) SHGetSpecialFolderLocation(NULL, CSIDL_COMMON_STARTMENU, &public_startmenu.pidl);
        if (!public_startmenu.folder) pidl_to_shellfolder(public_startmenu.pidl, NULL, &public_startmenu.folder);
        if ((user_startmenu.folder && !shell_folder_is_empty(user_startmenu.folder)) ||
            (public_startmenu.folder && !shell_folder_is_empty(public_startmenu.folder)))
        {
            fill_menu(&user_startmenu);
            AppendMenuW(root_menu.menuhandle, MF_SEPARATOR, 0, NULL);
        }
        panel_collect_programs(&user_startmenu);
        panel_collect_programs(&public_startmenu);
    }

    panel_add_item(L"All Programs", panel_icon_from_shell32(513), 1, NULL, 0);

    struct { const WCHAR* label; int icon; int type; int cmd; } sysfolders[] = {
        { L"My Documents", 5, 2, 0 },
        { L"My Pictures", 5, 2, 0 },
        { L"My Computer", 15, 2, 0 },
        { L"Control Panel", 36, 2, 0 },
        { L"Help and Support", 23, 2, 0 },
        { L"Search", 22, 2, 0 },
        { L"Run...", 0, 3, MENU_ID_RUN },
    };
    int ns = sizeof(sysfolders)/sizeof(sysfolders[0]);
    int i;
    for (i = 0; i < ns; i++)
    {
        HBITMAP ic = panel_icon_from_shell32(sysfolders[i].icon);
        panel_add_item(sysfolders[i].label, ic, sysfolders[i].type, NULL, sysfolders[i].cmd);
    }

    int split = 0;
    for (i = 0; i < panel_item_count; i++)
    {
        if (panel_items[i].type == 1) { split = i; break; }
    }
    int left_n = split + 1;

    /* programs stack from the top of the left column */
    int y = header_h + 4;
    for (i = 0; i < split; i++)
    {
        panel_items[i].rect.left = 4;
        panel_items[i].rect.right = panel_left_w - 4;
        panel_items[i].rect.top = y;
        panel_items[i].rect.bottom = y + 22;
        y += 22;
    }
    /* "All Programs" pinned to the bottom of the left column (XP style) */
    if (split >= 0 && split < panel_item_count)
    {
        panel_items[split].rect.left = 4;
        panel_items[split].rect.right = panel_left_w - 4;
        panel_items[split].rect.top = panel_height - footer_h - 26;
        panel_items[split].rect.bottom = panel_height - footer_h - 4;
    }
    /* right column shortcuts stack from the top */
    y = header_h + 4;
    for (i = left_n; i < panel_item_count; i++)
    {
        panel_items[i].rect.left = panel_left_w + 4;
        panel_items[i].rect.right = panel_width - 4;
        panel_items[i].rect.top = y;
        panel_items[i].rect.bottom = y + 22;
        y += 22;
    }

    panel_register_class();
    GetWindowRect(hwnd, &rc);
    int x = rc.left;
    int yy = rc.top - panel_height;
    if (yy < 0) yy = 0;
    panel_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"WineStartPanel",
                                 L"Start", WS_POPUP,
                                 x, yy, panel_width, panel_height,
                                 hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (panel_hwnd)
    {
        ShowWindow(panel_hwnd, SW_SHOW);
        UpdateWindow(panel_hwnd);
    }
}
