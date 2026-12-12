/*
 * Calculator
 *
 * A small standard calculator in the style of the Windows XP accessory.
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
#include <stdio.h>
#include <wchar.h>
#include <string.h>
#include <math.h>

#include "resource.h"

#define MAX_ENTRY 20

static HWND hwnd_main;

static double accumulator;
static double current;
static double memory_value;
static WCHAR pending_op;
static WCHAR entry[MAX_ENTRY + 1];
static BOOL typing;
static BOOL error_state;

static const WCHAR error_div[] = L"Cannot divide by zero";
static const WCHAR error_sqrt[] = L"Invalid input";
static const WCHAR error_overflow[] = L"Overflow";

static void set_display_text( const WCHAR *text )
{
    SetDlgItemTextW( hwnd_main, IDC_DISPLAY, text );
    SetDlgItemTextW( hwnd_main, IDC_MEM, memory_value != 0.0 ? L"M" : L"" );
}

static void copy_text( WCHAR *dst, const WCHAR *src, size_t count )
{
    size_t i;

    for (i = 0; i + 1 < count && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

static void format_value( double value, WCHAR *buffer, size_t len )
{
    WCHAR tmp[80];

    if (!isfinite( value ))
    {
        copy_text( buffer, L"Overflow", len );
        return;
    }
    swprintf( tmp, 80, L"%.15g", value );
    copy_text( buffer, tmp, len );
}

static void update_display(void)
{
    WCHAR buffer[80];

    if (error_state) return;

    if (typing)
    {
        if (entry[0]) copy_text( buffer, entry, 80 );
        else copy_text( buffer, L"0", 80 );
        set_display_text( buffer );
    }
    else
    {
        format_value( current, buffer, 80 );
        set_display_text( buffer );
    }
}

static void set_error( const WCHAR *text )
{
    error_state = TRUE;
    typing = FALSE;
    entry[0] = 0;
    pending_op = 0;
    accumulator = 0.0;
    current = 0.0;
    set_display_text( text );
}

static double entry_value(void)
{
    if (!typing) return current;
    if (!entry[0]) return 0.0;
    return wcstod( entry, NULL );
}

static void input_digit( WCHAR c )
{
    size_t n;

    if (error_state) return;

    if (!typing)
    {
        entry[0] = 0;
        typing = TRUE;
    }

    n = wcslen( entry );
    if (n >= MAX_ENTRY) return;

    if (n == 1 && entry[0] == L'0')
    {
        entry[0] = c;
        entry[1] = 0;
    }
    else if (n == 0 && c == L'0')
    {
        entry[0] = L'0';
        entry[1] = 0;
    }
    else
    {
        entry[n] = c;
        entry[n + 1] = 0;
    }

    update_display();
}

static void input_dot(void)
{
    if (error_state) return;

    if (!typing)
    {
        entry[0] = 0;
        typing = TRUE;
    }

    if (wcschr( entry, L'.' )) return;

    if (!entry[0])
    {
        entry[0] = L'0';
        entry[1] = 0;
    }

    wcscat( entry, L"." );
    update_display();
}

static void do_backspace(void)
{
    size_t n;

    if (error_state) return;

    if (!typing)
    {
        current = 0.0;
        update_display();
        return;
    }

    n = wcslen( entry );
    if (n > 0) entry[n - 1] = 0;
    update_display();
}

static void do_clear_entry(void)
{
    if (error_state) return;

    entry[0] = 0;
    typing = TRUE;
    update_display();
}

static void do_clear_all(void)
{
    error_state = FALSE;
    typing = FALSE;
    entry[0] = 0;
    accumulator = 0.0;
    current = 0.0;
    pending_op = 0;
    update_display();
}

static void do_negate(void)
{
    size_t n;

    if (error_state) return;

    if (typing)
    {
        n = wcslen( entry );
        if (n && entry[0] == L'-')
        {
            memmove( entry, entry + 1, (n + 1) * sizeof(WCHAR) );
        }
        else if (n && wcscmp( entry, L"0" ))
        {
            memmove( entry + 1, entry, (n + 1) * sizeof(WCHAR) );
            entry[0] = L'-';
        }
        update_display();
    }
    else
    {
        current = -current;
        update_display();
    }
}

static void do_square_root(void)
{
    double value;

    if (error_state) return;

    value = entry_value();
    if (value < 0.0)
    {
        set_error( error_sqrt );
        return;
    }

    current = sqrt( value );
    typing = FALSE;
    entry[0] = 0;
    update_display();
}

static void do_reciprocal(void)
{
    double value;

    if (error_state) return;

    value = entry_value();
    if (value == 0.0)
    {
        set_error( error_div );
        return;
    }

    current = 1.0 / value;
    typing = FALSE;
    entry[0] = 0;
    update_display();
}

static void do_percent(void)
{
    double value;

    if (error_state) return;

    value = entry_value();

    if (pending_op == L'+' || pending_op == L'-') current = accumulator * value / 100.0;
    else current = value / 100.0;

    typing = FALSE;
    entry[0] = 0;
    update_display();
}

static BOOL apply_pending( double value )
{
    double result;

    switch (pending_op)
    {
    case L'+': result = accumulator + value; break;
    case L'-': result = accumulator - value; break;
    case L'*': result = accumulator * value; break;
    case L'/':
        if (value == 0.0)
        {
            set_error( error_div );
            return FALSE;
        }
        result = accumulator / value;
        break;
    default: result = value; break;
    }

    if (!isfinite( result ))
    {
        set_error( error_overflow );
        return FALSE;
    }

    current = result;
    return TRUE;
}

static void do_operator( WCHAR op )
{
    if (error_state) return;

    if (pending_op)
    {
        if (!apply_pending( entry_value() )) return;
    }
    else
    {
        current = entry_value();
    }

    accumulator = current;
    pending_op = op;
    typing = FALSE;
    entry[0] = 0;
    update_display();
}

static void do_equal(void)
{
    if (error_state) return;

    if (!pending_op)
    {
        current = entry_value();
        typing = FALSE;
        entry[0] = 0;
        update_display();
        return;
    }

    if (!apply_pending( entry_value() )) return;

    accumulator = current;
    pending_op = 0;
    typing = FALSE;
    entry[0] = 0;
    update_display();
}

static void do_memory_clear(void)
{
    memory_value = 0.0;
    update_display();
}

static void do_memory_recall(void)
{
    current = memory_value;
    typing = FALSE;
    entry[0] = 0;
    update_display();
}

static void do_memory_store(void)
{
    memory_value = entry_value();
    update_display();
}

static void do_memory_add(void)
{
    memory_value += entry_value();
    update_display();
}

static void do_copy(void)
{
    HGLOBAL mem;
    WCHAR text[80];
    WCHAR *dst;

    if (error_state) return;

    if (typing) copy_text( text, entry, 80 );
    else format_value( current, text, 80 );

    if (!OpenClipboard( hwnd_main )) return;

    mem = GlobalAlloc( GMEM_MOVEABLE, (wcslen( text ) + 1) * sizeof(WCHAR) );
    if (mem)
    {
        dst = GlobalLock( mem );
        if (dst)
        {
            wcscpy( dst, text );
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
}

static void do_paste(void)
{
    HANDLE handle;
    WCHAR *text;
    WCHAR *end;
    double value;
    size_t i;

    if (error_state) return;

    if (!OpenClipboard( hwnd_main )) return;

    handle = GetClipboardData( CF_UNICODETEXT );
    text = handle ? GlobalLock( handle ) : NULL;

    if (text)
    {
        while (*text == L' ' || *text == L'\t') text++;

        value = wcstod( text, &end );
        if (end != text)
        {
            for (i = 0; i < MAX_ENTRY && text[i] && text[i] != L'\r' && text[i] != L'\n'; i++)
                entry[i] = text[i];
            entry[i] = 0;
            typing = TRUE;
            current = value;
        }

        GlobalUnlock( handle );
    }

    CloseClipboard();
    update_display();
}

static void show_about(void)
{
    MessageBoxW( hwnd_main,
                 L"Calculator\n\nA small standard calculator for Wine.",
                 L"About Calculator", MB_OK | MB_ICONINFORMATION );
}

static HMENU build_menu(void)
{
    HMENU menu = CreateMenu();
    HMENU edit = CreatePopupMenu();
    HMENU help = CreatePopupMenu();

    if (!menu || !edit || !help) return menu;

    AppendMenuW( edit, MF_STRING, IDM_COPY,  L"&Copy\tCtrl+C" );
    AppendMenuW( edit, MF_STRING, IDM_PASTE, L"&Paste\tCtrl+V" );

    AppendMenuW( help, MF_STRING, IDM_ABOUT, L"&About Calculator" );

    AppendMenuW( menu, MF_POPUP, (UINT_PTR)edit, L"&Edit" );
    AppendMenuW( menu, MF_POPUP, (UINT_PTR)help, L"&Help" );

    return menu;
}

static void handle_char( WCHAR ch )
{
    if (ch >= L'0' && ch <= L'9') input_digit( ch );
    else if (ch == L'.' || ch == L',') input_dot();
    else if (ch == L'+') do_operator( L'+' );
    else if (ch == L'-') do_operator( L'-' );
    else if (ch == L'*') do_operator( L'*' );
    else if (ch == L'/') do_operator( L'/' );
    else if (ch == L'=' || ch == L'\r') do_equal();
    else if (ch == L'%') do_percent();
    else if (ch == L'\b') do_backspace();
    else if (ch == 27) do_clear_entry();
}

static INT_PTR CALLBACK calc_dlgproc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    int id;

    switch (msg)
    {
    case WM_INITDIALOG:
        hwnd_main = hwnd;
        SetMenu( hwnd, build_menu() );
        DrawMenuBar( hwnd );
        SetWindowTextW( hwnd, L"Calculator" );
        update_display();
        SetFocus( hwnd );
        return TRUE;

    case WM_COMMAND:
        id = LOWORD( wparam );

        if (id >= IDC_N0 && id <= IDC_N9)
        {
            input_digit( (WCHAR)(L'0' + id - IDC_N0) );
            SetFocus( hwnd );
            return TRUE;
        }

        switch (id)
        {
        case IDC_BACK:    do_backspace(); break;
        case IDC_CE:      do_clear_entry(); break;
        case IDC_C:       do_clear_all(); break;
        case IDC_MC:      do_memory_clear(); break;
        case IDC_MR:      do_memory_recall(); break;
        case IDC_MS:      do_memory_store(); break;
        case IDC_MPLUS:   do_memory_add(); break;
        case IDC_SQRT:    do_square_root(); break;
        case IDC_PERCENT: do_percent(); break;
        case IDC_INV:     do_reciprocal(); break;
        case IDC_DIV:     do_operator( L'/' ); break;
        case IDC_MUL:     do_operator( L'*' ); break;
        case IDC_SUB:     do_operator( L'-' ); break;
        case IDC_ADD:     do_operator( L'+' ); break;
        case IDC_EQ:      do_equal(); break;
        case IDC_DOT:     input_dot(); break;
        case IDC_NEG:     do_negate(); break;
        case IDM_COPY:    do_copy(); break;
        case IDM_PASTE:   do_paste(); break;
        case IDM_ABOUT:   show_about(); break;
        case IDOK:        do_equal(); break;
        case IDCANCEL:
            return TRUE;
        default:
            return FALSE;
        }
        SetFocus( hwnd );
        return TRUE;

    case WM_ACTIVATE:
        if (LOWORD( wparam ) != WA_INACTIVE) SetFocus( hwnd );
        return FALSE;

    case WM_CHAR:
        if (GetKeyState( VK_CONTROL ) & 0x8000)
        {
            if (wparam == 3) do_copy();
            else if (wparam == 22) do_paste();
            return TRUE;
        }
        handle_char( (WCHAR)wparam );
        return TRUE;

    case WM_CLOSE:
        DestroyWindow( hwnd );
        return TRUE;

    case WM_DESTROY:
        PostQuitMessage( 0 );
        return TRUE;
    }

    return FALSE;
}

int WINAPI WinMain( HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show )
{
    MSG msg;

    hwnd_main = CreateDialogW( inst, MAKEINTRESOURCEW(IDD_CALC), NULL, calc_dlgproc );
    if (!hwnd_main) return 1;

    ShowWindow( hwnd_main, show );

    while (GetMessageW( &msg, NULL, 0, 0 ))
    {
        if (!IsDialogMessageW( hwnd_main, &msg ))
        {
            TranslateMessage( &msg );
            DispatchMessageW( &msg );
        }
    }

    return 0;
}
