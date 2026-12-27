#pragma once

#include <windows.h>

namespace ESRDS1600
{

// The four-armed cursor of the real display. It is a real cursor, so that it keeps up with the
// mouse. EuroScope sets the cursor of its own window, so the question which one to show is
// answered before EuroScope gets it.
class CrossCursor
{
public:
	CrossCursor() = default;
	~CrossCursor() { Release(); }
	CrossCursor(const CrossCursor&) = delete;
	CrossCursor& operator=(const CrossCursor&) = delete;

	// Within an area of a window of this thread, from now on. The size is that of the whole cross.
	void Show(HWND window, const RECT& area, int size, COLORREF color);
	void Release();

private:
	static LRESULT CALLBACK Answer(HWND window, UINT message, WPARAM wide, LPARAM low, UINT_PTR id, DWORD_PTR data);

	HWND m_Window = NULL;
	HCURSOR m_Cursor = NULL;
	RECT m_Area = {};
	int m_Size = 0;
	COLORREF m_Color = 0;
};

// Exposed for the tests. NULL when Windows would not make it.
HCURSOR MakeCross(int size, COLORREF color);

} // namespace ESRDS1600
