// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2003-2011, 2015 - TortoiseSVN
// Copyright (C) 2012-2013, 2015-2025 - TortoiseGit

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
#include "TortoiseProc.h"
#include "MyMemDC.h"
#include "Git.h"
#include "UnicodeUtils.h"
#include "RevisionGraphWnd.h"
#include "registry.h"
#include "DPIAware.h"
#include "Theme.h"
#include "AppUtils.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

using namespace Gdiplus;

Color GetColorFromSysColor(int nIndex)
{
	Color color;
	color.SetFromCOLORREF(GetSysColor(nIndex));
	return color;
}

/************************************************************************/
/* Graphing functions													*/
/************************************************************************/
BOOL CRevisionGraphWnd::OnEraseBkgnd(CDC* /*pDC*/)
{
	return TRUE;
}

void CRevisionGraphWnd::OnPaint()
{
	CPaintDC dc(this); // device context for painting
	CRect rect = GetClientRect();

	if (IsUpdateJobRunning())
	{
		CString fetch = CString(MAKEINTRESOURCE(IDS_PROC_LOADING));
		dc.FillSolidRect(rect, CTheme::Instance().GetThemeColor(::GetSysColor(COLOR_APPWORKSPACE)));
		COLORREF oldColor = dc.SetTextColor(CTheme::Instance().GetThemeColor(::GetSysColor(COLOR_WINDOWTEXT)));
		dc.ExtTextOut(CDPIAware::Instance().ScaleX(GetSafeHwnd(), 20), CDPIAware::Instance().ScaleY(GetSafeHwnd(), 20), ETO_CLIPPED, nullptr, fetch, nullptr);
		dc.SetTextColor(oldColor);
		CWnd::OnPaint();
		return;

	}else if (this->m_Graph.empty())
	{
		CString sNoGraphText;
		sNoGraphText.LoadString(IDS_REVGRAPH_ERR_NOGRAPH);
		dc.FillSolidRect(rect, CTheme::Instance().GetThemeColor(RGB(255, 255, 255), true));
		COLORREF oldColor = dc.SetTextColor(CTheme::Instance().GetThemeColor(::GetSysColor(COLOR_WINDOWTEXT)));
		dc.ExtTextOut(CDPIAware::Instance().ScaleX(GetSafeHwnd(), 20), CDPIAware::Instance().ScaleY(GetSafeHwnd(), 20), ETO_CLIPPED, nullptr, sNoGraphText, nullptr);
		dc.SetTextColor(oldColor);
		return;
	}

	GraphicsDevice dev;
	dev.pDC = &dc;
	DrawGraph(dev, rect, GetScrollPos(SB_VERT), GetScrollPos(SB_HORZ), false);
}

void CRevisionGraphWnd::CutawayPoints(const RectF& rect, float cutLen, TCutRectangle& result) const
{
	result[0] = PointF (rect.X, rect.Y + cutLen);
	result[1] = PointF (rect.X + cutLen, rect.Y);
	result[2] = PointF (rect.GetRight() - cutLen, rect.Y);
	result[3] = PointF (rect.GetRight(), rect.Y + cutLen);
	result[4] = PointF (rect.GetRight(), rect.GetBottom() - cutLen);
	result[5] = PointF (rect.GetRight() - cutLen, rect.GetBottom());
	result[6] = PointF (rect.X + cutLen, rect.GetBottom());
	result[7] = PointF (rect.X, rect.GetBottom() - cutLen);
}

void CRevisionGraphWnd::DrawRoundedRect(GraphicsDevice& graphics, const Color& penColor, int penWidth, const Pen* pen, const Color& fillColor, const Brush* brush, const RectF& rect, int mask) const
{
	constexpr int POINT_COUNT = 8;

	float radius = CORNER_SIZE * m_fZoomFactor;
	PointF points[POINT_COUNT];
	CutawayPoints (rect, radius, points);

	if (graphics.graphics)
	{
		// proper rounded rectangle (corner radius = radius / 2), anti-aliased
		REAL diameter = radius;
		if (diameter > rect.Height)
			diameter = rect.Height;
		if (diameter > rect.Width)
			diameter = rect.Width;

		GraphicsPath path;
		if ((mask & ROUND_UP) && diameter >= 1.0f)
		{
			path.AddArc(rect.X, rect.Y, diameter, diameter, 180, 90);
			path.AddArc(rect.GetRight() - diameter, rect.Y, diameter, diameter, 270, 90);
		}
		else
			path.AddLine(rect.X, rect.Y, rect.GetRight(), rect.Y);

		if ((mask & ROUND_DOWN) && diameter >= 1.0f)
		{
			path.AddArc(rect.GetRight() - diameter, rect.GetBottom() - diameter, diameter, diameter, 0, 90);
			path.AddArc(rect.X, rect.GetBottom() - diameter, diameter, diameter, 90, 90);
		}
		else
			path.AddLine(rect.GetRight(), rect.GetBottom(), rect.X, rect.GetBottom());

		path.CloseFigure();

		const SmoothingMode oldMode = graphics.graphics->GetSmoothingMode();
		graphics.graphics->SetSmoothingMode(SmoothingModeAntiAlias);
		if (brush)
			graphics.graphics->FillPath (brush, &path);
		if (pen)
			graphics.graphics->DrawPath (pen, &path);
		graphics.graphics->SetSmoothingMode(oldMode);
	}
	else if (graphics.pSVG)
		graphics.pSVG->RoundedRectangle(static_cast<int>(rect.X), static_cast<int>(rect.Y), static_cast<int>(rect.Width), static_cast<int>(rect.Height), penColor, penWidth, fillColor, static_cast<int>(radius), mask);
}

inline BYTE LimitedScaleColor (BYTE c1, BYTE c2, float factor)
{
	BYTE scaled = c2 + static_cast<BYTE>((c1 - c2) * factor);
	return c1 < c2
		? max (c1, scaled)
		: min (c1, scaled);
}

Color LimitedScaleColor (const Color& c1, const Color& c2, float factor)
{
	return Color ( LimitedScaleColor (c1.GetA(), c2.GetA(), factor)
				, LimitedScaleColor (c1.GetR(), c2.GetR(), factor)
				, LimitedScaleColor (c1.GetG(), c2.GetG(), factor)
				, LimitedScaleColor (c1.GetB(), c2.GetB(), factor));
}

RectF CRevisionGraphWnd::TransformRectToScreen (const CRect& rect, const CSize& offset) const
{
	PointF leftTop ( rect.left * m_fZoomFactor
					, rect.top * m_fZoomFactor);
	return RectF ( leftTop.X - offset.cx
				, leftTop.Y - offset.cy
				, rect.right * m_fZoomFactor - leftTop.X - 1
				, rect.bottom * m_fZoomFactor - leftTop.Y);
}


RectF CRevisionGraphWnd::GetNodeRect(const ogdf::node& node, const CSize& offset) const
{
	// get node and position

	CRect rect;
	rect.left = static_cast<int>(this->m_GraphAttr.x(node) - m_GraphAttr.width(node)/2);
	rect.top = static_cast<int>(this->m_GraphAttr.y(node) - m_GraphAttr.height(node)/2);
	rect.bottom = static_cast<int>(rect.top + m_GraphAttr.height(node));
	rect.right = static_cast<int>(rect.left + m_GraphAttr.width(node));

	RectF noderect (TransformRectToScreen (rect, offset));

	// show two separate lines for touching nodes,
	// unless the scale is too small

	if (noderect.Height > 15.0f)
		noderect.Height -= 1.0f;

	// done

	return noderect;
}

void CRevisionGraphWnd::DrawMarker
	( GraphicsDevice& graphics
	, const RectF& noderect
	, MarkerPosition /*position*/
	, int /*relPosition*/
	, const Color& penColor
	, int num) const
{
	REAL width = 4*this->m_fZoomFactor<1? 1: 4*this->m_fZoomFactor;
	Pen pen(penColor,width);
	DrawRoundedRect(graphics, penColor, static_cast<int>(width), &pen, Color(0,0,0), nullptr, noderect);
	if (num == 1)
	{
		// Roman number 1
		REAL x = max(1.0f, 10 * this->m_fZoomFactor);
		REAL y1 = max(1.0f, 25 * this->m_fZoomFactor);
		REAL y2 = max(1.0f, 5 * this->m_fZoomFactor);
		if(graphics.graphics)
		{
			graphics.graphics->DrawLine(&pen, noderect.X + x, noderect.Y - y1, noderect.X + x, noderect.Y - y2);
			if (m_SelectedEntry2)
			{
				CString base(L'(');
				base.AppendFormat(IDS_PROC_DIFF_BASE);
				base += L')';
				SolidBrush blackbrush(penColor);
				Gdiplus::Font font(CAppUtils::GetLogFontName(), static_cast<REAL>(m_nFontSize), FontStyleRegular);
				graphics.graphics->DrawString(base, base.GetLength(), &font, Gdiplus::PointF(noderect.X + x + width, noderect.Y - y1), &blackbrush);
			}
		}
	}
	else if (num == 2)
	{
		// Roman number 2
		REAL x1 = max(1.0f, 5 * this->m_fZoomFactor);
		REAL x2 = max(1.0f, 15 * this->m_fZoomFactor);
		REAL y1 = max(1.0f, 25 * this->m_fZoomFactor);
		REAL y2 = max(1.0f, 5 * this->m_fZoomFactor);
		if(graphics.graphics)
		{
			graphics.graphics->DrawLine(&pen, noderect.X + x1, noderect.Y - y1, noderect.X + x1, noderect.Y - y2);
			graphics.graphics->DrawLine(&pen, noderect.X + x2, noderect.Y - y1, noderect.X + x2, noderect.Y - y2);
		}
	}
}

PointF CRevisionGraphWnd::cutPoint(ogdf::node v, double lw, const PointF& ps, const PointF& pt) const
{
	double x = m_GraphAttr.x(v);
	double y = m_GraphAttr.y(v);
	double xmin = x - this->m_GraphAttr.width(v)/2 - lw/2;
	double xmax = x + this->m_GraphAttr.width(v)/2 + lw/2;
	double ymin = y - this->m_GraphAttr.height(v)/2 - lw/2;
	double ymax = y + this->m_GraphAttr.height(v)/2 + lw/2;;

	double dx = pt.X - ps.X;
	double dy = pt.Y - ps.Y;

	if(dy != 0) {
		// below
		if(pt.Y > ymax) {
			double t = (ymax-ps.Y) / dy;
			x = ps.X + t * dx;

			if(xmin <= x && x <= xmax)
				return PointF(static_cast<REAL>(x), static_cast<REAL>(ymax));

		// above
		} else if(pt.Y < ymin) {
			double t = (ymin-ps.Y) / dy;
			x = ps.X + t * dx;

			if(xmin <= x && x <= xmax)
				return PointF(static_cast<REAL>(x), static_cast<REAL>(ymin));
		}
	}

	if(dx != 0) {
		// right
		if(pt.X > xmax) {
			double t = (xmax-ps.X) / dx;
			y = ps.Y + t * dy;

			if(ymin <= y && y <= ymax)
				return PointF(static_cast<REAL>(xmax), static_cast<REAL>(y));

		// left
		} else if(pt.X < xmin) {
			double t = (xmin-ps.X) / dx;
			y = ps.Y + t * dy;

			if(ymin <= y && y <= ymax)
				return PointF(static_cast<REAL>(xmin), static_cast<REAL>(y));
		}
	}

	return pt;
}

void CRevisionGraphWnd::DrawConnections(GraphicsDevice& graphics, const CRect& /*logRect*/, const CSize& offset) const
{
	CArray<PointF> points;
	CArray<CPoint> pts;

	if(graphics.graphics)
		graphics.graphics->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

	float penwidth = 2*m_fZoomFactor<1? 1:2*m_fZoomFactor;
	// soft, muted connectors (system colors in high contrast mode)
	Color lineColor;
	if (CTheme::Instance().IsHighContrastMode())
		lineColor = CTheme::Instance().GetThemeColor(GetColorFromSysColor(COLOR_WINDOWTEXT));
	else if (CTheme::Instance().IsDarkTheme())
		lineColor = Color(0x80, 0x88, 0x96);
	else
		lineColor = Color(0x9C, 0xA3, 0xAF);
	Gdiplus::Pen pen(lineColor, penwidth);
	pen.SetLineJoin(LineJoinRound);
	pen.SetStartCap(LineCapRound);
	pen.SetEndCap(LineCapRound);
	Gdiplus::SolidBrush arrowBrush(lineColor);

	// iterate over all visible lines
	for (auto e : m_Graph.edges)
	{
		// get connection and point position
		const auto& dpl = this->m_GraphAttr.bends(e);

		points.RemoveAll();
		pts.RemoveAll();

		PointF pt;
		pt.X = static_cast<REAL>(m_GraphAttr.x(e->source()));
		pt.Y = static_cast<REAL>(m_GraphAttr.y(e->source()));

		points.Add(pt);

		for (auto it = dpl.begin(); it.valid(); ++it)
		{
			pt.X =  static_cast<REAL>((*it).m_x);
			pt.Y =  static_cast<REAL>((*it).m_y);
			points.Add(pt);
		}

		pt.X = static_cast<REAL>(m_GraphAttr.x(e->target()));
		pt.Y = static_cast<REAL>(m_GraphAttr.y(e->target()));

		points.Add(pt);

		points[0] = this->cutPoint(e->source(), 1, points[0], points[1]);
		points[points.GetCount()-1] =  this->cutPoint(e->target(), 1, points[points.GetCount()-1], points[points.GetCount()-2]);
		// draw the connection

		for (int i = 0; i < points.GetCount(); ++i)
		{
			//CPoint pt;
			points[i].X = points[i].X * this->m_fZoomFactor - offset.cx;
			points[i].Y = points[i].Y * this->m_fZoomFactor - offset.cy;
			//pts.Add(pt);
		}

		if (graphics.graphics)
			graphics.graphics->DrawLines(&pen, points.GetData(), static_cast<int>(points.GetCount()));
		else if (graphics.pSVG)
			graphics.pSVG->Polyline(points.GetData(), static_cast<int>(points.GetCount()), Color(0, 0, 0), static_cast<int>(penwidth));
		else if (graphics.pGraphviz)
		{
			CString hash1 = L'g' + m_logEntries[e->target()->index()].ToString(g_Git.GetShortHASHLength());
			CString hash2 = L'g' + m_logEntries[e->source()->index()].ToString(g_Git.GetShortHASHLength());
			graphics.pGraphviz->DrawEdge(hash1, hash2);
		}

		//draw arrow
		auto idx0 = points.GetCount() - 1;
		auto idx1 = points.GetCount() - 2;
		int dir = -1;
		if (m_bArrowPointToMerges)
		{
			idx0 = 0;
			idx1 = 1;
			dir = 1;
		}

		double dx = (points[idx1].X - points[idx0].X) * dir;
		double dy = (points[idx1].Y - points[idx0].Y) * dir;

		double len = sqrt(dx*dx + dy*dy);
		dx = m_ArrowSize * m_fZoomFactor *dx /len;
		dy = m_ArrowSize * m_fZoomFactor *dy /len;

		double p1_x, p1_y, p2_x, p2_y;
		p1_x = dx * m_ArrowCos - dy * m_ArrowSin;
		p1_y = dx * m_ArrowSin + dy * m_ArrowCos;

		p2_x = dx * m_ArrowCos + dy * m_ArrowSin;
		p2_y = -dx * m_ArrowSin + dy * m_ArrowCos;

		GraphicsPath path;

		PointF arrows[5];
		arrows[0].X = points[idx0].X + dir * static_cast<REAL>(dx * 3 / 5);
		arrows[0].Y = points[idx0].Y + dir * static_cast<REAL>(dy * 3 / 5);

		arrows[1].X = points[idx0].X + dir * static_cast<REAL>(p1_x);
		arrows[1].Y = points[idx0].Y + dir * static_cast<REAL>(p1_y);

		arrows[2].X = points[idx0].X;
		arrows[2].Y = points[idx0].Y;

		arrows[3].X = points[idx0].X + dir * static_cast<REAL>(p2_x);
		arrows[3].Y = points[idx0].Y + dir * static_cast<REAL>(p2_y);

		arrows[4].X = arrows[0].X;
		arrows[4].Y = arrows[0].Y;

		path.AddLines(arrows, 5);
		path.SetFillMode(FillModeAlternate);
		if(graphics.graphics)
		{
			graphics.graphics->FillPath(&arrowBrush, &path);
			graphics.graphics->DrawPath(&pen, &path);
		}
		else if(graphics.pSVG)
			graphics.pSVG->DrawPath(arrows, 5, Color(0,0,0), static_cast<int>(penwidth), Color(0, 0, 0));
	}
}

struct ColorsAndBrushes
{
	Gdiplus::Color background;
	Gdiplus::Color brightColor;
	Gdiplus::Pen pen;
	Gdiplus::SolidBrush brush;
	Gdiplus::SolidBrush textBrush;
};

struct AllColorsAndBrushes
{
	ColorsAndBrushes Commits;
	ColorsAndBrushes CurrentBranch;
	ColorsAndBrushes LocalBranch;
	ColorsAndBrushes RemoteBranch;
	ColorsAndBrushes Tag;
	ColorsAndBrushes Stash;
	ColorsAndBrushes BisectGood;
	ColorsAndBrushes BisectBad;
	ColorsAndBrushes BisectSkip;
	ColorsAndBrushes Notes;
	ColorsAndBrushes SuperProjectPointer;
	ColorsAndBrushes Other;
};

inline static Gdiplus::Color GetColorRefColor(COLORREF colRef)
{
	return { GetRValue(colRef), GetGValue(colRef), GetBValue(colRef) };
}

static double GetLuminance(COLORREF color)
{
	// Extract RGB components
	double r = GetRValue(color) / 255.0;
	double g = GetGValue(color) / 255.0;
	double b = GetBValue(color) / 255.0;

	// Apply sRGB luminance formula
	r = (r <= 0.03928) ? r / 12.92 : pow((r + 0.055) / 1.055, 2.4);
	g = (g <= 0.03928) ? g / 12.92 : pow((g + 0.055) / 1.055, 2.4);
	b = (b <= 0.03928) ? b / 12.92 : pow((b + 0.055) / 1.055, 2.4);

	return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

// Choose black or white based on luminance
inline static Gdiplus::Color GetBestContrastColor(COLORREF backgroundColor)
{
	return (GetLuminance(backgroundColor) > 0.5) ? Gdiplus::Color::Black : Gdiplus::Color::White;
}

#define COLORLINE(colRef) { GetColorRefColor(colRef), GetColorRefColor(colRef), { GetColorRefColor(colRef) }, { GetColorRefColor(colRef) }, { GetBestContrastColor(colRef) } }

// linear interpolation between two colors, t = 0 -> from, t = 1 -> to
static COLORREF BlendColor(COLORREF from, COLORREF to, float t)
{
	if (t < 0.0f)
		t = 0.0f;
	else if (t > 1.0f)
		t = 1.0f;
	const auto lerp = [t](BYTE a, BYTE b) { return static_cast<BYTE>(static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t + 0.5f); };
	return RGB(lerp(GetRValue(from), GetRValue(to)), lerp(GetGValue(from), GetGValue(to)), lerp(GetBValue(from), GetBValue(to)));
}

// perceived brightness 0..255
static int GetColorBrightness(COLORREF col)
{
	return (GetRValue(col) * 299 + GetGValue(col) * 587 + GetBValue(col) * 114) / 1000;
}

// The default palette is readable on light and dark backgrounds, so in dark mode
// only (user configured) colors that are too dark get their lightness inverted.
static COLORREF AdaptColorForTheme(COLORREF col)
{
	const auto& theme = CTheme::Instance();
	if (!theme.IsDarkTheme())
		return theme.GetThemeColor(col, true);
	float hue = 0.0f, saturation = 0.0f, lightness = 0.0f;
	CTheme::RGBtoHSL(col, hue, saturation, lightness);
	if (lightness < 35.0f)
		return theme.GetThemeColor(col, true);
	return col;
}

struct NodeColors
{
	COLORREF border;
	COLORREF fill;
	COLORREF text;
};

// soft tinted fill, stronger border of the same hue, readable text; emphasized nodes use a solid fill
static NodeColors GetNodeColors(COLORREF base, COLORREF bkColor, bool dark, bool emphasized)
{
	base = AdaptColorForTheme(base);
	if (emphasized)
		return { BlendColor(base, dark ? RGB(255, 255, 255) : RGB(0, 0, 0), 0.25f), base, GetColorBrightness(base) > 160 ? RGB(0x1F, 0x29, 0x37) : RGB(255, 255, 255) };

	float hue = 0.0f, saturation = 0.0f, lightness = 0.0f;
	CTheme::RGBtoHSL(base, hue, saturation, lightness);
	const COLORREF border = (!dark && lightness > 70.0f) ? BlendColor(base, RGB(0, 0, 0), 0.35f) : base; // very light (legacy) colors need a darker border
	const COLORREF fill = BlendColor(bkColor, base, dark ? 0.30f : 0.20f);
	const COLORREF text = dark ? BlendColor(base, RGB(255, 255, 255), 0.65f) : BlendColor(base, RGB(0, 0, 0), 0.6f);
	return { border, fill, text };
}

#define MODERNLINE(nc, width) { GetColorRefColor((nc).border), GetColorRefColor((nc).fill), { GetColorRefColor((nc).border), (width) }, { GetColorRefColor((nc).fill) }, { GetColorRefColor((nc).text) } }

static AllColorsAndBrushes SetupColorsAndBrushes(CColors& colors, Gdiplus::REAL penWidth)
{
	DWORD revGraphUseLocalForCur = CRegDWORD(L"Software\\TortoiseGit\\TortoiseProc\\Graph\\RevGraphUseLocalForCur");

	if (CTheme::Instance().IsHighContrastMode())
	{
		// keep system colors and the classic look in high contrast mode
		Color background;
		background.SetFromCOLORREF(GetSysColor(COLOR_WINDOW));
		Color brightColor = LimitedScaleColor(background, RGB(255, 0, 0), 0.9f);

		return {
			{ background, brightColor, { background, 1.0F }, { brightColor }, { GetBestContrastColor(GetSysColor(COLOR_WINDOW)) } },
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(revGraphUseLocalForCur ? colors.LocalBranch : colors.CurrentBranch), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.LocalBranch), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.RemoteBranch), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.Tag), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.Stash), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.BisectGood), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.BisectBad), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.BisectBad), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.NoteNode), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(RGB(0xEC, 0x48, 0x99), true)),
			COLORLINE(CTheme::Instance().GetThemeColor(colors.GetColor(colors.OtherRef), true)),
		};
	}

	const bool dark = CTheme::Instance().IsDarkTheme();
	const COLORREF bkColor = dark ? CTheme::darkBkColor : GetSysColor(COLOR_WINDOW);

	// plain commits: neutral card
	const NodeColors commit = {
		dark ? RGB(0x4B, 0x4B, 0x4B) : RGB(0xD1, 0xD5, 0xDB),
		dark ? RGB(0x2B, 0x2B, 0x2B) : RGB(0xF9, 0xFA, 0xFB),
		dark ? RGB(0xDD, 0xDD, 0xDD) : RGB(0x1F, 0x29, 0x37)
	};
	const NodeColors currentBranch = GetNodeColors(colors.GetColor(revGraphUseLocalForCur ? colors.LocalBranch : colors.CurrentBranch), bkColor, dark, !revGraphUseLocalForCur);
	const NodeColors localBranch = GetNodeColors(colors.GetColor(colors.LocalBranch), bkColor, dark, false);
	const NodeColors remoteBranch = GetNodeColors(colors.GetColor(colors.RemoteBranch), bkColor, dark, false);
	const NodeColors tag = GetNodeColors(colors.GetColor(colors.Tag), bkColor, dark, false);
	const NodeColors stash = GetNodeColors(colors.GetColor(colors.Stash), bkColor, dark, false);
	const NodeColors bisectGood = GetNodeColors(colors.GetColor(colors.BisectGood), bkColor, dark, false);
	const NodeColors bisectBad = GetNodeColors(colors.GetColor(colors.BisectBad), bkColor, dark, false);
	const NodeColors bisectSkip = GetNodeColors(colors.GetColor(colors.BisectSkip), bkColor, dark, false);
	const NodeColors notes = GetNodeColors(colors.GetColor(colors.NoteNode), bkColor, dark, false);
	const NodeColors superProject = GetNodeColors(RGB(0xEC, 0x48, 0x99), bkColor, dark, false);
	const NodeColors other = GetNodeColors(colors.GetColor(colors.OtherRef), bkColor, dark, false);

	return {
		MODERNLINE(commit, penWidth),
		MODERNLINE(currentBranch, penWidth),
		MODERNLINE(localBranch, penWidth),
		MODERNLINE(remoteBranch, penWidth),
		MODERNLINE(tag, penWidth),
		MODERNLINE(stash, penWidth),
		MODERNLINE(bisectGood, penWidth),
		MODERNLINE(bisectBad, penWidth),
		MODERNLINE(bisectSkip, penWidth),
		MODERNLINE(notes, penWidth),
		MODERNLINE(superProject, penWidth),
		MODERNLINE(other, penWidth),
	};
}

void CRevisionGraphWnd::DrawNode(GraphicsDevice& graphics, AllColorsAndBrushes& colorsAndBrushes, ColorsAndBrushes* colors, const Gdiplus::Font& font, const CString& fontname, double height, const RectF& noderect, const CString& shortname, size_t line, size_t lines) const
{
	RectF rect;
	rect.X = noderect.X;
	rect.Y = static_cast<REAL>(noderect.Y + height * line);
	rect.Width = noderect.Width;
	rect.Height = static_cast<REAL>(height);

	int mask = (line == 0) ? ROUND_UP : 0;
	mask |= (line == lines - 1) ? ROUND_DOWN : 0;
	DrawRoundedRect(graphics, colors->background, 1, &colors->pen, colors->brightColor, &colors->brush, rect, mask);

	if (graphics.graphics)
	{
		graphics.graphics->DrawString(shortname, shortname.GetLength(),
									  &font,
									  Gdiplus::PointF(static_cast<REAL>(noderect.X + this->GetLeftRightMargin() * m_fZoomFactor),
													  static_cast<REAL>(noderect.Y + this->GetTopBottomMargin() * m_fZoomFactor + height * line)),
									  &colors->textBrush);
	}
	else if (graphics.pSVG)
		graphics.pSVG->Text(static_cast<int>(noderect.X + this->GetLeftRightMargin() * m_fZoomFactor),
							static_cast<int>(noderect.Y + this->GetTopBottomMargin() * m_fZoomFactor + height * line + m_nFontSize),
							CUnicodeUtils::GetUTF8(fontname), m_nFontSize,
							false, false, static_cast<ARGB>(Color::Black), CUnicodeUtils::GetUTF8(shortname));
	else if (graphics.pGraphviz)
	{
		if (lines == 1)
			graphics.pGraphviz->DrawNode(L'g' + shortname, shortname, fontname, m_nFontSize, colorsAndBrushes.Commits.background, colorsAndBrushes.Commits.brightColor, static_cast<int>(noderect.Height));
		else
			graphics.pGraphviz->DrawTableNode(shortname, colors->brightColor);
	}
}

void CRevisionGraphWnd::DrawTexts (GraphicsDevice& graphics, const CRect& /*logRect*/, const CSize& offset)
{
	if (m_nFontSize <= 0)
		return;

	// iterate over all visible nodes

	if (graphics.pDC)
		graphics.pDC->SetTextAlign (TA_CENTER | TA_TOP);

	CString fontname = CAppUtils::GetLogFontName();

	Gdiplus::Font font(fontname, static_cast<REAL>(m_nFontSize), FontStyleRegular);
	const float nodePenWidth = 1.25f * m_fZoomFactor * CDPIAware::Instance().ScaleFactorX(GetSafeHwnd());
	auto colorsAndBrushes = SetupColorsAndBrushes(m_Colors, static_cast<Gdiplus::REAL>(nodePenWidth < 1.0f ? 1.0f : nodePenWidth));

	for (auto v : m_Graph.nodes)
	{
		// get node and position
		RectF noderect (GetNodeRect (v, offset));

		// draw the revision text
		const CGitHash& hash = m_logEntries[v->index()];

		auto refsIt = m_HashMap.find(hash);
		bool hasRefs = refsIt != m_HashMap.end();

		size_t lines = (hasRefs ? refsIt->second.size() : 1);
		if (m_submoduleInfo.AnyMatches(hash))
			++lines;
		double height = noderect.Height / lines;
		size_t line = 0;

		if (lines >= 1 && graphics.pGraphviz)
		{
			CString id = L'g' + hash.ToString(g_Git.GetShortHASHLength());
			graphics.pGraphviz->BeginDrawTableNode(id, fontname, m_nFontSize, static_cast<int>(noderect.Height));
		}

		const auto fnDrawSuperRepoHash = [&](const CGitHash& superRepoHash, const CString& label) {
			if (hash != superRepoHash)
				return;

			DrawNode(graphics, colorsAndBrushes, &colorsAndBrushes.SuperProjectPointer, font, fontname, height, noderect, label, line, lines);
			++line;
		};
		fnDrawSuperRepoHash(m_submoduleInfo.superProjectHash, L"super-project-pointer");
		fnDrawSuperRepoHash(m_submoduleInfo.mergeconflictMineHash, m_submoduleInfo.mineLabel);
		fnDrawSuperRepoHash(m_submoduleInfo.mergeconflictTheirsHash, m_submoduleInfo.theirsLabel);

		if (!hasRefs)
		{
			CString shortHash = hash.ToString(g_Git.GetShortHASHLength());
			DrawNode(graphics, colorsAndBrushes, &colorsAndBrushes.Commits, font, fontname, height, noderect, shortHash, line, lines);
		}
		else
		{
			for (const auto& ref : refsIt->second)
			{
				auto colors = &colorsAndBrushes.Other;

				CGit::REF_TYPE refType;
				CString shortname = CGit::GetShortName(ref, &refType);
				switch (refType)
				{
				case CGit::REF_TYPE::LOCAL_BRANCH:
					if (shortname == m_CurrentBranch)
						colors = &colorsAndBrushes.CurrentBranch;
					else
						colors = &colorsAndBrushes.LocalBranch;
					break;
				case CGit::REF_TYPE::REMOTE_BRANCH:
					colors = &colorsAndBrushes.RemoteBranch;
					break;
				case CGit::REF_TYPE::ANNOTATED_TAG:
				case CGit::REF_TYPE::TAG:
					colors = &colorsAndBrushes.Tag;
					break;
				case CGit::REF_TYPE::STASH:
					colors = &colorsAndBrushes.Stash;
					break;
				case CGit::REF_TYPE::BISECT_GOOD:
					colors = &colorsAndBrushes.BisectGood;
					break;
				case CGit::REF_TYPE::BISECT_BAD:
					colors = &colorsAndBrushes.BisectBad;
					break;
				case CGit::REF_TYPE::BISECT_SKIP:
					colors = &colorsAndBrushes.BisectSkip;
					break;
				case CGit::REF_TYPE::NOTES:
					colors = &colorsAndBrushes.Notes;
					break;
				}

				DrawNode(graphics, colorsAndBrushes, colors, font, fontname, height, noderect, shortname, line, lines);

				++line;
			}
		}

		if (lines >= 1 && graphics.pGraphviz)
			graphics.pGraphviz->EndDrawTableNode();

		const bool highContrast = CTheme::Instance().IsHighContrastMode();
		if ((m_SelectedEntry1 == v))
			DrawMarker(graphics, noderect, mpLeft, 0, highContrast ? GetColorFromSysColor(COLOR_HIGHLIGHT) : Color(0x3B, 0x82, 0xF6), 1);

		if ((m_SelectedEntry2 == v))
			DrawMarker(graphics, noderect, mpLeft, 0, highContrast ? Color(136, 0, 21) : Color(0xEF, 0x44, 0x44), 2);
	}
}

void CRevisionGraphWnd::DrawGraph(GraphicsDevice& graphics, const CRect& rect, int nVScrollPos, int nHScrollPos, bool bDirectDraw)
{
	CMemDC* memDC = nullptr;
	if (graphics.pDC)
	{
		if (!bDirectDraw)
		{
			memDC = new CMemDC (*graphics.pDC, rect);
			graphics.pDC = &memDC->GetDC();
		}

		if (CTheme::Instance().IsDarkTheme() && !CTheme::Instance().IsHighContrastMode())
			graphics.pDC->FillSolidRect(rect, CTheme::darkBkColor);
		else
			graphics.pDC->FillSolidRect(rect, CTheme::Instance().GetThemeColor(GetSysColor(COLOR_WINDOW)));
		graphics.pDC->SetBkMode(TRANSPARENT);
	}

	// transform visible

	CSize offset (nHScrollPos, nVScrollPos);
	CRect logRect ( static_cast<int>(offset.cx / m_fZoomFactor)-1
					, static_cast<int>(offset.cy / m_fZoomFactor)-1
					, static_cast<int>((rect.Width() + offset.cx) / m_fZoomFactor) + 1
					, static_cast<int>((rect.Height() + offset.cy) / m_fZoomFactor) + 1);

	// draw the different components

	if (graphics.pDC)
	{
		Graphics* gcs = Graphics::FromHDC(*graphics.pDC);
		graphics.graphics = gcs;
		gcs->SetPageUnit (UnitPixel);
		gcs->SetInterpolationMode (InterpolationModeHighQualityBicubic);
		gcs->SetSmoothingMode(SmoothingModeAntiAlias);
		gcs->SetClip(RectF(Gdiplus::REAL(rect.left), Gdiplus::REAL(rect.top), Gdiplus::REAL(rect.Width()), Gdiplus::REAL(rect.Height())));
	}

	Bitmap glyphs (AfxGetResourceHandle(), MAKEINTRESOURCE(IDR_REVGRAPHGLYPHS));

	DrawTexts (graphics, logRect, offset);
	DrawConnections (graphics, logRect, offset);

	// draw preview
	if ((!bDirectDraw)&&(m_Preview.GetSafeHandle())&&(m_bShowOverview)&&(graphics.pDC))
	{
		// draw the overview image rectangle in the top right corner
		CMyMemDC memDC2(graphics.pDC, true);
		memDC2.SetWindowOrg(0, 0);
		CBitmap* oldhbm = memDC2.SelectObject(&m_Preview);
		graphics.pDC->BitBlt(rect.Width()-m_previewWidth, rect.Height() -  m_previewHeight, m_previewWidth, m_previewHeight,
			&memDC2, 0, 0, SRCCOPY);
		memDC2.SelectObject(oldhbm);
		// draw the border for the overview rectangle
		m_OverviewRect.left = rect.Width()-m_previewWidth;
		m_OverviewRect.top = rect.Height()-  m_previewHeight;
		m_OverviewRect.right = rect.Width();
		m_OverviewRect.bottom = rect.Height();
		graphics.pDC->DrawEdge(&m_OverviewRect, EDGE_BUMP, BF_RECT);
		// now draw a rectangle where the current view is located in the overview

		LONG width = static_cast<long>(rect.Width() * m_previewZoom / m_fZoomFactor);
		LONG height = static_cast<long>(rect.Height() * m_previewZoom / m_fZoomFactor);
		LONG xpos = static_cast<long>(nHScrollPos * m_previewZoom / m_fZoomFactor);
		LONG ypos = static_cast<long>(nVScrollPos * m_previewZoom / m_fZoomFactor);
		RECT tempRect;
		tempRect.left = rect.Width()-m_previewWidth+xpos;
		tempRect.top = rect.Height() - m_previewHeight + ypos;
		tempRect.right = tempRect.left + width;
		tempRect.bottom = tempRect.top + height;
		// make sure the position rect is not bigger than the preview window itself
		::IntersectRect(&m_OverviewPosRect, &m_OverviewRect, &tempRect);

		RectF rect2 (static_cast<float>(m_OverviewPosRect.left), static_cast<float>(m_OverviewPosRect.top),
						static_cast<float>(m_OverviewPosRect.Width()), static_cast<float>(m_OverviewPosRect.Height()));
		if (graphics.graphics)
		{
			SolidBrush brush (Color (64, 0, 0, 0));
			graphics.graphics->FillRectangle (&brush, rect2);
			graphics.pDC->DrawEdge(&m_OverviewPosRect, EDGE_BUMP, BF_RECT);
		}
	}

	// flush changes to screen

	delete graphics.graphics;
	delete memDC;
}

void CRevisionGraphWnd::MeasureTextLength(GraphicsDevice& graphics, Gdiplus::Font& font, const CString& text, int& xmax, int& ymax) const
{
	RectF rect;
	graphics.graphics->MeasureString(text, text.GetLength(), &font, Gdiplus::PointF(0, 0), &rect);
	if (rect.Width > xmax)
		xmax = static_cast<int>(rect.Width);
	if (rect.Height > ymax)
		ymax = static_cast<int>(rect.Height);
}

void CRevisionGraphWnd::SetNodeRect(GraphicsDevice& graphics, Gdiplus::Font& font, const Rect& commitString, ogdf::node* pnode, const CGitHash& rev)
{
	int xmax = commitString.Width;
	int ymax = commitString.Height;
	int lines = 1;
	if (auto it = m_HashMap.find(rev); it != m_HashMap.end())
	{
		lines = static_cast<int>((*it).second.size());
		if (graphics.graphics)
			std::for_each((*it).second.cbegin(), (*it).second.cend(), [&](const auto& refName) { MeasureTextLength(graphics, font, CGit::GetShortName(refName, nullptr), xmax, ymax); });
	}
	const auto fnMeasureSuperRepoText = [&](const CGitHash& superRepoHash, const CString& label) {
		if (rev != superRepoHash)
			return;

		if (graphics.graphics)
			MeasureTextLength(graphics, font, label, xmax, ymax);
		++lines;
	};
	fnMeasureSuperRepoText(m_submoduleInfo.superProjectHash, L"super-project-pointer");
	fnMeasureSuperRepoText(m_submoduleInfo.mergeconflictMineHash, m_submoduleInfo.mineLabel);
	fnMeasureSuperRepoText(m_submoduleInfo.mergeconflictTheirsHash, m_submoduleInfo.theirsLabel);
	m_GraphAttr.width(*pnode) = GetLeftRightMargin() * 2 + xmax;
	m_GraphAttr.height(*pnode) = (GetTopBottomMargin() * 2 + ymax) * lines;
}
