// TortoiseGitMerge - a Diff/Patch program

// Copyright (C) 2023 - TortoiseGit
// Copyright (C) 2006-2012, 2014-2015, 2020 - TortoiseSVN

// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software Foundation,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
//
#include "stdafx.h"
#include "TortoiseMerge.h"
#include "MainFrm.h"
#include "LocatorBar.h"
#include "LeftView.h"
#include "RightView.h"
#include "BottomView.h"
#include "DiffColors.h"
#include "AppUtils.h"
#include "Theme.h"
#include "DPIAware.h"

namespace
{
// The line background colors of the diff palette are very light (or very dark),
// which would make the markers in the small locator bar hard to see.
// Use a more saturated variant of the same hue for the markers instead.
COLORREF GetLocatorMarkerColor(COLORREF color)
{
	const int r = GetRValue(color);
	const int g = GetGValue(color);
	const int b = GetBValue(color);
	const int chroma = max(max(r, g), b) - min(min(r, g), b);
	if (chroma < 16)
		return color; // grayish colors (e.g. the filler for empty lines) stay subtle

	const bool bDark = CTheme::Instance().IsDarkTheme() || CTheme::Instance().IsHighContrastModeDark();
	float h, s, l;
	CTheme::RGBtoHSL(color, h, s, l);
	s = std::clamp(s, 55.0f, 65.0f);
	l = bDark ? 50.0f : 44.0f;
	return CTheme::HSLtoRGB(h, s, l);
}

void FillLocatorMarker(CDC& dc, int x, int y, int cx, int cy, COLORREF color, int radius)
{
	if (cx <= 0 || cy <= 0)
		return;
	if ((radius <= 0) || (cx < 2 * radius) || (cy < 2 * radius))
	{
		// too small for rounded corners
		dc.FillSolidRect(x, y, cx, cy, color);
		return;
	}
	HDC hDC = dc.GetSafeHdc();
	HGDIOBJ hOldBrush = ::SelectObject(hDC, ::GetStockObject(DC_BRUSH));
	HGDIOBJ hOldPen = ::SelectObject(hDC, ::GetStockObject(DC_PEN));
	COLORREF oldBrushColor = ::SetDCBrushColor(hDC, color);
	COLORREF oldPenColor = ::SetDCPenColor(hDC, color);
	::RoundRect(hDC, x, y, x + cx, y + cy, 2 * radius, 2 * radius);
	::SetDCPenColor(hDC, oldPenColor);
	::SetDCBrushColor(hDC, oldBrushColor);
	::SelectObject(hDC, hOldPen);
	::SelectObject(hDC, hOldBrush);
}
} // namespace


IMPLEMENT_DYNAMIC(CLocatorBar, CPaneDialog)
CLocatorBar::CLocatorBar() : CPaneDialog()
	, m_regUseFishEye(L"Software\\TortoiseGitMerge\\UseFishEye", TRUE)
{
	m_themeCallbackId = CTheme::Instance().RegisterThemeChangeCallback([this]() { SetTheme(CTheme::Instance().IsDarkTheme()); });
	SetTheme(CTheme::Instance().IsDarkTheme());
}

CLocatorBar::~CLocatorBar()
{
	CTheme::Instance().RemoveRegisteredCallback(m_themeCallbackId);
	if (m_pCacheBitmap)
	{
		m_pCacheBitmap->DeleteObject();
		delete m_pCacheBitmap;
		m_pCacheBitmap = nullptr;
	}
}

BEGIN_MESSAGE_MAP(CLocatorBar, CPaneDialog)
	ON_WM_PAINT()
	ON_WM_SIZE()
	ON_WM_ERASEBKGND()
	ON_WM_LBUTTONDOWN()
	ON_WM_MOUSEMOVE()
	ON_WM_LBUTTONUP()
	ON_MESSAGE(WM_MOUSELEAVE, OnMouseLeave)
END_MESSAGE_MAP()

void CLocatorBar::DocumentUpdated()
{
	m_pMainFrm = static_cast<CMainFrame*>(this->GetParentFrame());
	if (!m_pMainFrm)
		return;

	m_nLines = 0;
	DocumentUpdated(m_pMainFrm->m_pwndLeftView, m_arLeftIdent, m_arLeftState);
	DocumentUpdated(m_pMainFrm->m_pwndRightView, m_arRightIdent, m_arRightState);
	DocumentUpdated(m_pMainFrm->m_pwndBottomView, m_arBottomIdent, m_arBottomState);

	if (m_pMainFrm->m_pwndLeftView)
	{
		m_nLines = m_pMainFrm->m_pwndLeftView->GetLineCount();
		if (m_pMainFrm->m_pwndRightView)
		{
				m_nLines = std::max<int>(m_nLines, m_pMainFrm->m_pwndRightView->GetLineCount());
			if (m_pMainFrm->m_pwndBottomView)
			{
				m_nLines = std::max<int>(m_nLines, m_pMainFrm->m_pwndBottomView->GetLineCount());
			}
		}
	}
	Invalidate();
}

void CLocatorBar::DocumentUpdated(CBaseView* view, CDWordArray& indents, CDWordArray& states)
{
	indents.RemoveAll();
	states.RemoveAll();
	CViewData* viewData = view->m_pViewData;
	if(viewData == 0)
		return;

	long identcount = 1;
	const int linesInView = view->GetLineCount();
	DiffState state = DiffState::Unknown;
	if (linesInView)
		state = viewData->GetState(0);
	for (int i=1; i<linesInView; i++)
	{
		const DiffState lineState = viewData->GetState(view->GetViewLineForScreen(i));
		if (state == lineState)
		{
			identcount++;
		}
		else
		{
			indents.Add(identcount);
			states.Add(static_cast<int>(state));
			state = lineState;
			identcount = 1;
		}
	}
	indents.Add(identcount);
	states.Add(static_cast<int>(state));
}

void CLocatorBar::SetTheme(bool bDark)
{
	m_bDark = bDark;
	if (IsWindow(GetSafeHwnd()))
		Invalidate();
}

CSize CLocatorBar::CalcFixedLayout(BOOL bStretch, BOOL bHorz)
{
	auto s = __super::CalcFixedLayout(bStretch, bHorz);
	s.cx = m_minWidth;
	return s;
}

void CLocatorBar::OnPaint()
{
	CPaintDC dc(this); // device context for painting
	CRect rect;
	GetClientRect(rect);
	const long height = rect.Height();
	const long width = rect.Width();
	long nTopLine = 0;
	long nBottomLine = 0;
	if ((m_pMainFrm)&&(m_pMainFrm->m_pwndLeftView))
	{
		nTopLine = m_pMainFrm->m_pwndLeftView->m_nTopLine;
		nBottomLine = nTopLine + m_pMainFrm->m_pwndLeftView->GetScreenLines();
	}
	CDC cacheDC;
	VERIFY(cacheDC.CreateCompatibleDC(&dc));

	if (!m_pCacheBitmap)
	{
		m_pCacheBitmap = new CBitmap;
		VERIFY(m_pCacheBitmap->CreateCompatibleBitmap(&dc, width, height));
	}
	CBitmap *pOldBitmap = cacheDC.SelectObject(m_pCacheBitmap);

	const bool bModern = !CTheme::Instance().IsHighContrastMode();
	const bool bDarkColors = CTheme::Instance().IsDarkTheme() || CTheme::Instance().IsHighContrastModeDark();
	COLORREF color, color2;
	CDiffColors::GetInstance().GetColors(DiffState::Unknown, bDarkColors, color, color2);
	cacheDC.FillSolidRect(rect, color);

	if (m_nLines)
	{
		// the area currently visible in the views
		COLORREF viewportColor = CTheme::Instance().GetThemeColor(RGB(180, 180, 255), true);
		if (bModern)
			viewportColor = bDarkColors ? RGB(0x33, 0x33, 0x33) : RGB(0xE6, 0xEA, 0xEF);
		cacheDC.FillSolidRect(rect.left, height*nTopLine/m_nLines,
			width, (height * nBottomLine / m_nLines) - (height * nTopLine / m_nLines), viewportColor);

		if (m_pMainFrm)
		{
			PaintView (cacheDC, m_pMainFrm->m_pwndLeftView, m_arLeftIdent, m_arLeftState, rect, 0);
			PaintView (cacheDC, m_pMainFrm->m_pwndRightView, m_arRightIdent, m_arRightState, rect, 2);
			PaintView (cacheDC, m_pMainFrm->m_pwndBottomView, m_arBottomIdent, m_arBottomState, rect, 1);
		}
	}
	auto vertLineClr = CTheme::Instance().GetThemeColor(RGB(0, 0, 0), true);
	auto viewportLineClr = vertLineClr;
	if (bModern)
	{
		// subtle separators, accent colored viewport indicator
		vertLineClr = bDarkColors ? DIFF_BORDER_DARK_COLOR : DIFF_BORDER_COLOR;
		viewportLineClr = CTheme::GetAccentColor(bDarkColors);
	}
	if (m_nLines == 0)
		m_nLines = 1;
	cacheDC.FillSolidRect(rect.left, height*nTopLine/m_nLines,
		width, 2, viewportLineClr);
	cacheDC.FillSolidRect(rect.left, height*nBottomLine/m_nLines,
		width, 2, viewportLineClr);
	//draw two vertical lines, so there are three rows visible indicating the three panes
	cacheDC.FillSolidRect(rect.left + (width / 3), rect.top, 1, height, vertLineClr);
	cacheDC.FillSolidRect(rect.left + (width * 2 / 3), rect.top, 1, height, vertLineClr);

	// draw the fish eye
	DWORD pos = GetMessagePos();
	CRect screenRect = rect;
	ClientToScreen(screenRect);
	POINT pt;
	pt.x = GET_X_LPARAM(pos);
	pt.y = GET_Y_LPARAM(pos);

	if ((screenRect.PtInRect(pt))&&(DWORD(m_regUseFishEye)))
		DrawFishEye (cacheDC, rect);

	VERIFY(dc.BitBlt(rect.left, rect.top, width, height, &cacheDC, 0, 0, SRCCOPY));

	cacheDC.SelectObject(pOldBitmap);
	cacheDC.DeleteDC();
}

void CLocatorBar::OnSize(UINT nType, int cx, int cy)
{
	CPaneDialog::OnSize(nType, cx, cy);

	if (m_pCacheBitmap)
	{
		m_pCacheBitmap->DeleteObject();
		delete m_pCacheBitmap;
		m_pCacheBitmap = nullptr;
	}
	Invalidate();
}

BOOL CLocatorBar::OnEraseBkgnd(CDC* /*pDC*/)
{
	return TRUE;
}

void CLocatorBar::OnLButtonDown(UINT nFlags, CPoint point)
{
	ScrollOnMouseMove(point);
	Invalidate();
	CPaneDialog::OnLButtonDown(nFlags, point);
}

void CLocatorBar::OnMouseMove(UINT nFlags, CPoint point)
{
	m_MousePos = point;

	if (nFlags & MK_LBUTTON)
	{
		SetCapture();
		ScrollOnMouseMove(point);
	}

	TRACKMOUSEEVENT Tme;
	Tme.cbSize = sizeof(TRACKMOUSEEVENT);
	Tme.dwFlags = TME_LEAVE;
	Tme.hwndTrack = m_hWnd;
	TrackMouseEvent(&Tme);


	Invalidate();
}

LRESULT CLocatorBar::OnMouseLeave(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
	Invalidate();
	return 0;
}

void CLocatorBar::OnLButtonUp(UINT nFlags, CPoint point)
{
	ReleaseCapture();
	Invalidate();

	CPaneDialog::OnLButtonUp(nFlags, point);
}

void CLocatorBar::ScrollOnMouseMove(const CPoint& point )
{
	if (m_pMainFrm == 0)
		return;

	CRect rect;
	GetClientRect(rect);

	int nLine = point.y*m_nLines/rect.Height();
	if (nLine < 0)
		nLine = 0;

	ScrollViewToLine(m_pMainFrm->m_pwndBottomView, nLine);
	ScrollViewToLine(m_pMainFrm->m_pwndLeftView, nLine);
	ScrollViewToLine(m_pMainFrm->m_pwndRightView, nLine);
}

void CLocatorBar::ScrollViewToLine(CBaseView* view, int nLine) const
{
	if (view != 0)
		view->GoToLine(nLine, FALSE);
}

void CLocatorBar::PaintView(CDC& cacheDC, CBaseView* view, CDWordArray& indents,
							CDWordArray& states, const CRect& rect, int stripeIndex)
{
	if (!view->IsWindowVisible())
		return;

	const long height = rect.Height();
	const long width = rect.Width();
	const long barwidth = (width/3);
	const bool bModern = !CTheme::Instance().IsHighContrastMode();
	// in the modern look, the markers are slightly inset and rounded
	const int inset = (bModern && barwidth > 4) ? 1 : 0;
	const int radius = bModern ? CDPIAware::Instance().ScaleX(GetSafeHwnd(), 3) : 0;
	long linecount = 0;
	for (long i=0; i<indents.GetCount(); i++)
	{
		COLORREF color, color2;
		const long identcount = indents.GetAt(i);
		const DWORD state = states.GetAt(i);
		CDiffColors::GetInstance().GetColors(static_cast<DiffState>(state), CTheme::Instance().IsDarkTheme() || CTheme::Instance().IsHighContrastModeDark(), color, color2);
		if (static_cast<DiffState>(state) != DiffState::Normal)
		{
			if (bModern)
			{
				FillLocatorMarker(cacheDC, rect.left + (width * stripeIndex / 3) + inset, height * linecount / m_nLines,
								  barwidth - 2 * inset, max(static_cast<int>(height * identcount / m_nLines), 1), GetLocatorMarkerColor(color), radius);
			}
			else
			{
				cacheDC.FillSolidRect(rect.left + (width*stripeIndex/3), height*linecount/m_nLines,
							barwidth, max(static_cast<int>(height * identcount / m_nLines), 1), static_cast<int>(color));
			}
		}
		linecount += identcount;
	}
	if (view->GetMarkedWord()[0])
	{
		COLORREF color, color2;
		CDiffColors::GetInstance().GetColors(DiffState::Normal, CTheme::Instance().IsDarkTheme() || CTheme::Instance().IsHighContrastModeDark(), color, color2);
		color = CAppUtils::IntenseColor(200, color);
		for (size_t i=0; i<view->m_arMarkedWordLines.size(); ++i)
		{
			if (view->m_arMarkedWordLines[i])
			{
				cacheDC.FillSolidRect(rect.left + (width * stripeIndex / 3), static_cast<int>(height * i / m_nLines),
					barwidth, max(static_cast<int>(height / m_nLines), 2), static_cast<int>(color));
			}
		}
	}
	if (view->GetFindString()[0])
	{
		COLORREF color, color2;
		CDiffColors::GetInstance().GetColors(DiffState::Normal, CTheme::Instance().IsDarkTheme() || CTheme::Instance().IsHighContrastModeDark(), color, color2);
		color = CAppUtils::IntenseColor(30, color);
		for (size_t i=0; i<view->m_arFindStringLines.size(); ++i)
		{
			if (view->m_arFindStringLines[i])
			{
				cacheDC.FillSolidRect(rect.left + (width*stripeIndex/3), static_cast<int>(height * i / m_nLines),
					barwidth, max(static_cast<int>(height / m_nLines), 2), static_cast<int>(color));
			}
		}
	}

}

void CLocatorBar::DrawFishEye(CDC& cacheDC, const CRect& rect )
{
	const long height = rect.Height();
	const long width = rect.Width();
	const int fishstart = m_MousePos.y - height/20;
	const int fishheight = height/10;
	auto clr = CTheme::Instance().GetThemeColor(RGB(0, 0, 100), true);
	if (!CTheme::Instance().IsHighContrastMode())
		clr = CTheme::GetAccentColor(CTheme::Instance().IsDarkTheme());
	cacheDC.FillSolidRect(rect.left, fishstart - 1, width, 1, clr);
	cacheDC.FillSolidRect(rect.left, fishstart + fishheight + 1, width, 1, clr);
	VERIFY(cacheDC.StretchBlt(rect.left, fishstart, width, fishheight,
		&cacheDC, 0, fishstart + (3*fishheight/8), width, fishheight/4, SRCCOPY));
	// draw the magnified area a little darker, so the
	// user has a clear indication of the magnifier
	for (int i=rect.left; i<(width - rect.left); i++)
	{
		for (int j=fishstart; j<fishstart+fishheight; j++)
		{
			const COLORREF color = cacheDC.GetPixel(i, j);
			if (m_bDark)
			{
				int r = min(GetRValue(color) + 40, 255);
				int g = min(GetGValue(color) + 40, 255);
				int b = min(GetBValue(color) + 40, 255);
				cacheDC.SetPixel(i, j, RGB(r, g, b));
			}
			else
			{
				int r = max(GetRValue(color) - 20, 0);
				int g = max(GetGValue(color) - 20, 0);
				int b = max(GetBValue(color) - 20, 0);
				cacheDC.SetPixel(i, j, RGB(r, g, b));
			}
		}
	}
}

