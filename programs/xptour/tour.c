/*
 * Windows XP Tour
 *
 * A small slide show in the style of the Windows XP Tour.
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

#include <windows.h>
#include <string.h>

#include "resource.h"

#define ID_BACK    1000
#define ID_NEXT    1001

#define PANEL_W    190
#define MARGIN     22

struct slide
{
    const WCHAR *name;
    const WCHAR *title;
    const WCHAR *body;
};

static const struct slide slides[] =
{
    {
        L"Welcome",
        L"Welcome to Windows XP",
        L"This short tour shows you the main parts of Windows XP and how to find your way around.",
    },
    {
        L"The Start menu",
        L"Start here",
        L"The Start menu is the place to begin a task. Press Start to open it.\n\n"
        L"It has two columns. The left column has the programs you use most. The right column has "
        L"common places, such as My Documents and Control Panel.\n\n"
        L"The bottom line has Log Off and Shut Down.",
    },
    {
        L"Windows Explorer",
        L"Find your files",
        L"Windows Explorer shows the files and folders on your computer.\n\n"
        L"The folders are on the left. The files are on the right. Use the toolbar to copy, move "
        L"and delete files.\n\n"
        L"Use Back and Forward to move between folders.",
    },
    {
        L"Programs",
        L"Open a program",
        L"Open a program from the All Programs list on the Start menu.\n\n"
        L"Calculator, Notepad, Paint and WordPad are in Programs. The Character Map is there too.\n\n"
        L"You can keep more than one window open. Use the taskbar at the bottom of the screen to "
        L"move between the windows.",
    },
    {
        L"Help",
        L"Help and Support",
        L"Press Start, then Help and Support, to open the help centre.\n\n"
        L"Type a word to search for a topic, or choose a topic from the list.\n\n"
        L"Help and Support also has tools that fix common problems.",
    },
    {
        L"Finish",
        L"That is the tour",
        L"That is the end of the tour.\n\n"
        L"Press Finish to close the tour. You can open it again from the Start menu at any time.",
    },
};

#define SLIDE_COUNT (int)(sizeof(slides) / sizeof(slides[0]))

static HWND hwnd_main;
static HWND hwnd_back;
static HWND hwnd_next;
static HFONT font_head;
static HFONT font_title;
static HFONT font_body;
static int current;

static const WCHAR class_name[] = L"WineXPTourWindow";

static void fill_band( HDC hdc, const RECT *rect, COLORREF top, COLORREF bottom )
{
    int height = rect->bottom - rect->top;
    int y, step, band, count;
    int r0, g0, b0, r1, g1, b1;
    HBRUSH brush;
    RECT line;

    if (height <= 0) return;

    r0 = GetRValue( top );    g0 = GetGValue( top );    b0 = GetBValue( top );
    r1 = GetRValue( bottom ); g1 = GetGValue( bottom ); b1 = GetBValue( bottom );

    step = 4;
    count = (height + step - 1) / step;

    for (band = 0; band < count; band++)
    {
        int r = r0 + (r1 - r0) * band / count;
        int g = g0 + (g1 - g0) * band / count;
        int b = b0 + (b1 - b0) * band / count;

        y = rect->top + band * step;
        line.left = rect->left;
        line.right = rect->right;
        line.top = y;
        line.bottom = y + step;
        if (line.bottom > rect->bottom) line.bottom = rect->bottom;

        brush = CreateSolidBrush( RGB( r, g, b ) );
        FillRect( hdc, &line, brush );
        DeleteObject( brush );
    }
}

static void draw_text( HDC hdc, HFONT font, COLORREF color, const WCHAR *text,
                       int x, int y, int width, int height, UINT flags )
{
    HGDIOBJ old = SelectObject( hdc, font );
    RECT rect;

    rect.left = x;
    rect.top = y;
    rect.right = x + width;
    rect.bottom = y + height;

    SetBkMode( hdc, TRANSPARENT );
    SetTextColor( hdc, color );
    DrawTextW( hdc, text, -1, &rect, flags );

    SelectObject( hdc, old );
}

static int list_top(void)
{
    return 84;
}

static int list_step(void)
{
    return 26;
}

static void paint( HWND hwnd )
{
    PAINTSTRUCT ps;
    HDC hdc;
    RECT client, panel, content, item, line;
    HBRUSH brush;
    int i, top, step;

    hdc = BeginPaint( hwnd, &ps );
    GetClientRect( hwnd, &client );

    /* left panel */
    panel = client;
    panel.right = PANEL_W;
    fill_band( hdc, &panel, RGB( 0x00, 0x33, 0x99 ), RGB( 0x3a, 0x6e, 0xa5 ) );

    draw_text( hdc, font_head, RGB( 0xff, 0xff, 0xff ), L"Windows",
               MARGIN - 8, 14, PANEL_W - 20, 40, DT_LEFT | DT_SINGLELINE );
    draw_text( hdc, font_head, RGB( 0xff, 0xff, 0xff ), L"XP",
               MARGIN - 8, 42, PANEL_W - 20, 40, DT_LEFT | DT_SINGLELINE );

    line.left = MARGIN - 8;
    line.right = PANEL_W - MARGIN + 8;
    line.top = 76;
    line.bottom = 77;
    brush = CreateSolidBrush( RGB( 0xa8, 0xc4, 0xe8 ) );
    FillRect( hdc, &line, brush );
    DeleteObject( brush );

    top = list_top();
    step = list_step();

    for (i = 0; i < SLIDE_COUNT; i++)
    {
        item.left = 8;
        item.right = PANEL_W - 8;
        item.top = top + i * step;
        item.bottom = item.top + step - 2;

        if (i == current)
        {
            brush = CreateSolidBrush( RGB( 0x4a, 0x7e, 0xb5 ) );
            FillRect( hdc, &item, brush );
            DeleteObject( brush );
        }

        draw_text( hdc, font_body, RGB( 0xff, 0xff, 0xff ), slides[i].name,
                   MARGIN - 8, item.top + 4, PANEL_W - 34, step,
                   DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS );
    }

    /* content area */
    content = client;
    content.left = PANEL_W;
    brush = CreateSolidBrush( RGB( 0xff, 0xff, 0xff ) );
    FillRect( hdc, &content, brush );
    DeleteObject( brush );

    draw_text( hdc, font_title, RGB( 0x0a, 0x24, 0x6a ), slides[current].title,
               PANEL_W + MARGIN, 24, client.right - PANEL_W - 2 * MARGIN, 40,
               DT_LEFT | DT_SINGLELINE );

    line.left = PANEL_W + MARGIN;
    line.right = client.right - MARGIN;
    line.top = 66;
    line.bottom = 67;
    brush = CreateSolidBrush( RGB( 0xc0, 0xc0, 0xc0 ) );
    FillRect( hdc, &line, brush );
    DeleteObject( brush );

    draw_text( hdc, font_body, RGB( 0x20, 0x20, 0x20 ), slides[current].body,
               PANEL_W + MARGIN, 82, client.right - PANEL_W - 2 * MARGIN,
               client.bottom - 160, DT_LEFT | DT_WORDBREAK );

    EndPaint( hwnd, &ps );
}

static void update_buttons( HWND hwnd )
{
    EnableWindow( hwnd_back, current > 0 );
    SetWindowTextW( hwnd_next, current == SLIDE_COUNT - 1 ? L"Finish" : L"Next >" );
    InvalidateRect( hwnd, NULL, TRUE );
}

static void show_slide( HWND hwnd, int index )
{
    if (index < 0) index = 0;
    if (index >= SLIDE_COUNT) index = SLIDE_COUNT - 1;

    current = index;
    update_buttons( hwnd );
}

static void create_buttons( HWND hwnd )
{
    hwnd_back = CreateWindowW( L"Button", L"< Back", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                               0, 0, 0, 0, hwnd, (HMENU)ID_BACK, NULL, NULL );
    hwnd_next = CreateWindowW( L"Button", L"Next >", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                               0, 0, 0, 0, hwnd, (HMENU)ID_NEXT, NULL, NULL );

    SendMessageW( hwnd_back, WM_SETFONT, (WPARAM)GetStockObject( DEFAULT_GUI_FONT ), FALSE );
    SendMessageW( hwnd_next, WM_SETFONT, (WPARAM)GetStockObject( DEFAULT_GUI_FONT ), FALSE );
}

static void layout_buttons( HWND hwnd )
{
    RECT client;

    GetClientRect( hwnd, &client );

    MoveWindow( hwnd_next, client.right - MARGIN - 88, client.bottom - 40, 88, 26, TRUE );
    MoveWindow( hwnd_back, client.right - MARGIN - 88 - 8 - 88, client.bottom - 40, 88, 26, TRUE );
}

static void create_fonts(void)
{
    font_head = CreateFontW( -30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, L"Trebuchet MS" );
    font_title = CreateFontW( -22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                              DEFAULT_PITCH | FF_SWISS, L"Trebuchet MS" );
    font_body = CreateFontW( -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, L"Tahoma" );
}

static void delete_fonts(void)
{
    if (font_head) DeleteObject( font_head );
    if (font_title) DeleteObject( font_title );
    if (font_body) DeleteObject( font_body );
    font_head = font_title = font_body = NULL;
}

static LRESULT CALLBACK tour_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    int i, top, step;

    switch (msg)
    {
    case WM_CREATE:
        create_fonts();
        create_buttons( hwnd );
        layout_buttons( hwnd );
        update_buttons( hwnd );
        return 0;

    case WM_SIZE:
        layout_buttons( hwnd );
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        paint( hwnd );
        return 0;

    case WM_LBUTTONDOWN:
    {
        int x = (SHORT)LOWORD( lparam );
        int y = (SHORT)HIWORD( lparam );

        if (x < PANEL_W)
        {
            top = list_top();
            step = list_step();
            i = (y - top) / step;
            if (y >= top && i >= 0 && i < SLIDE_COUNT) show_slide( hwnd, i );
        }
        return 0;
    }

    case WM_COMMAND:
        switch (LOWORD( wparam ))
        {
        case ID_BACK:
            show_slide( hwnd, current - 1 );
            return 0;
        case ID_NEXT:
            if (current == SLIDE_COUNT - 1) DestroyWindow( hwnd );
            else show_slide( hwnd, current + 1 );
            return 0;
        }
        return 0;

    case WM_CLOSE:
        DestroyWindow( hwnd );
        return 0;

    case WM_DESTROY:
        delete_fonts();
        PostQuitMessage( 0 );
        return 0;
    }

    return DefWindowProcW( hwnd, msg, wparam, lparam );
}

int WINAPI WinMain( HINSTANCE instance, HINSTANCE prev, LPSTR cmdline, int show )
{
    WNDCLASSEXW wc;
    MSG msg;
    int width, height;
    RECT rect;

    memset( &wc, 0, sizeof(wc) );
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = tour_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW( NULL, IDC_ARROW );
    wc.hbrBackground = NULL;
    wc.hIcon = LoadIconW( NULL, IDI_APPLICATION );
    wc.lpszClassName = class_name;

    if (!RegisterClassExW( &wc )) return 1;

    rect.left = 0;
    rect.top = 0;
    rect.right = 640;
    rect.bottom = 456;
    AdjustWindowRect( &rect, WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE );

    width = rect.right - rect.left;
    height = rect.bottom - rect.top;

    hwnd_main = CreateWindowExW( WS_EX_APPWINDOW, class_name, L"Windows XP Tour",
                                 WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                                 CW_USEDEFAULT, CW_USEDEFAULT, width, height,
                                 NULL, NULL, instance, NULL );
    if (!hwnd_main) return 1;

    show_slide( hwnd_main, 0 );
    ShowWindow( hwnd_main, show );
    UpdateWindow( hwnd_main );

    while (GetMessageW( &msg, NULL, 0, 0 ))
    {
        TranslateMessage( &msg );
        DispatchMessageW( &msg );
    }

    return 0;
}
