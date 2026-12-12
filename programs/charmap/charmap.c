/*
 * Character Map
 *
 * Shows the characters of a font and lets you copy them to the clipboard.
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
#include <commdlg.h>
#include <string.h>

#include "resource.h"

#define COLS       32
#define ROWS       7
#define CHAR_COUNT (COLS * ROWS)
#define FIRST_CHAR 0x20

static HWND hwnd_dialog;
static HWND hwnd_grid;
static HWND hwnd_font;
static HWND hwnd_copybox;
static HWND hwnd_status;
static WNDPROC grid_oldproc;
static HFONT grid_font;
static WCHAR face_name[LF_FACESIZE] = L"Tahoma";
static int sel_index;

static void set_face_name( const WCHAR *name )
{
    int i;

    for (i = 0; i + 1 < LF_FACESIZE && name[i]; i++) face_name[i] = name[i];
    face_name[i] = 0;
}

static void create_grid_font(void)
{
    LOGFONTW lf;

    memset( &lf, 0, sizeof(lf) );
    lf.lfHeight = -16;
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfQuality = DEFAULT_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    set_face_name( face_name );
    lstrcpynW( lf.lfFaceName, face_name, LF_FACESIZE );

    if (grid_font) DeleteObject( grid_font );
    grid_font = CreateFontIndirectW( &lf );
}

static void update_status(int index)
{
    WCHAR buffer[64];

    if (index < 0)
    {
        SetWindowTextW( hwnd_status, L"" );
        return;
    }

    wsprintfW( buffer, L"U+%04X", FIRST_CHAR + index );
    SetWindowTextW( hwnd_status, buffer );
}

static void append_character(int index)
{
    WCHAR text[MAX_PATH];
    WCHAR ch[2];
    int len;

    if (index < 0 || index >= CHAR_COUNT) return;

    ch[0] = (WCHAR)(FIRST_CHAR + index);
    ch[1] = 0;

    len = GetWindowTextW( hwnd_copybox, text, MAX_PATH );
    if (len < 0) len = 0;
    if (len + 2 >= MAX_PATH) return;

    text[len] = ch[0];
    text[len + 1] = 0;
    SetWindowTextW( hwnd_copybox, text );
}

static void paint_grid( HWND hwnd )
{
    PAINTSTRUCT ps;
    HDC hdc;
    RECT client, cell, rc;
    HBRUSH brush;
    HPEN pen, oldpen;
    HGDIOBJ oldfont;
    int cw, ch, ox, i, row, col;
    WCHAR text[2];

    hdc = BeginPaint( hwnd, &ps );
    GetClientRect( hwnd, &client );

    brush = CreateSolidBrush( RGB( 0xff, 0xff, 0xff ) );
    FillRect( hdc, &client, brush );
    DeleteObject( brush );

    cw = client.right / COLS;
    ch = client.bottom / ROWS;
    if (cw < 4) cw = 4;
    if (ch < 4) ch = 4;
    ox = (client.right - cw * COLS) / 2;

    pen = CreatePen( PS_SOLID, 1, RGB( 0xd0, 0xd0, 0xd0 ) );
    oldpen = SelectObject( hdc, pen );

    for (col = 0; col <= COLS; col++)
    {
        int x = ox + col * cw;

        MoveToEx( hdc, x, 0, NULL );
        LineTo( hdc, x, ch * ROWS );
    }
    for (row = 0; row <= ROWS; row++)
    {
        int y = row * ch;

        MoveToEx( hdc, ox, y, NULL );
        LineTo( hdc, ox + cw * COLS, y );
    }

    SelectObject( hdc, oldpen );
    DeleteObject( pen );

    SetBkMode( hdc, TRANSPARENT );
    oldfont = SelectObject( hdc, grid_font ? grid_font : GetStockObject( DEFAULT_GUI_FONT ) );

    for (i = 0; i < CHAR_COUNT; i++)
    {
        col = i % COLS;
        row = i / COLS;

        cell.left = ox + col * cw;
        cell.top = row * ch;
        cell.right = cell.left + cw;
        cell.bottom = cell.top + ch;

        if (i == sel_index)
        {
            brush = CreateSolidBrush( RGB( 0x33, 0x66, 0xcc ) );
            FillRect( hdc, &cell, brush );
            DeleteObject( brush );
            SetTextColor( hdc, RGB( 0xff, 0xff, 0xff ) );
        }
        else
        {
            SetTextColor( hdc, RGB( 0x00, 0x00, 0x00 ) );
        }

        if (i == sel_index)
        {
            rc = cell;
            DrawFocusRect( hdc, &rc );
        }

        text[0] = (WCHAR)(FIRST_CHAR + i);
        text[1] = 0;

        rc = cell;
        DrawTextW( hdc, text, 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP );
    }

    SelectObject( hdc, oldfont );
    EndPaint( hwnd, &ps );
}

static LRESULT CALLBACK grid_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_PAINT:
        paint_grid( hwnd );
        return 0;

    case WM_LBUTTONDOWN:
    {
        RECT client;
        int cw, ch, ox, index, col, row, x, y;

        GetClientRect( hwnd, &client );
        cw = client.right / COLS;
        ch = client.bottom / ROWS;
        if (cw < 4 || ch < 4) return 0;
        ox = (client.right - cw * COLS) / 2;

        x = (SHORT)LOWORD( lparam ) - ox;
        y = (SHORT)HIWORD( lparam );

        if (x < 0 || y < 0 || x >= cw * COLS || y >= ch * ROWS) return 0;

        col = x / cw;
        row = y / ch;
        index = row * COLS + col;
        if (index < 0 || index >= CHAR_COUNT) return 0;

        sel_index = index;
        append_character( index );
        update_status( index );
        SetFocus( hwnd );
        InvalidateRect( hwnd, NULL, TRUE );
        return 0;
    }

    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect( hwnd, NULL, TRUE );
        return 0;
    }

    return CallWindowProcW( grid_oldproc, hwnd, msg, wparam, lparam );
}

static int CALLBACK enum_font_proc( const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lparam )
{
    HWND combo = (HWND)lparam;

    if (lf->lfFaceName[0] == L'@') return 1;
    if (SendMessageW( combo, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)lf->lfFaceName ) != CB_ERR)
        return 1;

    SendMessageW( combo, CB_ADDSTRING, 0, (LPARAM)lf->lfFaceName );
    return 1;
}

static void fill_font_list(void)
{
    HDC hdc;

    SendMessageW( hwnd_font, CB_RESETCONTENT, 0, 0 );

    hdc = GetDC( NULL );
    if (hdc)
    {
        EnumFontFamiliesW( hdc, NULL, enum_font_proc, (LPARAM)hwnd_font );
        ReleaseDC( NULL, hdc );
    }

    if (SendMessageW( hwnd_font, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)face_name ) == CB_ERR)
        SendMessageW( hwnd_font, CB_SETCURSEL, 0, 0 );
}

static void update_from_combo(void)
{
    WCHAR name[LF_FACESIZE];
    int index;

    index = (int)SendMessageW( hwnd_font, CB_GETCURSEL, 0, 0 );
    if (index == CB_ERR) return;

    if (SendMessageW( hwnd_font, CB_GETLBTEXT, index, (LPARAM)name ) == CB_ERR) return;

    set_face_name( name );
    create_grid_font();
    InvalidateRect( hwnd_grid, NULL, TRUE );
}

static void choose_font( HWND hwnd )
{
    CHOOSEFONTW cf;
    LOGFONTW lf;
    int index;

    memset( &lf, 0, sizeof(lf) );
    lf.lfHeight = 16;
    lf.lfCharSet = DEFAULT_CHARSET;
    set_face_name( face_name );
    lstrcpynW( lf.lfFaceName, face_name, LF_FACESIZE );

    memset( &cf, 0, sizeof(cf) );
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner = hwnd;
    cf.lpLogFont = &lf;
    cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;

    if (!ChooseFontW( &cf )) return;

    set_face_name( lf.lfFaceName );
    create_grid_font();
    InvalidateRect( hwnd_grid, NULL, TRUE );

    index = (int)SendMessageW( hwnd_font, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)face_name );
    if (index != CB_ERR) SendMessageW( hwnd_font, CB_SETCURSEL, index, 0 );
}

static void copy_characters(void)
{
    HGLOBAL mem;
    WCHAR *text;
    WCHAR *dst;
    int len;

    len = GetWindowTextLengthW( hwnd_copybox );
    if (len <= 0) return;

    len++;
    text = HeapAlloc( GetProcessHeap(), 0, len * sizeof(WCHAR) );
    if (!text) return;

    GetWindowTextW( hwnd_copybox, text, len );

    if (!OpenClipboard( hwnd_dialog ))
    {
        HeapFree( GetProcessHeap(), 0, text );
        return;
    }

    mem = GlobalAlloc( GMEM_MOVEABLE, len * sizeof(WCHAR) );
    if (mem)
    {
        dst = GlobalLock( mem );
        if (dst)
        {
            int i;

            for (i = 0; i < len; i++) dst[i] = text[i];
            GlobalUnlock( mem );
            EmptyClipboard();
            SetClipboardData( CF_UNICODETEXT, mem );
        }
        else
        {
            GlobalFree( mem );
        }
    }

    CloseClipboard();
    HeapFree( GetProcessHeap(), 0, text );
}

static INT_PTR CALLBACK charmap_dlgproc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    switch (msg)
    {
    case WM_INITDIALOG:
        hwnd_dialog = hwnd;
        hwnd_grid = GetDlgItem( hwnd, IDC_GRID );
        hwnd_font = GetDlgItem( hwnd, IDC_FONT );
        hwnd_copybox = GetDlgItem( hwnd, IDC_COPYBOX );
        hwnd_status = GetDlgItem( hwnd, IDC_STATUS );

        sel_index = -1;
        create_grid_font();
        fill_font_list();

        if (hwnd_grid)
            grid_oldproc = (WNDPROC)SetWindowLongPtrW( hwnd_grid, GWLP_WNDPROC, (LONG_PTR)grid_proc );

        update_from_combo();
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD( wparam ))
        {
        case IDC_FONT:
            if (HIWORD( wparam ) == CBN_SELCHANGE) update_from_combo();
            return TRUE;

        case IDC_CHANGEFONT:
            choose_font( hwnd );
            return TRUE;

        case IDC_SELECT:
            SendMessageW( hwnd_copybox, EM_SETSEL, 0, (LPARAM)-1 );
            SetFocus( hwnd_copybox );
            return TRUE;

        case IDC_COPY:
            copy_characters();
            return TRUE;

        case IDC_CLEAR:
            SetWindowTextW( hwnd_copybox, L"" );
            return TRUE;

        case IDCANCEL:
            DestroyWindow( hwnd );
            return TRUE;
        }
        return FALSE;

    case WM_CLOSE:
        DestroyWindow( hwnd );
        return TRUE;

    case WM_DESTROY:
        if (grid_font) DeleteObject( grid_font );
        grid_font = NULL;
        PostQuitMessage( 0 );
        return TRUE;
    }

    return FALSE;
}

int WINAPI WinMain( HINSTANCE instance, HINSTANCE prev, LPSTR cmdline, int show )
{
    MSG msg;
    HWND hwnd;

    hwnd = CreateDialogW( instance, MAKEINTRESOURCEW(IDD_CHARMAP), NULL, charmap_dlgproc );
    if (!hwnd) return 1;

    ShowWindow( hwnd, show );

    while (GetMessageW( &msg, NULL, 0, 0 ))
    {
        if (!IsDialogMessageW( hwnd, &msg ))
        {
            TranslateMessage( &msg );
            DispatchMessageW( &msg );
        }
    }

    return 0;
}
