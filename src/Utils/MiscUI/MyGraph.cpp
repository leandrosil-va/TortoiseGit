// MyGraph.cpp

#include "stdafx.h"
#include "MyGraph.h"
#include "BufferDC.h"
#include "Theme.h"
#include "DPIAware.h"

#include <cmath>
#define _USE_MATH_DEFINES
#include <math.h>   // for M_PI
#include <memory>
#include <vector>

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif


/////////////////////////////////////////////////////////////////////////////
// This macro can be called at the beginning and ending of every
// method.  It is identical to saying "ASSERT_VALID(); ASSERT_KINDOF();"
// but is written like this so that VALIDATE can be a macro.  It is useful
// as an "early warning" that something has gone wrong with "this" object.
#ifndef VALIDATE
	#ifdef _DEBUG
		#define VALIDATE		::AfxAssertValidObject(this, __FILE__ , __LINE__ ); \
									  _ASSERTE(IsKindOf(GetRuntimeClass()));
	#else
		#define VALIDATE
	#endif
#endif


/////////////////////////////////////////////////////////////////////////////
// Constants.

#define TICK_PIXELS								  4			// Size of tick marks.
#define GAP_PIXELS								  6			// Better if an even value.
#define LEGEND_COLOR_BAR_WIDTH_PIXELS			 50			// Width of color bar.
#define LEGEND_COLOR_BAR_GAP_PIXELS				  1			// Space between color bars.
#define Y_AXIS_TICK_COUNT_TARGET				  5			// How many ticks should be there on the y axis.
#define MIN_FONT_SIZE							 70			// The minimum font-size in pt*10.
#define LEGEND_VISIBILITY_THRESHOLD				300			// The width of the graph in pixels when the legend gets hidden.

#define INTERSERIES_PERCENT_USED				0.85		// How much of the graph is
															// used for bars/pies (the
															// rest is for inter-series
															// spacing).

#define TITLE_DIVISOR							 5			// Scale font to graph width.
#define LEGEND_DIVISOR							 8			// Scale font to graph height.
#define Y_AXIS_LABEL_DIVISOR					 6			// Scale font to graph height.

/////////////////////////////////////////////////////////////////////////////
// MyGraphSeries

// Constructor.
MyGraphSeries::MyGraphSeries(const CString& sLabel /* = "" */ )
	: m_sLabel(sLabel)
{
}

// Destructor.
/* virtual */ MyGraphSeries::~MyGraphSeries()
{
	for (int nGroup = 0; nGroup < m_oaRegions.GetSize(); ++nGroup) {
		delete m_oaRegions.GetAt(nGroup);
	}
}

//
void MyGraphSeries::SetLabel(const CString& sLabel)
{
	VALIDATE;

	m_sLabel = sLabel;
}

//
void MyGraphSeries::SetData(int nGroup, int nValue)
{
	VALIDATE;
	_ASSERTE(0 <= nGroup);

	m_dwaValues.SetAtGrow(nGroup, nValue);
}

//
void MyGraphSeries::SetTipRegion(int nGroup, const CRect& rc)
{
	VALIDATE;

	auto prgnNew = std::make_unique<CRgn>();
	ASSERT_VALID(prgnNew.get());

	VERIFY(prgnNew->CreateRectRgnIndirect(rc));
	SetTipRegion(nGroup, prgnNew.release());
}

//
void MyGraphSeries::SetTipRegion(int nGroup, CRgn* prgn)
{
	VALIDATE;
	_ASSERTE(0 <= nGroup);
	ASSERT_VALID(prgn);

	// If there is an existing region, delete it.
	CRgn* prgnOld = nullptr;

	if (nGroup < m_oaRegions.GetSize())
	{
		prgnOld = m_oaRegions.GetAt(nGroup);
		ASSERT_NULL_OR_POINTER(prgnOld, CRgn);
	}

	delete prgnOld;
	prgnOld = nullptr;

	// Add the new region.
	m_oaRegions.SetAtGrow(nGroup, prgn);

	_ASSERTE(m_oaRegions.GetSize() <= m_dwaValues.GetSize());
}

//
CString MyGraphSeries::GetLabel() const
{
	VALIDATE;

	return m_sLabel;
}

//
int MyGraphSeries::GetData(int nGroup) const
{
	VALIDATE;
	_ASSERTE(0 <= nGroup);
	_ASSERTE(m_dwaValues.GetSize() > nGroup);

	return m_dwaValues[nGroup];
}

// Returns the largest data value in this series.
int MyGraphSeries::GetMaxDataValue(bool bStackedGraph) const
{
	VALIDATE;

	int nMax(0);

	for (int nGroup = 0; nGroup < m_dwaValues.GetSize(); ++nGroup) {
		if(!bStackedGraph){
			nMax = max(nMax, static_cast<int> (m_dwaValues.GetAt(nGroup)));
		}
		else{
			nMax += static_cast<int> (m_dwaValues.GetAt(nGroup));
		}
	}

	return nMax;
}

// Returns the average data value in this series.
int MyGraphSeries::GetAverageDataValue() const
{
	VALIDATE;

	int nTotal = 0;

	for (int nGroup = 0; nGroup < m_dwaValues.GetSize(); ++nGroup) {
		nTotal += static_cast<int>(m_dwaValues.GetAt(nGroup));
	}

	if (m_dwaValues.IsEmpty())
		return 0;

	return nTotal / static_cast<int>(m_dwaValues.GetSize());
}

// Returns the number of data points that are not zero.
int MyGraphSeries::GetNonZeroElementCount() const
{
	VALIDATE;

	int nCount(0);

	for (int nGroup = 0; nGroup < m_dwaValues.GetSize(); ++nGroup) {
		if (m_dwaValues.GetAt(nGroup)) {
			++nCount;
		}
	}

	return nCount;
}

// Returns the sum of the data points for this series.
int MyGraphSeries::GetDataTotal() const
{
	VALIDATE;

	int nTotal(0);

	for (int nGroup = 0; nGroup < m_dwaValues.GetSize(); ++nGroup) {
		nTotal += m_dwaValues.GetAt(nGroup);
	}

	return nTotal;
}

// Returns which group (if any) the sent point lies within in this series.
int MyGraphSeries::HitTest(const CPoint& pt, int searchStart = 0) const
{
	VALIDATE;

	for (int nGroup = searchStart; nGroup < m_oaRegions.GetSize(); ++nGroup) {
		CRgn* prgnData = m_oaRegions.GetAt(nGroup);
		ASSERT_NULL_OR_POINTER(prgnData, CRgn);

		if (prgnData  &&  prgnData->PtInRegion(pt)) {
			return nGroup;
		}
	}

	return -1;
}

// Get the series portion of the tip for this group in this series.
CString MyGraphSeries::GetTipText(int nGroup, const CString &unitString) const
{
	VALIDATE;
	_ASSERTE(0 <= nGroup);
	_ASSERTE(m_oaRegions.GetSize() <= m_dwaValues.GetSize());

	CString sTip;

	sTip.Format(L"%d %s (%d%%)", m_dwaValues.GetAt(nGroup),
		static_cast<LPCWSTR>(unitString),
		GetDataTotal() ? static_cast<int>(100.0 * static_cast<double>(m_dwaValues.GetAt(nGroup)) / static_cast<double>(GetDataTotal())) : 0);

	return sTip;
}


/////////////////////////////////////////////////////////////////////////////
// MyGraph

// Constructor.
MyGraph::MyGraph(GraphType eGraphType /* = MyGraph::Pie */ , bool bStackedGraph /* = false */)
	: m_nXAxisWidth(0)
	, m_nYAxisHeight(0)
	, m_nAxisLabelHeight(0)
	, m_nAxisTickLabelHeight(0)
	, m_eGraphType(eGraphType)
	, m_bStackedGraph(bStackedGraph)
{
	m_ptOrigin.x = m_ptOrigin.y = 0;
	m_rcGraph.SetRectEmpty();
	m_rcLegend.SetRectEmpty();
	m_rcTitle.SetRectEmpty();
}

// Destructor.
/* virtual */ MyGraph::~MyGraph()
{
}

BEGIN_MESSAGE_MAP(MyGraph, CStatic)
	//{{AFX_MSG_MAP(MyGraph)
	ON_WM_PAINT()
	ON_WM_SIZE()
	//}}AFX_MSG_MAP
	ON_NOTIFY_EX_RANGE(TTN_NEEDTEXTW, 0, 0xFFFF, OnNeedText)
	ON_NOTIFY_EX_RANGE(TTN_NEEDTEXTA, 0, 0xFFFF, OnNeedText)
END_MESSAGE_MAP()

// Called by the framework to allow other necessary sub classing to occur
// before the window is sub classed.
void MyGraph::PreSubclassWindow()
{
	VALIDATE;

	CStatic::PreSubclassWindow();

	VERIFY(EnableToolTips(true));
}


/////////////////////////////////////////////////////////////////////////////
// MyGraph message handlers

// Handle the tooltip messages.  Returns true to mean message was handled.
BOOL MyGraph::OnNeedText(UINT /*uiId*/, NMHDR* pNMHDR, LRESULT* pResult)
{
	_ASSERTE(pNMHDR  &&  "Bad parameter passed");
	_ASSERTE(pResult  &&  "Bad parameter passed");

	bool bReturn(false);
	UINT_PTR uiID(pNMHDR->idFrom);

	// Notification in NT from automatically created tooltip.
	if (0U != uiID) {
		bReturn = true;

		// Need to handle both ANSI and UNICODE versions of the message.
		TOOLTIPTEXTA* pTTTA = reinterpret_cast<TOOLTIPTEXTA*> (pNMHDR);
		ASSERT_POINTER(pTTTA, TOOLTIPTEXTA);

		TOOLTIPTEXTW* pTTTW = reinterpret_cast<TOOLTIPTEXTW*> (pNMHDR);
		ASSERT_POINTER(pTTTW, TOOLTIPTEXTW);

		CString sTipText(GetTipText());

#ifndef _UNICODE
		if (TTN_NEEDTEXTA == pNMHDR->code) {
			lstrcpyn(pTTTA->szText, sTipText, _countof(pTTTA->szText) - 1);
		}
		else {
			_mbstowcsz(pTTTW->szText, sTipText, _countof(pTTTA->szText));
		}
#else
		if (pNMHDR->code == TTN_NEEDTEXTA) {
			_wcstombsz(pTTTA->szText, sTipText, _countof(pTTTA->szText));
		}
		else {
			lstrcpyn(pTTTW->szText, sTipText, _countof(pTTTA->szText) - 1);
		}
#endif

		*pResult = 0;
	}

	return bReturn;
}

// The framework calls this member function to determine whether a point is in
// the bounding rectangle of the specified tool.
INT_PTR MyGraph::OnToolHitTest(CPoint point, TOOLINFO* pTI) const
{
	_ASSERTE(pTI  &&  "Bad parameter passed");

	// This works around the problem of the tip remaining visible when you move
	// the mouse to various positions over this control.
	INT_PTR nReturn(0);
	static bool bTipPopped(false);
	static CPoint ptPrev(-1,-1);

	if (point != ptPrev) {
		ptPrev = point;

		if (bTipPopped) {
			bTipPopped = false;
			nReturn = -1;
		}
		else {
			::Sleep(50);
			bTipPopped = true;

			pTI->hwnd = m_hWnd;
			pTI->uId = reinterpret_cast<UINT_PTR>(m_hWnd);
			pTI->lpszText = LPSTR_TEXTCALLBACK;

			CRect rcWnd;
			GetClientRect(&rcWnd);
			pTI->rect = rcWnd;
			nReturn = 1;
		}
	}
	else {
		nReturn = 1;
	}

	MyGraph::SpinTheMessageLoop();

	return nReturn;
}

// Build the tip text for the part of the graph that the mouse is currently
// over.
CString MyGraph::GetTipText() const
{
	VALIDATE;

	CString sTip;

	// Get the position of the mouse.
	CPoint pt;
	VERIFY(::GetCursorPos(&pt));
	ScreenToClient(&pt);

	// Ask each part of the graph to check and see if the mouse is over it.
	if (m_rcLegend.PtInRect(pt)) {
		sTip = L"Legend";
	}
	else if (m_rcTitle.PtInRect(pt)) {
		sTip = L"Title";
	}
	else {
		int maxXAxis = m_ptOrigin.x + (m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2));
		if (pt.x >= m_ptOrigin.x && pt.x <= maxXAxis) {
			int average = GetAverageDataValue();
			int nMaxDataValue = max(GetMaxDataValue(), 1);
			double barTop = m_ptOrigin.y - static_cast<double>(m_nYAxisHeight) * (average / static_cast<double>(nMaxDataValue));
			if (pt.y >= barTop - 2 && pt.y <= barTop + 2) {
				sTip.Format(L"Average: %d %s (%d%%)", average, static_cast<LPCWSTR>(m_sYAxisLabel), nMaxDataValue ? (100 * average / nMaxDataValue) : 0);
				return sTip;
			}
		}

		POSITION pos(m_olMyGraphSeries.GetHeadPosition());

		while (pos && sTip.IsEmpty()) {
			MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
			ASSERT_VALID(pSeries);

			int nGroup(0);
			do{
				nGroup = pSeries->HitTest(pt,nGroup);

				if (-1 != nGroup) {
					if (!sTip.IsEmpty())
						sTip += L", ";
					sTip += m_saLegendLabels.GetAt(nGroup) + L": ";
					sTip += pSeries->GetTipText(nGroup, m_sYAxisLabel);
					nGroup++;
				}
			}while(-1 != nGroup);
		}
	}

	return sTip;
}

// Handle WM_PAINT.
void MyGraph::OnPaint()
{
	VALIDATE;

	CBufferDC dc(this);
	DrawGraph(dc);
}

// Handle WM_SIZE.
void MyGraph::OnSize(UINT nType, int cx, int cy)
{
	VALIDATE;

	CStatic::OnSize(nType, cx, cy);

	Invalidate();
}

// Change the type of the graph; the caller should call Invalidate() on this
// window to make the effect of this change visible.
void MyGraph::SetGraphType(GraphType e, bool bStackedGraph)
{
	VALIDATE;

	m_eGraphType = e;
	m_bStackedGraph = bStackedGraph;
}

// Calculate the current max legend label length in pixels.
int MyGraph::GetMaxLegendLabelLength(CDC& dc) const
{
	VALIDATE;
	ASSERT_VALID(&dc);

	CString sMax;
	int nMaxChars(-1);
	CSize siz(-1,-1);

	// First get max number of characters.
	for (int nGroup = 0; nGroup < m_saLegendLabels.GetSize(); ++nGroup) {
		int nLabelLength(m_saLegendLabels.GetAt(nGroup).GetLength());

		if (nMaxChars < nLabelLength) {
			nMaxChars = nLabelLength;
			sMax = m_saLegendLabels.GetAt(nGroup);
		}
	}

	// Now calculate the pixels.
	siz = dc.GetTextExtent(sMax);

	_ASSERTE(-1 < siz.cx);

	return siz.cx;
}

// Returns the largest number of data points in any series.
int MyGraph::GetMaxSeriesSize() const
{
	VALIDATE;

	int nMax(0);
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		nMax = max(nMax, static_cast<int>(pSeries->m_dwaValues.GetSize()));
	}

	return nMax;
}

// Returns the largest number of non-zero data points in any series.
int MyGraph::GetMaxNonZeroSeriesSize() const
{
	VALIDATE;

	int nMax(0);
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		nMax = max(nMax, pSeries->GetNonZeroElementCount());
	}

	return nMax;
}

// Get the largest data value in all series.
int MyGraph::GetMaxDataValue() const
{
	VALIDATE;

	int nMax(0);
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		nMax = max(nMax, pSeries->GetMaxDataValue(m_bStackedGraph));
	}

	return nMax;
}

// Get the average data value in all series.
int MyGraph::GetAverageDataValue() const
{
	VALIDATE;

	int nTotal = 0, nCount = 0;
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		nTotal += pSeries->GetAverageDataValue();
		++nCount;
	}

	if (nCount == 0)
		return 0;

	return nTotal / nCount;
}

// How many series are populated?
int MyGraph::GetNonZeroSeriesCount() const
{
	VALIDATE;

	int nCount(0);
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		if (0 < pSeries->GetNonZeroElementCount()) {
			++nCount;
		}
	}

	return nCount ? nCount : 1;
}

// Returns the group number for the sent label; -1 if not found.
int MyGraph::LookupLabel(const CString& sLabel) const
{
	VALIDATE;
	_ASSERTE(! sLabel.IsEmpty());

	for (int nGroup = 0; nGroup < m_saLegendLabels.GetSize(); ++nGroup) {
		if (0 == sLabel.CompareNoCase(m_saLegendLabels.GetAt(nGroup))) {
			return nGroup;
		}
	}

	return -1;
}

void MyGraph::Clear()
{
	m_dwaColors.RemoveAll();
	m_saLegendLabels.RemoveAll();
	m_olMyGraphSeries.RemoveAll();
}

//
void MyGraph::AddSeries(MyGraphSeries& rMyGraphSeries)
{
	VALIDATE;
	ASSERT_VALID(&rMyGraphSeries);
	_ASSERTE(m_saLegendLabels.GetSize() == rMyGraphSeries.m_dwaValues.GetSize());

	m_olMyGraphSeries.AddTail(&rMyGraphSeries);
}

//
void MyGraph::SetXAxisLabel(const CString& sLabel)
{
	VALIDATE;
	_ASSERTE(! sLabel.IsEmpty());

	m_sXAxisLabel = sLabel;
}

//
void MyGraph::SetYAxisLabel(const CString& sLabel)
{
	VALIDATE;
	_ASSERTE(! sLabel.IsEmpty());

	m_sYAxisLabel = sLabel;
}

// Returns the group number added.  Also, makes sure that all the series have
// this many elements.
int MyGraph::AppendGroup(const CString& sLabel)
{
	VALIDATE;

	// Add the group.
	int nGroup(static_cast<int>(m_saLegendLabels.GetSize()));
	SetLegend(nGroup, sLabel);

	// Make sure that all series have this element.
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		if (nGroup >= pSeries->m_dwaValues.GetSize()) {
			pSeries->m_dwaValues.SetAtGrow(nGroup, 0);
		}
	}

	return nGroup;
}

// Set this value to the legend.
void MyGraph::SetLegend(int nGroup, const CString& sLabel)
{
	VALIDATE;
	_ASSERTE(0 <= nGroup);

	m_saLegendLabels.SetAtGrow(nGroup, sLabel);
}

//
void MyGraph::SetGraphTitle(const CString& sTitle)
{
	VALIDATE;
	_ASSERTE(! sTitle.IsEmpty());

	m_sTitle = sTitle;
}

/////////////////////////////////////////////////////////////////////////////
// Modern look helpers.

// Shared series palette: vibrant and readable on light and dark backgrounds.
static const COLORREF s_seriesPalette[] = {
	RGB(0x3B, 0x82, 0xF6), // blue
	RGB(0x10, 0xB9, 0x81), // emerald
	RGB(0xF5, 0x9E, 0x0B), // amber
	RGB(0xEF, 0x44, 0x44), // red
	RGB(0x8B, 0x5C, 0xF6), // violet
	RGB(0xEC, 0x48, 0x99), // pink
	RGB(0x14, 0xB8, 0xA6), // teal
	RGB(0xF9, 0x73, 0x16), // orange
};

static const wchar_t s_graphFontFace[] = L"Segoe UI";

static bool IsGraphHighContrast()
{
	return CTheme::Instance().IsHighContrastMode();
}

static COLORREF GetGraphBkColor()
{
	return CTheme::Instance().IsDarkTheme() ? CTheme::darkBkColor : GetSysColor(COLOR_WINDOW);
}

static COLORREF GetGraphTextColor()
{
	if (IsGraphHighContrast())
		return GetSysColor(COLOR_WINDOWTEXT);
	return CTheme::Instance().IsDarkTheme() ? CTheme::darkTextColor : RGB(0x1F, 0x29, 0x37);
}

static COLORREF GetGraphMutedColor()
{
	if (IsGraphHighContrast())
		return GetSysColor(COLOR_WINDOWTEXT);
	return CTheme::Instance().IsDarkTheme() ? RGB(0x9C, 0xA3, 0xAF) : RGB(0x6B, 0x72, 0x80);
}

static COLORREF GetGraphGridColor()
{
	if (IsGraphHighContrast())
		return GetSysColor(COLOR_GRAYTEXT);
	return CTheme::Instance().IsDarkTheme() ? RGB(0x3A, 0x3A, 0x3A) : RGB(0xE5, 0xE7, 0xEB);
}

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

static Gdiplus::Color ToGdiColor(COLORREF col, BYTE alpha = 255)
{
	return Gdiplus::Color(alpha, GetRValue(col), GetGValue(col), GetBValue(col));
}

// rectangle with rounded top corners (used for bars)
static void AddTopRoundedRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rc, Gdiplus::REAL radius)
{
	if (radius > rc.Width / 2)
		radius = rc.Width / 2;
	if (radius > rc.Height)
		radius = rc.Height;
	if (radius < 0.5f)
	{
		path.AddRectangle(rc);
		return;
	}
	const Gdiplus::REAL diameter = radius * 2;
	path.AddArc(rc.X, rc.Y, diameter, diameter, 180.0f, 90.0f);
	path.AddArc(rc.GetRight() - diameter, rc.Y, diameter, diameter, 270.0f, 90.0f);
	path.AddLine(rc.GetRight(), rc.GetBottom(), rc.X, rc.GetBottom());
	path.CloseFigure();
}

//
void MyGraph::DrawGraph(CDC& dc)
{
	VALIDATE;
	ASSERT_VALID(&dc);

	if (GetMaxSeriesSize()) {
		dc.SetBkMode(TRANSPARENT);

		DWORD backgroundColor = GetGraphBkColor();
		dc.SetTextColor(GetGraphTextColor());
		auto themePen = CreatePen(PS_SOLID, 1, GetGraphGridColor());
		auto themeBrush = CreateSolidBrush(backgroundColor);
		auto oldThemePen = dc.SelectObject(themePen);
		auto oldThemeBrush = dc.SelectObject(themeBrush);

		if (IsGraphHighContrast()) {
			// Populate the colors as a group of evenly spaced colors of maximum
			// saturation.
			int nColorsDelta(240 / GetMaxSeriesSize());

			int baseColorL = 120;
			int diffColorL = 60;
			for (WORD nGroup = 0; nGroup < GetMaxSeriesSize(); ++nGroup) {
				WORD colorH = static_cast<WORD>(nColorsDelta * nGroup);
				WORD colorL = static_cast<WORD>(baseColorL + (diffColorL * (nGroup % 2)));
				WORD colorS = static_cast<WORD>(180) + (30 * ((1 - nGroup % 2) * (nGroup % 3)));
				COLORREF cr(MyGraph::HLStoRGB(colorH, colorL, colorS));	// Populate colors cleverly
				m_dwaColors.SetAtGrow(nGroup, cr);
			}
		}
		else {
			// Use the shared palette; when there are more groups than palette
			// entries, cycle through it using darker/lighter variants.
			const int nPaletteSize = static_cast<int>(_countof(s_seriesPalette));
			for (int nGroup = 0; nGroup < GetMaxSeriesSize(); ++nGroup) {
				COLORREF cr = s_seriesPalette[nGroup % nPaletteSize];
				const int nCycle = nGroup / nPaletteSize;
				if (nCycle % 3 == 1)
					cr = BlendColor(cr, RGB(0, 0, 0), 0.3f);
				else if (nCycle % 3 == 2)
					cr = BlendColor(cr, RGB(255, 255, 255), 0.35f);
				m_dwaColors.SetAtGrow(nGroup, cr);
			}
		}

		// Reduce the graphable area by the frame window and status bar.  We will
		// leave GAP_PIXELS pixels blank on all sides of the graph.  So top-left
		// side of graph is at GAP_PIXELS,GAP_PIXELS and the bottom-right side
		// of graph is at (m_rcGraph.Height() - GAP_PIXELS), (m_rcGraph.Width() -
		// GAP_PIXELS).  These settings are altered by axis labels and legends.
		CRect rcWnd;
		GetClientRect(&rcWnd);
		m_rcGraph.left = GAP_PIXELS;
		m_rcGraph.top = GAP_PIXELS;
		m_rcGraph.right = rcWnd.Width() - GAP_PIXELS;
		m_rcGraph.bottom = rcWnd.Height() - GAP_PIXELS;

		CBrush br;
		VERIFY(br.CreateSolidBrush(backgroundColor));
		dc.FillRect(rcWnd, &br);
		br.DeleteObject();

		// Draw graph title.
		DrawTitle(dc);

		// Set the axes and origin values.
		SetupAxes(dc);

		// Draw legend if there is one and there's enough space.
		if (m_saLegendLabels.GetSize() && m_rcGraph.right-m_rcGraph.left > LEGEND_VISIBILITY_THRESHOLD) {
			DrawLegend(dc);
		}
		else{
			m_rcLegend.SetRectEmpty();
		}

		// Draw axes unless it's a pie.
		if (m_eGraphType != MyGraph::GraphType::PieChart) {
			DrawAxes(dc);
		}

		// Draw series data and labels.
		switch (m_eGraphType) {
			case MyGraph::GraphType::Bar:  DrawSeriesBar(dc);  break;
			case MyGraph::GraphType::Line: if (m_bStackedGraph) DrawSeriesLineStacked(dc); else DrawSeriesLine(dc); break;
			case MyGraph::GraphType::PieChart:  DrawSeriesPie(dc);  break;
			default: _ASSERTE(! "Bad default case"); break;
		}
		dc.SelectObject(oldThemePen);
		dc.SelectObject(oldThemeBrush);
		DeleteObject(themeBrush);
		DeleteObject(themePen);
	}
}

// Draw graph title; size is proportionate to width.
void MyGraph::DrawTitle(CDC& dc)
{
	VALIDATE;
	ASSERT_VALID(&dc);

	// Create the title font (semi bold).
	LOGFONT lfTitle = { 0 };
	lfTitle.lfHeight = max(m_rcGraph.Width() / TITLE_DIVISOR, MIN_FONT_SIZE);
	lfTitle.lfWeight = FW_SEMIBOLD;
	lfTitle.lfCharSet = DEFAULT_CHARSET;
	wcscpy_s(lfTitle.lfFaceName, s_graphFontFace);
	CFont fontTitle;
	VERIFY(fontTitle.CreatePointFontIndirect(&lfTitle, &dc));
	CFont* pFontOld = dc.SelectObject(&fontTitle);
	ASSERT_VALID(pFontOld);

	// Draw the title.
	m_rcTitle.SetRect(GAP_PIXELS, GAP_PIXELS, m_rcGraph.Width() + GAP_PIXELS,
		m_rcGraph.Height() + GAP_PIXELS);

	dc.DrawText(m_sTitle, m_rcTitle, DT_CENTER | DT_NOPREFIX | DT_SINGLELINE |
		DT_TOP | DT_CALCRECT);

	m_rcTitle.right = m_rcGraph.Width() + GAP_PIXELS;

	COLORREF crOldText = dc.SetTextColor(GetGraphTextColor());
	dc.DrawText(m_sTitle, m_rcTitle, DT_CENTER | DT_NOPREFIX | DT_SINGLELINE |
		DT_TOP);
	dc.SetTextColor(crOldText);

	VERIFY(dc.SelectObject(pFontOld));
	fontTitle.DeleteObject();
}

// Set the axes and origin values.
void MyGraph::SetupAxes(CDC& dc)
{
	VALIDATE;
	ASSERT_VALID(&dc);

	// Since pie has no axis lines, set to full size minus GAP_PIXELS on each
	// side.  These are needed for legend to plot itself.
	if (MyGraph::GraphType::PieChart == m_eGraphType)
	{
		m_nXAxisWidth = m_rcGraph.Width() - (GAP_PIXELS * 2);
		m_nYAxisHeight = m_rcGraph.Height() - m_rcTitle.bottom;
		m_ptOrigin.x = GAP_PIXELS;
		m_ptOrigin.y = m_rcGraph.Height() - GAP_PIXELS;
	}
	else {
		// Bar and Line graphs.

		// Need to find out how wide the biggest Y-axis tick label is

		// Get and store height of axis label font.
		m_nAxisLabelHeight = max(m_rcGraph.Height() / Y_AXIS_LABEL_DIVISOR, MIN_FONT_SIZE);
		// Get and store height of tick label font.
		m_nAxisTickLabelHeight = max(int(m_nAxisLabelHeight*0.8), MIN_FONT_SIZE);

		CFont fontTickLabels;
		VERIFY(fontTickLabels.CreatePointFont(m_nAxisTickLabelHeight, s_graphFontFace, &dc));
		// Select font and store the old.
		CFont* pFontOld = dc.SelectObject(&fontTickLabels);
		ASSERT_VALID(pFontOld);

		// Obtain tick label dimensions.
		CString sTickLabel;
		sTickLabel.Format(L"%d", GetMaxDataValue());
		CSize sizTickLabel(dc.GetTextExtent(sTickLabel));

		// Set old font object again and delete temporary font object.
		VERIFY(dc.SelectObject(pFontOld));
		fontTickLabels.DeleteObject();

		// Determine axis specifications.
		m_ptOrigin.x = m_rcGraph.left + m_nAxisLabelHeight/10 + 2*GAP_PIXELS
			+ sizTickLabel.cx + GAP_PIXELS + TICK_PIXELS;
		m_ptOrigin.y = m_rcGraph.bottom - m_nAxisLabelHeight/10 - 2*GAP_PIXELS -
			sizTickLabel.cy - GAP_PIXELS - TICK_PIXELS;
		m_nYAxisHeight = m_ptOrigin.y - m_rcTitle.bottom - (2 * GAP_PIXELS);
		m_nXAxisWidth = (m_rcGraph.Width() - GAP_PIXELS) - m_ptOrigin.x;
	}
}

//
void MyGraph::DrawLegend(CDC& dc)
{
	VALIDATE;
	ASSERT_VALID(&dc);

	// Create the legend font.
	CFont fontLegend;
	int pointFontHeight = max(m_rcGraph.Height() / LEGEND_DIVISOR, MIN_FONT_SIZE);
	VERIFY(fontLegend.CreatePointFont(pointFontHeight, s_graphFontFace, &dc));

	// Get the height of each label.
	LOGFONT lf = { 0 };
	VERIFY(fontLegend.GetLogFont(&lf));
	// just in case the font height is invalid (zero), use min().
	int nLabelHeight = max(1l, abs(lf.lfHeight));

	// Get number of legend entries
	int nLegendEntries = max(1, GetMaxSeriesSize());

	// Calculate optimal label height = AvailableLegendHeight/AllAuthors
	// Use a buffer of (GAP_PIXELS / 2) on each side inside the legend, and in addition the same
	// gab above and below the legend frame, so in total 2*GAP_PIXELS
	double optimalLabelHeight = double(m_rcGraph.Height() - 2*GAP_PIXELS)/nLegendEntries;

	// Now relate the LabelHeight to the PointFontHeight
	int optimalPointFontHeight = int(pointFontHeight*optimalLabelHeight/nLabelHeight);

	// Limit the optimal PointFontHeight to the available range
	optimalPointFontHeight = min( max(optimalPointFontHeight, MIN_FONT_SIZE), pointFontHeight);

	// If the optimalPointFontHeight is different from the initial one, create a new legend font
	if (optimalPointFontHeight != pointFontHeight) {
		fontLegend.DeleteObject();
		VERIFY(fontLegend.CreatePointFont(optimalPointFontHeight, s_graphFontFace, &dc));
		VERIFY(fontLegend.GetLogFont(&lf));
		nLabelHeight = max(1l, abs(lf.lfHeight));
	}

	// Calculate maximum number of authors that can be shown with the current label height
	int nShownAuthors = (m_rcGraph.Height() - 2*GAP_PIXELS)/nLabelHeight - 1;
	// Fix rounding errors.
	if (nShownAuthors+1 == GetMaxSeriesSize())
		++nShownAuthors;

	// Get number of authors to be shown.
	nShownAuthors = min(nShownAuthors, GetMaxSeriesSize());
	// nShownAuthors contains now the number of authors

	CFont* pFontOld = dc.SelectObject(&fontLegend);
	ASSERT_VALID(pFontOld);

	// Determine actual size of legend.  A buffer of (GAP_PIXELS / 2) on each side,
	// plus the height of each label based on the pint size of the font.
	int nLegendHeight = (GAP_PIXELS / 2) + (nShownAuthors * nLabelHeight) + (GAP_PIXELS / 2);
	// Determine the legend area.  Allow LEGEND_COLOR_BAR_PIXELS pixels for
	// display of the color markers. No frame is drawn (modern, clean look).
	m_rcLegend.top = (m_rcGraph.Height() - nLegendHeight) / 2;
	m_rcLegend.bottom = m_rcLegend.top + nLegendHeight;
	m_rcLegend.right = m_rcGraph.Width() - GAP_PIXELS;
	m_rcLegend.left = m_rcLegend.right - GetMaxLegendLabelLength(dc) -
		LEGEND_COLOR_BAR_WIDTH_PIXELS;

	int skipped_row = -1; // if != -1, this is the row that we show the ... in
	if (nShownAuthors < GetMaxSeriesSize())
		skipped_row = nShownAuthors-2;

	// round color dots in front of the labels
	int nDotDiameter = min(nLabelHeight * 6 / 10, CDPIAware::Instance().ScaleX(GetSafeHwnd(), 10));
	nDotDiameter = min(nDotDiameter, LEGEND_COLOR_BAR_WIDTH_PIXELS - 3 * GAP_PIXELS);
	nDotDiameter = max(nDotDiameter, 4);
	const int nTextLeft = m_rcLegend.left + GAP_PIXELS + nDotDiameter + GAP_PIXELS;

	// vertical center of the text relative to the label top (between cap height and baseline)
	TEXTMETRIC tm = { 0 };
	dc.GetTextMetrics(&tm);
	const int nTextCenterOffset = (tm.tmInternalLeading + tm.tmAscent) / 2;

	std::vector<Gdiplus::RectF> dotRects;
	std::vector<COLORREF> dotColors;

	const COLORREF crText = GetGraphTextColor();
	const COLORREF crMuted = GetGraphMutedColor();
	// Draw each group's label and color marker.
	for (int nGroup = 0; nGroup < nShownAuthors; ++nGroup) {

		int nLabelTop(m_rcLegend.top + (nGroup * nLabelHeight) +
			(GAP_PIXELS / 2));

		int nShownGroup = nGroup; // introduce helper variable to avoid code duplication

		// Do we have a skipped row?
		if (skipped_row != -1)
		{
			if (nGroup == skipped_row) {
				// draw the dots
				dc.SetTextColor(crMuted);
				VERIFY(dc.TextOut(nTextLeft, nLabelTop, L"..."));
				continue;
			}
			if (nGroup == nShownAuthors-1) {
				// we show the last group instead of the scheduled group
				nShownGroup = GetMaxSeriesSize()-1;
			}
		}
		// Draw the label.
		dc.SetTextColor(crText);
		VERIFY(dc.TextOut(nTextLeft, nLabelTop,
			m_saLegendLabels.GetAt(nShownGroup)));

		// Remember the color marker.
		const int nDotTop = nLabelTop + nTextCenterOffset - nDotDiameter / 2;
		dotRects.emplace_back(static_cast<Gdiplus::REAL>(m_rcLegend.left + GAP_PIXELS), static_cast<Gdiplus::REAL>(nDotTop),
							  static_cast<Gdiplus::REAL>(nDotDiameter), static_cast<Gdiplus::REAL>(nDotDiameter));
		dotColors.push_back(m_dwaColors.GetAt(nShownGroup));
	}

	VERIFY(dc.SelectObject(pFontOld));
	fontLegend.DeleteObject();

	// Draw the color markers.
	{
		Gdiplus::Graphics graphics(dc.GetSafeHdc());
		graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
		for (size_t i = 0; i < dotRects.size(); ++i) {
			Gdiplus::SolidBrush brDot(ToGdiColor(dotColors[i]));
			graphics.FillEllipse(&brDot, dotRects[i]);
			if (IsGraphHighContrast()) {
				Gdiplus::Pen penDot(ToGdiColor(GetSysColor(COLOR_WINDOWTEXT)), 1.0f);
				graphics.DrawEllipse(&penDot, dotRects[i]);
			}
		}
	}
}

//
void MyGraph::DrawAxes(CDC& dc) const
{
	VALIDATE;
	ASSERT_VALID(&dc);
	_ASSERTE(MyGraph::GraphType::PieChart != m_eGraphType);

	const COLORREF crMuted = GetGraphMutedColor();
	const COLORREF crGrid = GetGraphGridColor();
	dc.SetTextColor(crMuted);

	// Right end of the plot area.
	int nPlotRight = m_ptOrigin.x + m_nXAxisWidth;
	if (m_saLegendLabels.GetSize()) {
		nPlotRight = m_ptOrigin.x + (m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2));
	}

	// Soft horizontal grid lines, a slightly stronger base line and no frame/box.
	CPen penGrid(PS_SOLID, 1, crGrid);
	CPen penBase(PS_SOLID, max(1, CDPIAware::Instance().ScaleX(GetSafeHwnd(), 1)), IsGraphHighContrast() ? GetSysColor(COLOR_WINDOWTEXT) : BlendColor(crGrid, crMuted, 0.4f));

	// Draw x axis (base line).
	CPen* pPenOld = dc.SelectObject(&penBase);
	dc.MoveTo(m_ptOrigin);
	VERIFY(dc.LineTo(nPlotRight, m_ptOrigin.y));

	// Note: m_nAxisLabelHeight and m_nAxisTickLabelHeight have been calculated in SetupAxis()

	// Create the x-axis label font.
	CFont fontXAxis;
	VERIFY(fontXAxis.CreatePointFont(m_nAxisLabelHeight, s_graphFontFace, &dc));

	// Obtain the height of the font in device coordinates.
	LOGFONT pLF;
	VERIFY(fontXAxis.GetLogFont(&pLF));
	int fontHeightDC = pLF.lfHeight;

	// Create the y-axis label font.
	CFont fontYAxis;
	VERIFY(fontYAxis.CreateFont(
		/* nHeight */ fontHeightDC,
		/* nWidth */ 0,
		/* nEscapement */ 90 * 10,
		/* nOrientation */ 0,
		/* nWeight */ FW_DONTCARE,
		/* bItalic */ false,
		/* bUnderline */ false,
		/* cStrikeOut */ 0,
		DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS,
		CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY,
		VARIABLE_PITCH | FF_DONTCARE,
		s_graphFontFace)
	);

	// Set the y-axis label font and draw the label.
	CFont* pFontOld = dc.SelectObject(&fontYAxis);
	ASSERT_VALID(pFontOld);
	CSize sizYLabel(dc.GetTextExtent(m_sYAxisLabel));
	VERIFY(dc.TextOut(GAP_PIXELS, (m_rcGraph.Height() + sizYLabel.cx) / 2,
		m_sYAxisLabel));

	// Set the x-axis label font and draw the label.
	VERIFY(dc.SelectObject(&fontXAxis));
	CSize sizXLabel(dc.GetTextExtent(m_sXAxisLabel));
	VERIFY(dc.TextOut(m_ptOrigin.x + (m_nXAxisWidth - sizXLabel.cx) / 2,
		m_rcGraph.bottom - GAP_PIXELS - sizXLabel.cy, m_sXAxisLabel));

	// chose suitable tick step (1, 2, 5, 10, 20, 50, etc.)
	int nMaxDataValue(GetMaxDataValue());
	nMaxDataValue = max(nMaxDataValue, 1);
		int nTickStep = 1;
	while (10 * nTickStep * Y_AXIS_TICK_COUNT_TARGET <= nMaxDataValue)
		nTickStep *= 10;

	if (5 * nTickStep * Y_AXIS_TICK_COUNT_TARGET <= nMaxDataValue)
		nTickStep *= 5;
	if (2 * nTickStep * Y_AXIS_TICK_COUNT_TARGET <= nMaxDataValue)
		nTickStep *= 2;

	// We hardwire TITLE_DIVISOR y-axis ticks here for simplicity.
	int nTickCount(nMaxDataValue / nTickStep);
	double tickSpace = static_cast<double>(m_nYAxisHeight) * nTickStep / static_cast<double>(nMaxDataValue);

	// create tick label font and set it in the device context
	CFont fontTickLabels;
	VERIFY(fontTickLabels.CreatePointFont(m_nAxisTickLabelHeight, s_graphFontFace, &dc));
	VERIFY(dc.SelectObject(&fontTickLabels));

	dc.SelectObject(&penGrid);
	for (int nTick = 0; nTick < nTickCount; ++nTick)
	{
		int nTickYLocation = static_cast<int>(m_ptOrigin.y - tickSpace * (nTick + 1) + 0.5);

		// Draw the horizontal grid line.
		dc.MoveTo(m_ptOrigin.x, nTickYLocation);
		VERIFY(dc.LineTo(nPlotRight, nTickYLocation));

		// Draw tick label.
		CString sTickLabel;
		sTickLabel.Format(L"%d", nTickStep * (nTick + 1));
		CSize sizTickLabel(dc.GetTextExtent(sTickLabel));

		VERIFY(dc.TextOut(m_ptOrigin.x - GAP_PIXELS - sizTickLabel.cx - TICK_PIXELS,
			nTickYLocation - sizTickLabel.cy/2, sTickLabel));
	}

	// Draw X axis labels.
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());
	int nSeries(0);

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		// Ignore unpopulated series if bar chart.
		if (m_eGraphType != MyGraph::GraphType::Bar ||
			0 < pSeries->GetNonZeroElementCount()) {
			// Get the spacing of the series.
			int nSeriesSpace(0);

			if (m_saLegendLabels.GetSize()) {
				nSeriesSpace =
					(m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2)) /
					(m_eGraphType == MyGraph::GraphType::Bar ?
					GetNonZeroSeriesCount() : static_cast<int>(m_olMyGraphSeries.GetCount()));
			}
			else {
				nSeriesSpace = m_nXAxisWidth / (m_eGraphType == MyGraph::GraphType::Bar ?
					GetNonZeroSeriesCount() : static_cast<int>(m_olMyGraphSeries.GetCount()));
			}

			int nTickXLocation(m_ptOrigin.x + ((nSeries + 1) * nSeriesSpace) -
				(nSeriesSpace / 2));

			// Draw x-axis tick label.
			CString sTickLabel(pSeries->GetLabel());
			CSize sizTickLabel(dc.GetTextExtent(sTickLabel));

			VERIFY(dc.TextOut(nTickXLocation - (sizTickLabel.cx / 2),
				m_ptOrigin.y + TICK_PIXELS + GAP_PIXELS, sTickLabel));

			++nSeries;
		}
	}

	dc.SelectObject(pPenOld);
	VERIFY(dc.SelectObject(pFontOld));
	fontXAxis.DeleteObject();
	fontYAxis.DeleteObject();
	fontTickLabels.DeleteObject();
	dc.SetTextColor(GetGraphTextColor());
}

//
void MyGraph::DrawSeriesBar(CDC& dc) const
{
	VALIDATE;
	ASSERT_VALID(&dc);

	// How much space does each series get (includes inter series space)?
	// We ignore series whose members are all zero.
	double availableSpace = m_saLegendLabels.GetSize()
		? m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2)
		: m_nXAxisWidth;

	double seriesSpace = availableSpace / static_cast<double>(GetNonZeroSeriesCount());

	// Determine width of bars.  Data points with a value of zero are assumed
	// to be empty.  This is a bad assumption.
	double barWidth(0.0);

	// This is the width of the largest series (no inter series space).
	double maxSeriesPlotSize(0.0);

	if(!m_bStackedGraph){
		int seriessize = GetMaxNonZeroSeriesSize();
		barWidth = seriessize ? seriesSpace / seriessize : 0;
		if (1 < GetNonZeroSeriesCount()) {
			barWidth *= INTERSERIES_PERCENT_USED;
		}
		maxSeriesPlotSize = GetMaxNonZeroSeriesSize() * barWidth;
	}
	else{
		barWidth = seriesSpace * INTERSERIES_PERCENT_USED;
		maxSeriesPlotSize = barWidth;
	}

	const float fScale = CDPIAware::Instance().ScaleFactorX(GetSafeHwnd());
	const bool bHighContrast = IsGraphHighContrast();
	// small gap between adjacent bars of a series, if there's enough room
	const auto barInset = static_cast<Gdiplus::REAL>((!m_bStackedGraph && barWidth > 6.0 * fScale) ? max(1.0f, fScale) : 0.0f);
	const auto cornerRadius = static_cast<Gdiplus::REAL>(4.0f * fScale);

	Gdiplus::Graphics graphics(dc.GetSafeHdc());
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
	Gdiplus::Pen penHighContrast(ToGdiColor(GetSysColor(COLOR_WINDOWTEXT)), 1.0f);

	// Iterate the series.
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());
	int nSeries(0);

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		// Ignore unpopulated series.
		if (0 < pSeries->GetNonZeroElementCount()) {
			// Draw each bar; empty bars are not drawn.
			double runningLeft(m_ptOrigin.x + (nSeries + 1) * seriesSpace -
				maxSeriesPlotSize);

		double stackAccumulator(0.0);

			// for stacked bars only the top most segment gets rounded corners
			int nTopGroup = -1;
			for (int nGroup = 0; nGroup < GetMaxSeriesSize(); ++nGroup) {
				if (pSeries->GetData(nGroup))
					nTopGroup = nGroup;
			}

			for (int nGroup = 0; nGroup < GetMaxSeriesSize(); ++nGroup) {
				if (pSeries->GetData(nGroup)) {
					int nMaxDataValue(GetMaxDataValue());
					nMaxDataValue = max(nMaxDataValue, 1);
					double barTop = m_ptOrigin.y - static_cast<double>(m_nYAxisHeight) * pSeries->GetData(nGroup) / static_cast<double>(nMaxDataValue) - stackAccumulator;
					double barBottom = static_cast<double>(m_ptOrigin.y) - stackAccumulator;

					CRect rcBar;
					rcBar.left = static_cast<int>(runningLeft);
					rcBar.top = static_cast<int>(barTop);
					// Make adjacent bar borders overlap, so there's only one pixel border line between them.
					rcBar.right = static_cast<int>(runningLeft + barWidth) + 1;
					rcBar.bottom = static_cast<int>(static_cast<double>(m_ptOrigin.y) - stackAccumulator) + 1;

					if(m_bStackedGraph){
						stackAccumulator = static_cast<double>(m_ptOrigin.y) - barTop;
					}

					pSeries->SetTipRegion(nGroup, rcBar);

					COLORREF crBar(m_dwaColors.GetAt(nGroup));
					const Gdiplus::RectF rcfBar(static_cast<Gdiplus::REAL>(runningLeft) + barInset,
												static_cast<Gdiplus::REAL>(barTop),
												static_cast<Gdiplus::REAL>(barWidth) - 2 * barInset,
												static_cast<Gdiplus::REAL>(barBottom - barTop));
					if (rcfBar.Width > 0.0f && rcfBar.Height > 0.0f) {
						const Gdiplus::REAL radius = (m_bStackedGraph && nGroup != nTopGroup) ? 0.0f : cornerRadius;
						Gdiplus::GraphicsPath path;
						AddTopRoundedRect(path, rcfBar, radius);
						if (bHighContrast) {
							Gdiplus::SolidBrush brBar(ToGdiColor(crBar));
							graphics.FillPath(&brBar, &path);
							graphics.DrawPath(&penHighContrast, &path);
						}
						else {
							// subtle vertical gradient of the series color
							const Gdiplus::RectF rcfGradient(rcfBar.X, rcfBar.Y - 1.0f, rcfBar.Width, rcfBar.Height + 2.0f);
							Gdiplus::LinearGradientBrush brBar(rcfGradient, ToGdiColor(BlendColor(crBar, RGB(255, 255, 255), 0.22f)), ToGdiColor(crBar), Gdiplus::LinearGradientModeVertical);
							graphics.FillPath(&brBar, &path);
						}
					}

					if(!m_bStackedGraph){
						runningLeft += barWidth;
					}
				}
			}

			++nSeries;
		}
	}

	if (!m_bStackedGraph) {
		// dashed average line
		int nMaxDataValue = max(GetMaxDataValue(), 1);
		double barTop = m_ptOrigin.y - static_cast<double>(m_nYAxisHeight) * (GetAverageDataValue() / static_cast<double>(nMaxDataValue));
		Gdiplus::Pen penAverage(ToGdiColor(GetGraphMutedColor()), max(1.0f, 1.25f * fScale));
		penAverage.SetDashStyle(Gdiplus::DashStyleDash);
		graphics.DrawLine(&penAverage, static_cast<Gdiplus::REAL>(m_ptOrigin.x), static_cast<Gdiplus::REAL>(static_cast<int>(barTop)),
						  static_cast<Gdiplus::REAL>(m_ptOrigin.x + (m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2))), static_cast<Gdiplus::REAL>(static_cast<int>(barTop)));
	}
}

//
void MyGraph::DrawSeriesLine(CDC& dc) const
{
	VALIDATE;
	ASSERT_VALID(&dc);
	_ASSERTE(!m_bStackedGraph);

	const int nSeriesCount = static_cast<int>(m_olMyGraphSeries.GetCount());

	// How much space does each series get (includes inter series space)?
	int nSeriesSpace(0);
	if (m_saLegendLabels.GetSize())
		nSeriesSpace = (m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2)) / nSeriesCount;
	else
		nSeriesSpace = m_nXAxisWidth / nSeriesCount;

	int nMaxDataValue(GetMaxDataValue());
	nMaxDataValue = max(nMaxDataValue, 1);

	const float fScale = CDPIAware::Instance().ScaleFactorX(GetSafeHwnd());
	const auto lineWidth = static_cast<Gdiplus::REAL>(max(1.5f, 2.0f * fScale));
	const auto markerRadius = static_cast<Gdiplus::REAL>(3.0f * fScale);
	const auto markerRing = static_cast<Gdiplus::REAL>(1.5f * fScale);
	// only draw the round markers if the points are not too dense
	const bool bDrawMarkers = nSeriesSpace >= static_cast<int>(4.0f * markerRadius);

	Gdiplus::Graphics graphics(dc.GetSafeHdc());
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	Gdiplus::SolidBrush brBackground(ToGdiColor(GetGraphBkColor()));

	std::vector<Gdiplus::PointF> run;
	std::vector<Gdiplus::PointF> markers;

	// Iterate the groups.
	for (int nGroup = 0; nGroup < GetMaxSeriesSize(); nGroup++) {
		// Build objects.
		COLORREF crLine(m_dwaColors.GetAt(nGroup));
		Gdiplus::Pen penLine(ToGdiColor(crLine), lineWidth);
		penLine.SetLineJoin(Gdiplus::LineJoinRound);
		penLine.SetStartCap(Gdiplus::LineCapRound);
		penLine.SetEndCap(Gdiplus::LineCapRound);
		Gdiplus::SolidBrush brMarker(ToGdiColor(crLine));

		const auto flushRun = [&]() {
			if (run.size() >= 2)
				graphics.DrawLines(&penLine, run.data(), static_cast<INT>(run.size()));
			run.clear();
		};

		CPoint ptLastLoc(0, 0);
		int dataLastLoc(0);
		markers.clear();

		// Iterate the series.
		POSITION pos(m_olMyGraphSeries.GetHeadPosition());

		for (int nSeries = 0; nSeries < nSeriesCount; ++nSeries) {
			MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
			ASSERT_VALID(pSeries);

			// Get x and y location of the data point.
			CPoint ptLoc(0,0);

			ptLoc.x = m_ptOrigin.x + (((nSeries + 1) * nSeriesSpace) -
				(nSeriesSpace / 2));

			const int nData = pSeries->GetData(nGroup);
			double dLineHeight(nData * m_nYAxisHeight / double(nMaxDataValue));

			ptLoc.y = static_cast<int>(static_cast<double>(m_ptOrigin.y) - dLineHeight);

			// Draw line back to last data member.
			if (nSeries > 0 && (nData != 0 || dataLastLoc != 0)) {
				if (run.empty())
					run.emplace_back(static_cast<Gdiplus::REAL>(ptLastLoc.x), static_cast<Gdiplus::REAL>(ptLastLoc.y));
				run.emplace_back(static_cast<Gdiplus::REAL>(ptLoc.x), static_cast<Gdiplus::REAL>(ptLoc.y));
			}
			else
				flushRun();

			// Remember the marker.
			if (nData != 0)
				markers.emplace_back(static_cast<Gdiplus::REAL>(ptLoc.x), static_cast<Gdiplus::REAL>(ptLoc.y));

			CRect rcEllipse(ptLoc.x - 3, ptLoc.y - 3, ptLoc.x + 3, ptLoc.y + 3);
			if (nSeriesCount < 40)
			{
				pSeries->SetTipRegion(nGroup, rcEllipse);
			}

			// Save last pt and data
			ptLastLoc = ptLoc;
			dataLastLoc = nData;
		}
		flushRun();

		// round markers with a thin ring in the background color
		if (bDrawMarkers) {
			for (const auto& pt : markers) {
				const Gdiplus::REAL outer = markerRadius + markerRing;
				graphics.FillEllipse(&brBackground, pt.X - outer, pt.Y - outer, 2 * outer, 2 * outer);
				graphics.FillEllipse(&brMarker, pt.X - markerRadius, pt.Y - markerRadius, 2 * markerRadius, 2 * markerRadius);
			}
		}
	}

	// dashed average line
	double barTop = m_ptOrigin.y - static_cast<double>(m_nYAxisHeight) * (GetAverageDataValue() / static_cast<double>(nMaxDataValue));
	Gdiplus::Pen penAverage(ToGdiColor(GetGraphMutedColor()), max(1.0f, 1.25f * fScale));
	penAverage.SetDashStyle(Gdiplus::DashStyleDash);
	graphics.DrawLine(&penAverage, static_cast<Gdiplus::REAL>(m_ptOrigin.x), static_cast<Gdiplus::REAL>(static_cast<int>(barTop)),
					  static_cast<Gdiplus::REAL>(m_ptOrigin.x + (m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2))), static_cast<Gdiplus::REAL>(static_cast<int>(barTop)));
}

//
void MyGraph::DrawSeriesLineStacked(CDC& dc) const
{
	VALIDATE;
	ASSERT_VALID(&dc);
	_ASSERTE(m_bStackedGraph);

	int nSeriesCount = static_cast<int>(m_olMyGraphSeries.GetCount());

	CArray<int> stackAccumulator;
	stackAccumulator.SetSize(nSeriesCount);

	CArray<CPoint> polygon;
	// Special case: if we only have single series, make polygon
	// a bar instead of one pixel line.
	polygon.SetSize(nSeriesCount==1 ? 4 : nSeriesCount * 2);

	// How much space does each series get?
	int nSeriesSpace(0);
	if (m_saLegendLabels.GetSize()) {
		nSeriesSpace = (m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2)) /
			nSeriesCount;
	}
	else {
		nSeriesSpace = m_nXAxisWidth / nSeriesCount;
	}

	int nMaxDataValue(GetMaxDataValue());
	nMaxDataValue = max(nMaxDataValue, 1);
	double dYScaling = double(m_nYAxisHeight) / nMaxDataValue;

	const float fScale = CDPIAware::Instance().ScaleFactorX(GetSafeHwnd());
	const bool bHighContrast = IsGraphHighContrast();

	Gdiplus::Graphics graphics(dc.GetSafeHdc());
	graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	// areas are separated by a thin line in the background color
	Gdiplus::Pen penSeparator(ToGdiColor(GetGraphBkColor()), max(1.0f, fScale));
	penSeparator.SetLineJoin(Gdiplus::LineJoinRound);

	std::vector<Gdiplus::PointF> points;

	// Iterate the groups.
	for (int nGroup = 0; nGroup < GetMaxSeriesSize(); nGroup++) {
		// Build objects.
		COLORREF crGroup(m_dwaColors.GetAt(nGroup));

		// Construct bottom part of polygon from current stack accumulator
		for (int nPolyBottom = 0; nPolyBottom < nSeriesCount; ++nPolyBottom) {
			CPoint ptLoc;
			ptLoc.x = m_ptOrigin.x + (((nPolyBottom + 1) * nSeriesSpace) - (nSeriesSpace / 2));
			double dLineHeight((stackAccumulator[nPolyBottom]) * dYScaling);
			ptLoc.y = static_cast<int>(static_cast<double>(m_ptOrigin.y) - dLineHeight);

			if (nSeriesCount > 1) {
				polygon[nSeriesCount-nPolyBottom-1] = ptLoc;
			} else {
				// special case: when there's one series, make polygon a bar
				polygon[0] = CPoint(ptLoc.x-GAP_PIXELS/2, ptLoc.y);
				polygon[1] = CPoint(ptLoc.x+GAP_PIXELS/2, ptLoc.y);
			}
		}

		// Iterate the series, construct upper part of polygon and upadte stack accumulator
		POSITION pos(m_olMyGraphSeries.GetHeadPosition());
		for (int nSeries = 0; nSeries < nSeriesCount; ++nSeries) {
			MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
			ASSERT_VALID(pSeries);

			CPoint ptLoc;
			ptLoc.x = m_ptOrigin.x + (((nSeries + 1) * nSeriesSpace) -
				(nSeriesSpace / 2));
			double dLineHeight((pSeries->GetData(nGroup) + stackAccumulator[nSeries]) * dYScaling);
			ptLoc.y = static_cast<int>(static_cast<double>(m_ptOrigin.y) - dLineHeight);
			if (nSeriesCount > 1) {
				polygon[nSeriesCount+nSeries] = ptLoc;
			} else {
				// special case: when there's one series, make polygon a bar
				polygon[2] = CPoint(ptLoc.x+GAP_PIXELS/2, ptLoc.y);
				polygon[3] = CPoint(ptLoc.x-GAP_PIXELS/2, ptLoc.y);
			}

			stackAccumulator[nSeries] += pSeries->GetData(nGroup);
		}

		// Draw polygon
		points.clear();
		for (INT_PTR i = 0; i < polygon.GetSize(); ++i)
			points.emplace_back(static_cast<Gdiplus::REAL>(polygon[i].x), static_cast<Gdiplus::REAL>(polygon[i].y));

		Gdiplus::SolidBrush brGroup(ToGdiColor(crGroup));
		graphics.FillPolygon(&brGroup, points.data(), static_cast<INT>(points.size()));
		if (bHighContrast) {
			// For polygon outline, use average of this and previous color, and darken it.
			COLORREF crPrevGroup(nGroup > 0 ? m_dwaColors.GetAt(nGroup-1) : crGroup);
			COLORREF crOutline = RGB(
				(GetRValue(crGroup)+GetRValue(crPrevGroup))/3,
				(GetGValue(crGroup)+GetGValue(crPrevGroup))/3,
				(GetBValue(crGroup)+GetBValue(crPrevGroup))/3);
			Gdiplus::Pen penOutline(ToGdiColor(crOutline), 1.0f);
			graphics.DrawPolygon(&penOutline, points.data(), static_cast<INT>(points.size()));
		}
		else
			graphics.DrawPolygon(&penSeparator, points.data(), static_cast<INT>(points.size()));
	}
}

//
void MyGraph::DrawSeriesPie(CDC& dc) const
{
	VALIDATE;
	ASSERT_VALID(&dc);

	// Determine width of pie display area (pie and space).
	int nSeriesSpace(0);

	int seriesCount = GetNonZeroSeriesCount();
	int horizontalSpace(0);

	if (m_saLegendLabels.GetSize()) {
		// With legend box.

		horizontalSpace = m_nXAxisWidth - m_rcLegend.Width() - (GAP_PIXELS * 2);
		int nPieAndSpaceWidth(horizontalSpace / (seriesCount ? seriesCount : 1));

		// Height is limiting factor.
		if (nPieAndSpaceWidth > m_nYAxisHeight - (GAP_PIXELS * 2)) {
			nSeriesSpace = (m_nYAxisHeight - (GAP_PIXELS * 2));
		}
		else {
			// Width is limiting factor.
			nSeriesSpace = nPieAndSpaceWidth;
		}
	}
	else {
		// No legend box.

		horizontalSpace = m_nXAxisWidth;

		// Height is limiting factor.
		if (m_nXAxisWidth > m_nYAxisHeight * (seriesCount ? seriesCount : 1)) {
			nSeriesSpace = m_nYAxisHeight;
		}
		else {
			// Width is limiting factor.
			nSeriesSpace = m_nXAxisWidth / (seriesCount ? seriesCount : 1);
		}
	}

	// Make pies be centered horizontally
	int xOrigin = m_ptOrigin.x + GAP_PIXELS + (horizontalSpace - nSeriesSpace * seriesCount) / 2;

	// Create font for labels.
	CFont fontLabels;
	int pointFontHeight = max(m_rcGraph.Height() / Y_AXIS_LABEL_DIVISOR, MIN_FONT_SIZE);
	VERIFY(fontLabels.CreatePointFont(pointFontHeight, s_graphFontFace, &dc));
	CFont* pFontOld = dc.SelectObject(&fontLabels);
	ASSERT_VALID(pFontOld);

	const float fScale = CDPIAware::Instance().ScaleFactorX(GetSafeHwnd());
	const bool bHighContrast = IsGraphHighContrast();
	const COLORREF crBackground = GetGraphBkColor();
	// the donut's hole
	constexpr double DONUT_INNER_RATIO = 0.58;
	// gaps between the slices
	const auto gapWidth = static_cast<Gdiplus::REAL>(max(1.0f, 2.0f * fScale));

	// Draw each pie.
	int nPie(0);
	int nRadius(static_cast<int>(nSeriesSpace * INTERSERIES_PERCENT_USED / 2.0));
	POSITION pos(m_olMyGraphSeries.GetHeadPosition());

	while (pos) {
		MyGraphSeries* pSeries = m_olMyGraphSeries.GetNext(pos);
		ASSERT_VALID(pSeries);

		// Don't leave a space for empty pies.
		if (0 < pSeries->GetNonZeroElementCount()) {
			// Locate this pie.
			CPoint ptCenter;
			ptCenter.x = xOrigin + (nSeriesSpace * nPie) + nSeriesSpace / 2;
			ptCenter.y = m_ptOrigin.y - m_nYAxisHeight / 2;

			CRect rcPie;
			rcPie.left = ptCenter.x - nRadius;
			rcPie.right = ptCenter.x + nRadius;
			rcPie.top = ptCenter.y - nRadius;
			rcPie.bottom = ptCenter.y + nRadius;

			const Gdiplus::REAL outerRadius = static_cast<Gdiplus::REAL>(nRadius);
			const Gdiplus::REAL innerRadius = static_cast<Gdiplus::REAL>(nRadius * DONUT_INNER_RATIO);
			const Gdiplus::RectF rcfOuter(static_cast<Gdiplus::REAL>(ptCenter.x) - outerRadius, static_cast<Gdiplus::REAL>(ptCenter.y) - outerRadius, 2 * outerRadius, 2 * outerRadius);
			const Gdiplus::RectF rcfInner(static_cast<Gdiplus::REAL>(ptCenter.x) - innerRadius, static_cast<Gdiplus::REAL>(ptCenter.y) - innerRadius, 2 * innerRadius, 2 * innerRadius);

			// Draw series label.
			dc.SetTextColor(GetGraphTextColor());
			CSize sizPieLabel(dc.GetTextExtent(pSeries->GetLabel()));

			VERIFY(dc.TextOut(ptCenter.x - (sizPieLabel.cx / 2),
			  ptCenter.y + nRadius + GAP_PIXELS, pSeries->GetLabel()));

			// How much do the wedges total to?
			double dPieTotal(pSeries->GetDataTotal());

			// Draw each wedge in this pie.
			CPoint ptStart(rcPie.left, ptCenter.y);
			double dRunningWedgeTotal(0.0);
			double dStartDegrees(0.0);

			for (int nGroup = 0; nGroup < m_saLegendLabels.GetSize(); ++nGroup) {
				// Ignore empty wedges.
				if (0 < pSeries->GetData(nGroup)) {
					// Get the degrees of this wedge.
					dRunningWedgeTotal += pSeries->GetData(nGroup);
					double dPercent(dRunningWedgeTotal * 100.0 / dPieTotal);
					double degrees(360.0 * dPercent / 100.0);

					// Find the location of the wedge's endpoint.
					CPoint ptEnd(WedgeEndFromDegrees(degrees, ptCenter, nRadius));

					// Special case: a wedge that takes up the whole pie would
					// otherwise be confused with an empty wedge.
					bool drawEmptyWedges = false;
					if (1 == pSeries->GetNonZeroElementCount()) {
						_ASSERTE(360 == static_cast<int>(degrees) && ptStart == ptEnd  &&  "This is the problem we're correcting");
						--ptEnd.y;
						drawEmptyWedges = true;
					}

					// If the wedge is zero size or very narrow, don't paint it.
					// If pie is small, and wedge data is small, we might get a wedges
					// where center and both endpoints lie on the same coordinate,
					// and endpoints differ only in one pixel. GDI draws such pie as whole pie,
					// so we just skip them instead.
					int distance = abs(ptStart.x-ptEnd.x) + abs(ptStart.y-ptEnd.y);
					if (drawEmptyWedges || distance > 1) {
						// Create a region from the path we create (used for the tooltips).
						VERIFY(dc.BeginPath());
						VERIFY(dc.Pie(rcPie, ptStart, ptEnd));
						VERIFY(dc.EndPath());
						auto prgnWedge = std::make_unique<CRgn>();
						VERIFY(prgnWedge->CreateFromPath(&dc));
						pSeries->SetTipRegion(nGroup, prgnWedge.release());

						// Draw wedge as a donut segment.
						if (nRadius > 2) {
							COLORREF crWedge(m_dwaColors.GetAt(nGroup));
							Gdiplus::Graphics graphics(dc.GetSafeHdc());
							graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

							Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
							if (drawEmptyWedges) {
								path.AddEllipse(rcfOuter);
								path.AddEllipse(rcfInner);
							}
							else {
								// GDI pie angles run counterclockwise starting at 180 degrees,
								// GDI+ angles run clockwise starting at 0 degrees.
								const auto sweep = static_cast<Gdiplus::REAL>(degrees - dStartDegrees);
								const auto startAngle = static_cast<Gdiplus::REAL>(180.0 - degrees);
								path.AddArc(rcfOuter, startAngle, sweep);
								path.AddArc(rcfInner, startAngle + sweep, -sweep);
								path.CloseFigure();
							}

							Gdiplus::SolidBrush brWedge(ToGdiColor(crWedge));
							graphics.FillPath(&brWedge, &path);
							if (bHighContrast) {
								Gdiplus::Pen penOutline(ToGdiColor(GetSysColor(COLOR_WINDOWTEXT)), 1.0f);
								graphics.DrawPath(&penOutline, &path);
							}
							else if (!drawEmptyWedges) {
								// small gaps between the slices
								Gdiplus::Pen penGap(ToGdiColor(crBackground), gapWidth);
								penGap.SetLineJoin(Gdiplus::LineJoinRound);
								graphics.DrawPath(&penGap, &path);
							}
						}

						// Cleanup.
						ptStart = ptEnd;
						dStartDegrees = degrees;
					}
				}
			}

			++nPie;
		}
	}

	// Draw X axis title
	dc.SetTextColor(GetGraphMutedColor());
	CSize sizXLabel(dc.GetTextExtent(m_sXAxisLabel));
	VERIFY(dc.TextOut(xOrigin + (nSeriesSpace * nPie - sizXLabel.cx)/2,
		m_ptOrigin.y - m_nYAxisHeight/2 + nRadius + GAP_PIXELS*2 + sizXLabel.cy, m_sXAxisLabel));
	dc.SetTextColor(GetGraphTextColor());

	VERIFY(dc.SelectObject(pFontOld));
	fontLabels.DeleteObject();
}

// Convert degrees to x and y coords.
CPoint MyGraph::WedgeEndFromDegrees(double degrees, const CPoint& ptCenter,
												double radius) const
{
	VALIDATE;

	CPoint pt;

	double radians = degrees / 360.0 * M_PI * 2.0;

	pt.x = static_cast<int>(radius * cos(radians));
	pt.x = ptCenter.x - pt.x;

	pt.y = static_cast<int>(radius * sin(radians));
	pt.y = ptCenter.y + pt.y;

	return pt;
}

// Spin The Message Loop: C++ version.  See "Advanced Windows Programming",
// M. Heller, p. 153, and the MS TechNet CD, PSS ID Number: Q99999.
/* static */ UINT MyGraph::SpinTheMessageLoop(bool bNoDrawing /* = false */ ,
															 bool bOnlyDrawing /* = false */ ,
															 UINT uiMsgAllowed /* = WM_NULL */ )
{
	MSG msg = { 0 };
	while (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
		// Do painting only.
		if (bOnlyDrawing  &&  WM_PAINT == msg.message)  {
			::TranslateMessage(&msg);
			::DispatchMessage(&msg);

			// Update user interface.
			AfxGetApp()->OnIdle(0);
		}
		// Do everything *but* painting.
		else if (bNoDrawing  &&  WM_PAINT == msg.message)  {
			break;
		}
		// Special handling for this message.
		else if (WM_QUIT == msg.message) {
			::PostQuitMessage(static_cast<int>(msg.wParam));
			break;
		}
		// Allow one message (like WM_LBUTTONDOWN).
		else if (uiMsgAllowed == msg.message
		  &&  ! AfxGetApp()->PreTranslateMessage(&msg)) {
			::TranslateMessage(&msg);
			::DispatchMessage(&msg);
			break;
		}
		// This is the general case.
		else if (! bOnlyDrawing  &&  ! AfxGetApp()->PreTranslateMessage(&msg)) {
			::TranslateMessage(&msg);
			::DispatchMessage(&msg);

			// Update user interface, then free temporary objects.
			AfxGetApp()->OnIdle(0);
			AfxGetApp()->OnIdle(1);
		}
	}

	return msg.message;
}


/////////////////////////////////////////////////////////////////////////////
// Conversion routines: RGB to HLS (Red-Green-Blue to Hue-Luminosity-Saturation).
// See Microsoft KnowledgeBase article Q29240.

#define  HLSMAX   240		// H,L, and S vary over 0-HLSMAX
#define  RGBMAX   255		// R,G, and B vary over 0-RGBMAX
									// HLSMAX BEST IF DIVISIBLE BY 6
									// RGBMAX, HLSMAX must each fit in a byte (255).

#define  UNDEFINED  (HLSMAX * 2 / 3)		// Hue is undefined if Saturation is 0
														// (grey-scale).  This value determines
														// where the Hue scrollbar is initially
														// set for achromatic colors.


// Convert HLS to RGB.
/* static */ COLORREF MyGraph::HLStoRGB(WORD wH, WORD wL, WORD wS)
{
	_ASSERTE(240 >= wH && "Illegal hue value");
	_ASSERTE(240 >= wL && "Illegal lum value");
	_ASSERTE(240 >= wS && "Illegal sat value");

	WORD wR(0);
	WORD wG(0);
	WORD wB(0);

	// Achromatic case.
	if (0 == wS) {
		wR = wG = wB = (wL * RGBMAX) / HLSMAX;

		if (UNDEFINED != wH) {
			_ASSERTE(! "ERROR");
		}
	}
	else {
		// Chromatic case.
		WORD Magic1(0);
		WORD Magic2(0);

		// Set up magic numbers.
		if (wL <= HLSMAX / 2) {
			Magic2 = (wL * (HLSMAX + wS) + (HLSMAX / 2)) / HLSMAX;
		}
		else {
			Magic2 = wL + wS - ((wL * wS) + (HLSMAX / 2)) / HLSMAX;
		}

		Magic1 = 2 * wL - Magic2;

		// Get RGB, change units from HLSMAX to RGBMAX.
		wR = (HueToRGB(Magic1, Magic2, wH + (HLSMAX / 3)) * RGBMAX + (HLSMAX / 2)) / HLSMAX;
		wG = (HueToRGB(Magic1, Magic2, wH)                * RGBMAX + (HLSMAX / 2)) / HLSMAX;
		wB = (HueToRGB(Magic1, Magic2, wH - (HLSMAX / 3)) * RGBMAX + (HLSMAX / 2)) / HLSMAX;
	}

	return RGB(wR,wG,wB);
}

// Utility routine for HLStoRGB.
/* static */ WORD MyGraph::HueToRGB(WORD w1, WORD w2, WORD wH)
{
	// Range check: note values passed add/subtract thirds of range.
	if (wH > HLSMAX) {
		wH -= HLSMAX;
	}

	// Return r, g, or b value from this tridrant.
	if (wH < HLSMAX / 6) {
		return w1 + (((w2 - w1) * wH + (HLSMAX / 12)) / (HLSMAX / 6));
	}

	if (wH < HLSMAX / 2) {
		return w2;
	}

	if (wH < (HLSMAX * 2) / 3) {
		return w1 + (((w2 - w1) * (((HLSMAX * 2) / 3) - wH) + (HLSMAX / 12)) / (HLSMAX / 6));
	}
	else {
		return w1;
	}
}
