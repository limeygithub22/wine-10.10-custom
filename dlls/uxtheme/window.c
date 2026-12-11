/*
 * Window theming support
 *
 * Copyright 2022 Zhiyi Zhang for CodeWeavers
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

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "uxthemedll.h"
#include "vssym32.h"

static void uxtheme_draw_menu_button(HTHEME theme, HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type,
                                     RECT rect, BOOL down, BOOL grayed)
{
    int part, state;

    switch (type)
    {
    case MENU_CLOSE_BUTTON:
        part = WP_MDICLOSEBUTTON;
        break;
    case MENU_MIN_BUTTON:
        part = WP_MDIMINBUTTON;
        break;
    case MENU_RESTORE_BUTTON:
        part = WP_MDIRESTOREBUTTON;
        break;
    case MENU_HELP_BUTTON:
        part = WP_MDIHELPBUTTON;
        break;
    /* There is no WP_MDIMAXBUTTON */
    default:
        user_api.pNonClientButtonDraw(hwnd, hdc, type, rect, down, grayed);
        return;
    }

    if (grayed)
        state = MINBS_DISABLED;
    else if (down)
        state = MINBS_PUSHED;
    else
        state = MINBS_NORMAL;

    if (IsThemeBackgroundPartiallyTransparent(theme, part, state))
        DrawThemeParentBackground(hwnd, hdc, &rect);
    DrawThemeBackground(theme, hdc, part, state, &rect, NULL);
}

static void uxtheme_draw_caption_button(HTHEME theme, HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type,
                                       RECT rect, BOOL down, BOOL grayed)
{
    int part, state;

    switch (type)
    {
    case CAPTION_CLOSE_BUTTON:   part = WP_CLOSEBUTTON;   break;
    case CAPTION_MIN_BUTTON:     part = WP_MINBUTTON;     break;
    case CAPTION_MAX_BUTTON:     part = WP_MAXBUTTON;     break;
    case CAPTION_RESTORE_BUTTON: part = WP_RESTOREBUTTON; break;
    case CAPTION_HELP_BUTTON:    part = WP_HELPBUTTON;    break;
    default: return;
    }

    if (grayed) state = CBS_DISABLED;
    else if (down) state = CBS_PUSHED;
    else state = CBS_NORMAL;

    if (IsThemeBackgroundPartiallyTransparent(theme, part, state))
        DrawThemeParentBackground(hwnd, hdc, &rect);
    DrawThemeBackground(theme, hdc, part, state, &rect, NULL);
}

void WINAPI UXTHEME_NonClientButtonDraw(HWND hwnd, HDC hdc, enum NONCLIENT_BUTTON_TYPE type,
                                        RECT rect, BOOL down, BOOL grayed)
{
    HTHEME theme;

    theme = OpenThemeDataForDpi(NULL, L"Window", GetDpiForWindow(hwnd));
    if (!theme)
    {
        user_api.pNonClientButtonDraw(hwnd, hdc, type, rect, down, grayed);
        return;
    }

    switch (type)
    {
    case MENU_CLOSE_BUTTON:
    case MENU_MIN_BUTTON:
    case MENU_MAX_BUTTON:
    case MENU_RESTORE_BUTTON:
    case MENU_HELP_BUTTON:
        uxtheme_draw_menu_button(theme, hwnd, hdc, type, rect, down, grayed);
        break;
    case CAPTION_CLOSE_BUTTON:
    case CAPTION_MIN_BUTTON:
    case CAPTION_MAX_BUTTON:
    case CAPTION_RESTORE_BUTTON:
    case CAPTION_HELP_BUTTON:
        uxtheme_draw_caption_button(theme, hwnd, hdc, type, rect, down, grayed);
        break;
    }

    CloseThemeData(theme);
}

/* Draw the caption bar with the active visual style. Returns TRUE if the theme drew it. */
BOOL WINAPI UXTHEME_NonClientCaptionDraw( HWND hwnd, HDC hdc, RECT rect, BOOL active )
{
    static const WCHAR class_window[] = {'W','i','n','d','o','w',0};
    DWORD ex_style;
    HTHEME theme;
    HRESULT hr;
    int part, state;

    if (!IsThemeActive()) return FALSE;

    theme = OpenThemeDataForDpi( NULL, class_window, GetDpiForWindow( hwnd ));
    if (!theme) return FALSE;

    ex_style = GetWindowLongW( hwnd, GWL_EXSTYLE );
    part = (ex_style & WS_EX_TOOLWINDOW) ? WP_SMALLCAPTION : WP_CAPTION;
    state = active ? FS_ACTIVE : FS_INACTIVE;

    /* The style images are transparent, so paint the caption color first. */
    FillRect( hdc, &rect, GetSysColorBrush( active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION ));
    hr = DrawThemeBackground( theme, hdc, part, state, &rect, NULL );
    CloseThemeData( theme );
    return !hr;
}
