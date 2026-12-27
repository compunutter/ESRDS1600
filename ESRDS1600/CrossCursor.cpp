#include "CrossCursor.hpp"

#include <commctrl.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace ESRDS1600
{

HCURSOR MakeCross(int size, COLORREF color)
{
	const int half = std::max(7, size / 2), side = half * 2 + 1;
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof info.bmiHeader;
	info.bmiHeader.biWidth = side;
	info.bmiHeader.biHeight = -side;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	void* bits = nullptr;
	ICONINFO icon = { FALSE, static_cast<DWORD>(half), static_cast<DWORD>(half), NULL, NULL };
	icon.hbmColor = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
	const std::vector<BYTE> none((side + 15) / 16 * 2 * side, 0);
	icon.hbmMask = CreateBitmap(side, side, 1, 1, none.data());
	HCURSOR cursor = NULL;
	if (icon.hbmColor != NULL && icon.hbmMask != NULL)
	{
		// Each arm is thin near the middle, which stays open, and thick from about halfway out.
		const DWORD solid = 0xFF000000u | GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color);
		const int open = std::max(1, half / 7), wide = std::max(1, half / 7);
		DWORD* pixel = static_cast<DWORD*>(bits);
		for (int y = -half; y <= half; ++y)
			for (int x = -half; x <= half; ++x, ++pixel)
			{
				const int along = std::max(std::abs(x), std::abs(y)), across = std::min(std::abs(x), std::abs(y));
				*pixel = along > open && across <= (along > half / 2 ? wide : 0) ? solid : 0;
			}
		cursor = static_cast<HCURSOR>(CreateIconIndirect(&icon));
	}
	if (icon.hbmColor != NULL)
		DeleteObject(icon.hbmColor);
	if (icon.hbmMask != NULL)
		DeleteObject(icon.hbmMask);
	return cursor;
}

void CrossCursor::Show(HWND window, const RECT& area, int size, COLORREF color)
{
	m_Area = area;
	if (window == m_Window && size == m_Size && color == m_Color)
		return;
	Release();
	m_Cursor = MakeCross(size, color);
	if (m_Cursor == NULL)
		return;
	if (!SetWindowSubclass(window, Answer, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
		return Release();
	m_Window = window;
	m_Size = size;
	m_Color = color;
}

void CrossCursor::Release()
{
	if (m_Window != NULL)
		RemoveWindowSubclass(m_Window, Answer, reinterpret_cast<UINT_PTR>(this));
	m_Window = NULL;
	if (m_Cursor == NULL)
		return;
	// A cursor that is still shown must not be destroyed.
	if (GetCursor() == m_Cursor)
		SetCursor(LoadCursor(NULL, IDC_ARROW));
	DestroyCursor(m_Cursor);
	m_Cursor = NULL;
}

LRESULT CALLBACK CrossCursor::Answer(HWND window, UINT message, WPARAM wide, LPARAM low, UINT_PTR, DWORD_PTR data)
{
	CrossCursor& self = *reinterpret_cast<CrossCursor*>(data);
	if (message == WM_NCDESTROY)
		self.Release();
	else if (message == WM_SETCURSOR && reinterpret_cast<HWND>(wide) == window && LOWORD(low) == HTCLIENT)
	{
		POINT point;
		if (GetCursorPos(&point) && ScreenToClient(window, &point) && PtInRect(&self.m_Area, point))
		{
			SetCursor(self.m_Cursor);
			return TRUE;
		}
	}
	return DefSubclassProc(window, message, wide, low);
}

} // namespace ESRDS1600
