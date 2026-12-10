// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2026 - TortoiseGit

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
#include "LearnGitDlg.h"
#include "GitAdminDir.h"
#include "Theme.h"
#include "DPIAware.h"
#include "CommonAppUtils.h"
#include <cmath>
#include <algorithm>

using Gdiplus::Color;
using Gdiplus::RectF;
using Gdiplus::PointF;
using Gdiplus::REAL;

namespace
{
constexpr UINT_PTR ANIM_TIMER = 1;
constexpr UINT ANIM_INTERVAL = 33; // ~30 fps
constexpr float PI = 3.14159265f;

enum class Req { None, Folder, Repo, File };
enum class SceneKind { Areas, Stash, Graph, Diff, Status, Conflict, Blame };

struct TopicInfo
{
	LPCWSTR key;		///< topic key, also accepted by /topic:
	UINT titleId;		///< first of five consecutive strings: title, tagline, kid, when, tip
	wchar_t glyph;		///< icon glyph (Segoe Fluent Icons / MDL2 Assets), 0 = custom drawn
	int group;			///< sidebar group
	LPCWSTR command;	///< TortoiseGitProc command for "Try it now", nullptr if none
	Req req;			///< what the "Try it now" command needs
	SceneKind scene;	///< animated illustration
	LPCWSTR gitCmd;		///< the real git command shown as a chip
};

constexpr TopicInfo topics[] = {
	{ L"repo",		IDS_LEARNGIT_REPO_TITLE,		0xE8F1, 0, L"repocreate",	Req::Folder,	SceneKind::Areas,		L"git init" },
	{ L"clone",		IDS_LEARNGIT_CLONE_TITLE,		0xE8C8, 0, L"clone",		Req::None,		SceneKind::Areas,		L"git clone" },
	{ L"status",	IDS_LEARNGIT_STATUS_TITLE,		0xE721, 0, L"repostatus",	Req::Repo,		SceneKind::Status,		L"git status" },
	{ L"add",		IDS_LEARNGIT_ADD_TITLE,			0xE710, 1, L"add",			Req::Repo,		SceneKind::Areas,		L"git add" },
	{ L"commit",	IDS_LEARNGIT_COMMIT_TITLE,		0xE722, 1, L"commit",		Req::Repo,		SceneKind::Areas,		L"git commit" },
	{ L"diff",		IDS_LEARNGIT_DIFF_TITLE,		0xE890, 1, L"diff",			Req::File,		SceneKind::Diff,		L"git diff" },
	{ L"log",		IDS_LEARNGIT_LOG_TITLE,			0xE81C, 1, L"log",			Req::Repo,		SceneKind::Graph,		L"git log" },
	{ L"tag",		IDS_LEARNGIT_TAG_TITLE,			0xE8EC, 1, L"tag",			Req::Repo,		SceneKind::Graph,		L"git tag" },
	{ L"blame",		IDS_LEARNGIT_BLAME_TITLE,		0xE716, 1, L"blame",		Req::File,		SceneKind::Blame,		L"git blame" },
	{ L"push",		IDS_LEARNGIT_PUSH_TITLE,		0xE898, 2, L"push",			Req::Repo,		SceneKind::Areas,		L"git push" },
	{ L"fetch",		IDS_LEARNGIT_FETCH_TITLE,		0xE753, 2, L"fetch",		Req::Repo,		SceneKind::Areas,		L"git fetch" },
	{ L"pull",		IDS_LEARNGIT_PULL_TITLE,		0xE896, 2, L"pull",			Req::Repo,		SceneKind::Areas,		L"git pull" },
	{ L"branch",	IDS_LEARNGIT_BRANCH_TITLE,		0,		3, L"branch",		Req::Repo,		SceneKind::Graph,		L"git branch" },
	{ L"switch",	IDS_LEARNGIT_SWITCH_TITLE,		0xE8AB, 3, L"switch",		Req::Repo,		SceneKind::Graph,		L"git switch" },
	{ L"merge",		IDS_LEARNGIT_MERGE_TITLE,		0,		3, L"merge",		Req::Repo,		SceneKind::Graph,		L"git merge" },
	{ L"rebase",	IDS_LEARNGIT_REBASE_TITLE,		0,		3, L"rebase",		Req::Repo,		SceneKind::Graph,		L"git rebase" },
	{ L"conflict",	IDS_LEARNGIT_CONFLICT_TITLE,	0xE7BA, 3, nullptr,			Req::None,		SceneKind::Conflict,	L"<<<<<<< =======  >>>>>>>" },
	{ L"stash",		IDS_LEARNGIT_STASH_TITLE,		0xE7B8, 4, L"stashsave",	Req::Repo,		SceneKind::Stash,		L"git stash" },
	{ L"revert",	IDS_LEARNGIT_REVERT_TITLE,		0xE7A7, 4, L"revert",		Req::Repo,		SceneKind::Areas,		L"git restore" },
	{ L"reset",		IDS_LEARNGIT_RESET_TITLE,		0xE72B, 4, L"log",			Req::Repo,		SceneKind::Graph,		L"git reset" },
};
constexpr int TOPIC_COUNT = static_cast<int>(_countof(topics));
constexpr int GROUP_COUNT = 5;
static_assert(IDS_LEARNGIT_REPO_TIP == IDS_LEARNGIT_REPO_TITLE + 4, "topic strings must be consecutive");
static_assert(IDS_LEARNGIT_RESET_TITLE == IDS_LEARNGIT_REPO_TITLE + 5 * (TOPIC_COUNT - 1), "topic strings must be consecutive");
static_assert(IDS_LEARNGIT_GROUP_UNDO == IDS_LEARNGIT_GROUP_START + GROUP_COUNT - 1, "group strings must be consecutive");

// shared modern palette (same as the log graph / charts)
constexpr Gdiplus::ARGB groupColors[GROUP_COUNT] = { 0xFF3B82F6, 0xFF10B981, 0xFF8B5CF6, 0xFFF59E0B, 0xFFEC4899 };
constexpr Gdiplus::ARGB colBlue = 0xFF3B82F6;
constexpr Gdiplus::ARGB colGreen = 0xFF10B981;
constexpr Gdiplus::ARGB colAmber = 0xFFF59E0B;
constexpr Gdiplus::ARGB colRed = 0xFFEF4444;
constexpr Gdiplus::ARGB colViolet = 0xFF8B5CF6;
constexpr Gdiplus::ARGB colPink = 0xFFEC4899;
constexpr Gdiplus::ARGB colGray = 0xFF9CA3AF;

Color TopicColor(int index)
{
	if (wcscmp(topics[index].key, L"conflict") == 0)
		return Color(colRed);
	return Color(groupColors[topics[index].group]);
}

CString LoadStr(UINT id)
{
	CString s;
	s.LoadString(id);
	return s;
}

float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
float Lerp(float a, float b, float t) { return a + (b - a) * t; }
float Seg(float p, float a, float b) { return Clamp01((p - a) / (b - a)); }
float Ease(float x)
{
	x = Clamp01(x);
	return x < 0.5f ? 4.0f * x * x * x : 1.0f - std::pow(-2.0f * x + 2.0f, 3.0f) / 2.0f;
}
float EaseOutBack(float x)
{
	x = Clamp01(x);
	const float c1 = 1.70158f;
	const float c3 = c1 + 1.0f;
	return 1.0f + c3 * std::pow(x - 1.0f, 3.0f) + c1 * std::pow(x - 1.0f, 2.0f);
}
float EaseOutBounce(float x)
{
	x = Clamp01(x);
	const float n1 = 7.5625f;
	const float d1 = 2.75f;
	if (x < 1.0f / d1)
		return n1 * x * x;
	if (x < 2.0f / d1)
	{
		x -= 1.5f / d1;
		return n1 * x * x + 0.75f;
	}
	if (x < 2.5f / d1)
	{
		x -= 2.25f / d1;
		return n1 * x * x + 0.9375f;
	}
	x -= 2.625f / d1;
	return n1 * x * x + 0.984375f;
}
float Phase(double t, double period) { return static_cast<float>(std::fmod(t, period) / period); }

Color Alpha(const Color& c, int a)
{
	return Color(static_cast<BYTE>(std::clamp(a, 0, 255)), c.GetR(), c.GetG(), c.GetB());
}
Color Mix(const Color& a, const Color& b, float t)
{
	t = Clamp01(t);
	return Color(255, static_cast<BYTE>(Lerp(a.GetR(), b.GetR(), t)), static_cast<BYTE>(Lerp(a.GetG(), b.GetG(), t)), static_cast<BYTE>(Lerp(a.GetB(), b.GetB(), t)));
}
Color FromCOLORREF(COLORREF c) { return Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }

RectF ToRectF(const CRect& rc)
{
	return RectF(static_cast<REAL>(rc.left), static_cast<REAL>(rc.top), static_cast<REAL>(rc.Width()), static_cast<REAL>(rc.Height()));
}

void AddRoundRect(Gdiplus::GraphicsPath& path, const RectF& r, float radius)
{
	float d = (std::min)(radius * 2.0f, (std::min)(r.Width, r.Height));
	if (d <= 1.0f)
	{
		path.AddRectangle(r);
		return;
	}
	path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
	path.AddArc(r.GetRight() - d, r.Y, d, d, 270.0f, 90.0f);
	path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0.0f, 90.0f);
	path.AddArc(r.X, r.GetBottom() - d, d, d, 90.0f, 90.0f);
	path.CloseFigure();
}

void FillRound(Gdiplus::Graphics& g, const RectF& r, float radius, const Color& c)
{
	Gdiplus::GraphicsPath path;
	AddRoundRect(path, r, radius);
	Gdiplus::SolidBrush brush(c);
	g.FillPath(&brush, &path);
}

void StrokeRound(Gdiplus::Graphics& g, const RectF& r, float radius, const Color& c, float width)
{
	Gdiplus::GraphicsPath path;
	AddRoundRect(path, r, radius);
	Gdiplus::Pen pen(c, width);
	g.DrawPath(&pen, &path);
}

void FillCircle(Gdiplus::Graphics& g, const PointF& center, float radius, const Color& c)
{
	Gdiplus::SolidBrush brush(c);
	g.FillEllipse(&brush, center.X - radius, center.Y - radius, radius * 2.0f, radius * 2.0f);
}

void StrokeCircle(Gdiplus::Graphics& g, const PointF& center, float radius, const Color& c, float width)
{
	Gdiplus::Pen pen(c, width);
	g.DrawEllipse(&pen, center.X - radius, center.Y - radius, radius * 2.0f, radius * 2.0f);
}

void DrawStr(Gdiplus::Graphics& g, const CString& text, const Gdiplus::Font* font, const RectF& rc, const Color& c, Gdiplus::StringAlignment h = Gdiplus::StringAlignmentNear, Gdiplus::StringAlignment v = Gdiplus::StringAlignmentNear, bool wrap = true)
{
	if (!font)
		return;
	Gdiplus::StringFormat fmt;
	fmt.SetAlignment(h);
	fmt.SetLineAlignment(v);
	fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisWord);
	if (!wrap)
		fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
	Gdiplus::SolidBrush brush(c);
	g.DrawString(text, text.GetLength(), font, rc, &fmt, &brush);
}

float MeasureWidth(Gdiplus::Graphics& g, const CString& text, const Gdiplus::Font* font)
{
	if (!font || text.IsEmpty())
		return 0.0f;
	RectF bounds;
	Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
	fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
	g.MeasureString(text, text.GetLength(), font, PointF(0.0f, 0.0f), &fmt, &bounds);
	return bounds.Width;
}

// rectangle of text line i of a document card
RectF DocLine(const RectF& doc, int i, int lines, float scale)
{
	const float top = doc.Y + 30.0f * scale;
	const float h = (doc.Height - 40.0f * scale) / lines;
	return RectF(doc.X + 10.0f * scale, top + h * i, doc.Width - 20.0f * scale, h);
}

void SetupGraphics(Gdiplus::Graphics& g)
{
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
	g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
	g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
}
} // namespace

IMPLEMENT_DYNAMIC(CLearnGitDlg, CResizableStandAloneDialog)

CLearnGitDlg::CLearnGitDlg(CWnd* pParent /*=nullptr*/)
	: CResizableStandAloneDialog(CLearnGitDlg::IDD, pParent)
{
}

CLearnGitDlg::~CLearnGitDlg()
{
}

BEGIN_MESSAGE_MAP(CLearnGitDlg, CResizableStandAloneDialog)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_SIZE()
	ON_WM_TIMER()
	ON_WM_MOUSEMOVE()
	ON_WM_MOUSELEAVE()
	ON_WM_LBUTTONUP()
	ON_WM_MOUSEWHEEL()
	ON_WM_SETCURSOR()
	ON_WM_DESTROY()
END_MESSAGE_MAP()

CString CLearnGitDlg::TopicForDialog(UINT nIDTemplate)
{
	switch (nIDTemplate)
	{
	case IDD_CREATEREPO:		return L"repo";
	case IDD_CLONE:				return L"clone";
	case IDD_CHANGEDFILES:		return L"status";
	case IDD_ADD:				return L"add";
	case IDD_COMMITDLG:			return L"commit";
	case IDD_LOGMESSAGE:		return L"log";
	case IDD_WORKSPACE:			return L"log";
	case IDD_NEW_BRANCH_TAG:	return L"branch";
	case IDD_PUSH:				return L"push";
	case IDD_SYNC:				return L"push";
	case IDD_PULLFETCH:			return L"pull";
	case IDD_GITSWITCH:			return L"switch";
	case IDD_MERGE:				return L"merge";
	case IDD_REBASE:			return L"rebase";
	case IDD_RESOLVE:			return L"conflict";
	case IDD_RESOLVE_CONFLICT:	return L"conflict";
	case IDD_STASH:				return L"stash";
	case IDD_REVERT:			return L"revert";
	case IDD_RESET:				return L"reset";
	default:					return L"";
	}
}

BOOL CLearnGitDlg::OnInitDialog()
{
	CResizableStandAloneDialog::OnInitDialog();

	BOOL bAnimations = TRUE;
	if (SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &bAnimations, 0))
		m_bReduceMotion = !bAnimations;

	for (LPCWSTR name : { L"Segoe Fluent Icons", L"Segoe MDL2 Assets" })
	{
		Gdiplus::FontFamily family(name);
		if (family.IsAvailable())
		{
			m_sIconFont = name;
			break;
		}
	}
	UpdateFonts();

	int initial = 0;
	for (int i = 0; i < TOPIC_COUNT; ++i)
	{
		if (m_sTopic.CompareNoCase(topics[i].key) == 0)
			initial = i;
	}

	SetMinTrackSize(CSize(static_cast<int>(S(900)), static_cast<int>(S(640))));
	EnableSaveRestore(L"LearnGitDlg");

	SelectTopic(initial);
	SetTimer(ANIM_TIMER, ANIM_INTERVAL, nullptr);

	return FALSE;
}

void CLearnGitDlg::OnDestroy()
{
	KillTimer(ANIM_TIMER);
	CResizableStandAloneDialog::OnDestroy();
}

void CLearnGitDlg::UpdateFonts()
{
	m_scale = CDPIAware::Instance().GetDPI(GetSafeHwnd()) / 96.0f;
	if (m_scale <= 0.0f)
		m_scale = 1.0f;

	m_family = std::make_unique<Gdiplus::FontFamily>(L"Segoe UI");
	if (!m_family->IsAvailable())
		m_family.reset(Gdiplus::FontFamily::GenericSansSerif()->Clone());
	m_familyIcons.reset();
	if (!m_sIconFont.IsEmpty())
		m_familyIcons = std::make_unique<Gdiplus::FontFamily>(m_sIconFont);

	auto make = [this](float px, int style) { return std::make_unique<Gdiplus::Font>(m_family.get(), S(px), style, Gdiplus::UnitPixel); };
	m_fontAppTitle = make(21.0f, Gdiplus::FontStyleBold);
	m_fontTitle = make(29.0f, Gdiplus::FontStyleBold);
	m_fontTagline = make(15.5f, Gdiplus::FontStyleRegular);
	m_fontGroup = make(11.0f, Gdiplus::FontStyleBold);
	m_fontItem = make(13.5f, Gdiplus::FontStyleRegular);
	m_fontItemBold = make(13.5f, Gdiplus::FontStyleBold);
	m_fontCardHead = make(12.5f, Gdiplus::FontStyleBold);
	m_fontBody = make(14.0f, Gdiplus::FontStyleRegular);
	m_fontKid = make(15.5f, Gdiplus::FontStyleRegular);
	m_fontSmall = make(12.0f, Gdiplus::FontStyleRegular);
	m_fontButton = make(13.5f, Gdiplus::FontStyleBold);

	m_fontMono.reset();
	for (LPCWSTR name : { L"Cascadia Mono", L"Consolas" })
	{
		Gdiplus::FontFamily mono(name);
		if (mono.IsAvailable())
		{
			m_fontMono = std::make_unique<Gdiplus::Font>(&mono, S(12.5f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
			break;
		}
	}
	if (!m_fontMono)
		m_fontMono = make(12.5f, Gdiplus::FontStyleRegular);
}

CLearnGitDlg::Palette CLearnGitDlg::GetPalette() const
{
	Palette p;
	if (CTheme::Instance().IsHighContrastMode())
	{
		p.bg = FromCOLORREF(GetSysColor(COLOR_WINDOW));
		p.sidebar = p.bg;
		p.card = p.bg;
		p.text = FromCOLORREF(GetSysColor(COLOR_WINDOWTEXT));
		p.muted = FromCOLORREF(GetSysColor(COLOR_GRAYTEXT));
		p.border = p.text;
		p.hover = FromCOLORREF(GetSysColor(COLOR_HIGHLIGHT));
		p.selected = FromCOLORREF(GetSysColor(COLOR_HIGHLIGHT));
	}
	else if (CTheme::Instance().IsDarkTheme())
	{
		p.bg = Color(0xFF202020);
		p.sidebar = Color(0xFF1A1A1A);
		p.card = Color(0xFF2B2B2B);
		p.text = Color(0xFFF3F4F6);
		p.muted = Color(0xFFA3A3A3);
		p.border = Color(0xFF3A3A3A);
		p.hover = Color(0xFF2A2A2A);
		p.selected = Color(0xFF323232);
	}
	else
	{
		p.bg = Color(0xFFF7F8FA);
		p.sidebar = Color(0xFFEEF1F5);
		p.card = Color(0xFFFFFFFF);
		p.text = Color(0xFF1F2937);
		p.muted = Color(0xFF6B7280);
		p.border = Color(0xFFE5E7EB);
		p.hover = Color(0xFFE2E7EE);
		p.selected = Color(0xFFFFFFFF);
	}
	return p;
}

void CLearnGitDlg::SetTheme(bool bDark)
{
	CResizableStandAloneDialog::SetTheme(bDark);
	InvalidateStatic();
}

void CLearnGitDlg::SelectTopic(int index)
{
	m_topic = std::clamp(index, 0, TOPIC_COUNT - 1);
	m_animStart = GetTickCount64();

	CString title = LoadStr(IDS_LEARNGIT_TITLE);
	title += L" - ";
	title += LoadStr(topics[m_topic].titleId);
	SetWindowText(title);

	Layout();
	// make sure the selected entry is visible in the sidebar
	if (m_topic < static_cast<int>(m_itemRects.size()))
	{
		const CRect& item = m_itemRects[m_topic];
		if (item.top < m_rcSidebarList.top)
			m_sidebarScroll -= m_rcSidebarList.top - item.top + static_cast<int>(S(36));
		else if (item.bottom > m_rcSidebarList.bottom)
			m_sidebarScroll += item.bottom - m_rcSidebarList.bottom + static_cast<int>(S(8));
		Layout();
	}
	InvalidateStatic();
}

void CLearnGitDlg::Layout()
{
	CRect rc;
	GetClientRect(&rc);
	const int sw = static_cast<int>(S(268));
	m_rcSidebar = CRect(0, 0, sw, rc.bottom);
	m_rcSidebarList = CRect(0, static_cast<int>(S(104)), sw, rc.bottom - static_cast<int>(S(70)));

	// compute content height first, then clamp the scroll position
	int contentHeight = 0;
	{
		int group = -1;
		for (const auto& topic : topics)
		{
			if (topic.group != group)
			{
				group = topic.group;
				contentHeight += static_cast<int>(S(32));
			}
			contentHeight += static_cast<int>(S(40));
		}
		contentHeight += static_cast<int>(S(8));
	}
	m_sidebarContentHeight = contentHeight;
	const int maxScroll = (std::max)(0, contentHeight - m_rcSidebarList.Height());
	m_sidebarScroll = std::clamp(m_sidebarScroll, 0, maxScroll);

	m_itemRects.assign(TOPIC_COUNT, CRect());
	m_groupRects.assign(GROUP_COUNT, CRect());
	int y = m_rcSidebarList.top - m_sidebarScroll;
	int group = -1;
	for (int i = 0; i < TOPIC_COUNT; ++i)
	{
		if (topics[i].group != group)
		{
			group = topics[i].group;
			m_groupRects[group] = CRect(static_cast<int>(S(22)), y + static_cast<int>(S(8)), sw - static_cast<int>(S(12)), y + static_cast<int>(S(32)));
			y += static_cast<int>(S(32));
		}
		m_itemRects[i] = CRect(static_cast<int>(S(10)), y + static_cast<int>(S(2)), sw - static_cast<int>(S(10)), y + static_cast<int>(S(38)));
		y += static_cast<int>(S(40));
	}

	const int left = sw + static_cast<int>(S(32));
	const int right = (std::max)(left + 100, static_cast<int>(rc.right) - static_cast<int>(S(32)));
	m_rcHero = CRect(left, static_cast<int>(S(24)), right, static_cast<int>(S(24 + 112)));
	m_rcFooter = CRect(left, rc.bottom - static_cast<int>(S(76)), right, rc.bottom - static_cast<int>(S(18)));
	const int sceneTop = m_rcHero.bottom + static_cast<int>(S(18));
	const int avail = m_rcFooter.top - static_cast<int>(S(18)) - sceneTop;
	const int sceneH = std::clamp(static_cast<int>(avail * 0.52f), static_cast<int>(S(170)), static_cast<int>(S(340)));
	m_rcScene = CRect(left, sceneTop, right, sceneTop + sceneH);
	m_rcCards = CRect(left, m_rcScene.bottom + static_cast<int>(S(18)), right, m_rcFooter.top - static_cast<int>(S(14)));

	const int bh = static_cast<int>(S(42));
	const int by = m_rcFooter.CenterPoint().y - bh / 2;
	m_rcTry = CRect(right - static_cast<int>(S(184)), by, right, by + bh);
	m_rcNext = CRect(m_rcTry.left - static_cast<int>(S(12 + 150)), by, m_rcTry.left - static_cast<int>(S(12)), by + bh);
	m_rcPrev = CRect(m_rcNext.left - static_cast<int>(S(8 + 160)), by, m_rcNext.left - static_cast<int>(S(8)), by + bh);
}

void CLearnGitDlg::InvalidateStatic()
{
	m_bCacheValid = false;
	if (GetSafeHwnd())
		Invalidate(FALSE);
}

bool CLearnGitDlg::CanTry(int index, UINT* hintId) const
{
	const auto& topic = topics[index];
	UINT hint = 0;
	bool ok = false;
	if (!topic.command)
		hint = IDS_LEARNGIT_TRYHINT_NONE;
	else
	{
		switch (topic.req)
		{
		case Req::None:
			ok = true;
			break;
		case Req::Folder:
			ok = !m_sPath.IsEmpty() && PathIsDirectory(m_sPath);
			hint = IDS_LEARNGIT_TRYHINT_REPO;
			break;
		case Req::Repo:
			ok = !m_sPath.IsEmpty() && GitAdminDir::HasAdminDir(m_sPath);
			hint = IDS_LEARNGIT_TRYHINT_REPO;
			break;
		case Req::File:
			ok = !m_sPath.IsEmpty() && !PathIsDirectory(m_sPath) && GitAdminDir::HasAdminDir(m_sPath);
			hint = IDS_LEARNGIT_TRYHINT_FILE;
			break;
		}
	}
	if (hintId)
		*hintId = ok ? 0 : hint;
	return ok;
}

void CLearnGitDlg::TryIt()
{
	if (!CanTry(m_topic, nullptr))
		return;
	const auto& topic = topics[m_topic];
	CString cmd = L"/command:";
	cmd += topic.command;
	if (!m_sPath.IsEmpty())
	{
		CString path = m_sPath;
		path.TrimRight(L'\\');
		if (path.GetLength() == 2 && path[1] == L':')
			path += L'\\'; // keep drive roots valid
		cmd += L" /path:\"";
		cmd += path;
		cmd += L'"';
	}
	CCommonAppUtils::RunTortoiseGitProc(cmd);
}

BOOL CLearnGitDlg::PreTranslateMessage(MSG* pMsg)
{
	if (pMsg->message == WM_KEYDOWN)
	{
		switch (pMsg->wParam)
		{
		case VK_UP:
		case VK_LEFT:
		case VK_PRIOR:
			SelectTopic(m_topic - 1);
			return TRUE;
		case VK_DOWN:
		case VK_RIGHT:
		case VK_NEXT:
			SelectTopic(m_topic + 1);
			return TRUE;
		case VK_HOME:
			SelectTopic(0);
			return TRUE;
		case VK_END:
			SelectTopic(TOPIC_COUNT - 1);
			return TRUE;
		case VK_RETURN:
			TryIt();
			return TRUE;
		case VK_F1:
			if (GetKeyState(VK_SHIFT) & 0x8000)
				return TRUE; // we are the guide already
			break;
		}
	}
	return CResizableStandAloneDialog::PreTranslateMessage(pMsg);
}

BOOL CLearnGitDlg::OnEraseBkgnd(CDC* /*pDC*/)
{
	return TRUE;
}

void CLearnGitDlg::OnSize(UINT nType, int cx, int cy)
{
	CResizableStandAloneDialog::OnSize(nType, cx, cy);
	if (!GetSafeHwnd() || !m_family)
		return;
	const float scale = CDPIAware::Instance().GetDPI(GetSafeHwnd()) / 96.0f;
	if (scale > 0.0f && std::fabs(scale - m_scale) > 0.001f)
		UpdateFonts();
	Layout();
	InvalidateStatic();
}

void CLearnGitDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == ANIM_TIMER)
	{
		if (!m_bReduceMotion && IsWindowVisible() && !IsIconic())
			InvalidateRect(&m_rcScene, FALSE);
		return;
	}
	CResizableStandAloneDialog::OnTimer(nIDEvent);
}

void CLearnGitDlg::OnMouseMove(UINT nFlags, CPoint point)
{
	if (!m_bTracking)
	{
		TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, GetSafeHwnd(), 0 };
		m_bTracking = !!TrackMouseEvent(&tme);
	}

	Hot hot = Hot::None;
	int hotItem = -1;
	if (m_rcSidebarList.PtInRect(point))
	{
		for (int i = 0; i < TOPIC_COUNT; ++i)
		{
			if (m_itemRects[i].PtInRect(point))
			{
				hot = Hot::Item;
				hotItem = i;
				break;
			}
		}
	}
	else if (m_rcPrev.PtInRect(point) && m_topic > 0)
		hot = Hot::Prev;
	else if (m_rcNext.PtInRect(point) && m_topic < TOPIC_COUNT - 1)
		hot = Hot::Next;
	else if (m_rcTry.PtInRect(point) && CanTry(m_topic, nullptr))
		hot = Hot::Try;

	if (hot != m_hot || hotItem != m_hotItem)
	{
		m_hot = hot;
		m_hotItem = hotItem;
		InvalidateStatic();
	}
	CResizableStandAloneDialog::OnMouseMove(nFlags, point);
}

void CLearnGitDlg::OnMouseLeave()
{
	m_bTracking = false;
	if (m_hot != Hot::None)
	{
		m_hot = Hot::None;
		m_hotItem = -1;
		InvalidateStatic();
	}
	CResizableStandAloneDialog::OnMouseLeave();
}

void CLearnGitDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
	switch (m_hot)
	{
	case Hot::Item:
		if (m_hotItem >= 0)
			SelectTopic(m_hotItem);
		break;
	case Hot::Prev:
		SelectTopic(m_topic - 1);
		break;
	case Hot::Next:
		SelectTopic(m_topic + 1);
		break;
	case Hot::Try:
		TryIt();
		break;
	default:
		break;
	}
	CResizableStandAloneDialog::OnLButtonUp(nFlags, point);
}

BOOL CLearnGitDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	CPoint client = pt;
	ScreenToClient(&client);
	if (m_rcSidebar.PtInRect(client))
	{
		m_sidebarScroll -= static_cast<int>(zDelta * S(40) / WHEEL_DELTA);
		Layout();
		InvalidateStatic();
		return TRUE;
	}
	if (zDelta > 0)
		SelectTopic(m_topic - 1);
	else if (zDelta < 0)
		SelectTopic(m_topic + 1);
	return CResizableStandAloneDialog::OnMouseWheel(nFlags, zDelta, pt);
}

BOOL CLearnGitDlg::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
	if (nHitTest == HTCLIENT && m_hot != Hot::None)
	{
		SetCursor(::LoadCursor(nullptr, IDC_HAND));
		return TRUE;
	}
	return CResizableStandAloneDialog::OnSetCursor(pWnd, nHitTest, message);
}

void CLearnGitDlg::OnPaint()
{
	CPaintDC dc(this);
	CRect rc;
	GetClientRect(&rc);
	if (rc.IsRectEmpty())
		return;

	if (!m_bCacheValid || m_cacheSize != rc.Size() || !m_cache.GetSafeHandle())
	{
		m_cache.DeleteObject();
		m_cache.CreateCompatibleBitmap(&dc, rc.Width(), rc.Height());
		m_cacheSize = rc.Size();
		CDC cacheDC;
		cacheDC.CreateCompatibleDC(&dc);
		CBitmap* pOld = cacheDC.SelectObject(&m_cache);
		{
			Gdiplus::Graphics g(cacheDC.GetSafeHdc());
			SetupGraphics(g);
			RenderStatic(g);
		}
		cacheDC.SelectObject(pOld);
		m_bCacheValid = true;
	}

	CDC frameDC;
	frameDC.CreateCompatibleDC(&dc);
	CBitmap frame;
	frame.CreateCompatibleBitmap(&dc, rc.Width(), rc.Height());
	CBitmap* pOldFrame = frameDC.SelectObject(&frame);
	{
		CDC cacheDC;
		cacheDC.CreateCompatibleDC(&dc);
		CBitmap* pOld = cacheDC.SelectObject(&m_cache);
		frameDC.BitBlt(0, 0, rc.Width(), rc.Height(), &cacheDC, 0, 0, SRCCOPY);
		cacheDC.SelectObject(pOld);
	}
	{
		Gdiplus::Graphics g(frameDC.GetSafeHdc());
		SetupGraphics(g);
		CRect inner = m_rcScene;
		inner.DeflateRect(static_cast<int>(S(2)), static_cast<int>(S(2)));
		RectF scene = ToRectF(inner);
		g.SetClip(scene);
		double t = (GetTickCount64() - m_animStart) / 1000.0;
		if (m_bReduceMotion)
			t = 2.6; // a representative, still frame
		DrawScene(g, scene, t);
		g.ResetClip();
	}
	dc.BitBlt(0, 0, rc.Width(), rc.Height(), &frameDC, 0, 0, SRCCOPY);
	frameDC.SelectObject(pOldFrame);
}

void CLearnGitDlg::RenderStatic(Gdiplus::Graphics& g)
{
	const Palette pal = GetPalette();
	g.Clear(pal.bg);
	DrawSidebar(g, pal);
	DrawHero(g, pal);

	// scene card (its animated content is drawn on every frame)
	RectF scene = ToRectF(m_rcScene);
	FillRound(g, scene, S(16), pal.card);
	StrokeRound(g, scene, S(16), pal.border, S(1));

	DrawCards(g, pal);
	DrawFooter(g, pal);
}

void CLearnGitDlg::DrawTopicIcon(Gdiplus::Graphics& g, int index, const RectF& rc, bool large)
{
	const Color color = TopicColor(index);
	const PointF c(rc.X + rc.Width / 2.0f, rc.Y + rc.Height / 2.0f);
	const float r = rc.Width / 2.0f;
	Gdiplus::LinearGradientBrush grad(rc, Mix(color, Color(0xFFFFFFFF), 0.18f), color, Gdiplus::LinearGradientModeForwardDiagonal);
	g.FillEllipse(&grad, rc);
	const Color white(0xFFFFFFFF);
	if (topics[index].glyph)
	{
		DrawGlyph(g, topics[index].glyph, rc, white, rc.Height * 0.46f);
		return;
	}
	// custom drawn mini graphs for branch / merge / rebase
	const float w = (std::max)(1.5f, r * (large ? 0.10f : 0.13f));
	Gdiplus::Pen pen(white, w);
	pen.SetStartCap(Gdiplus::LineCapRound);
	pen.SetEndCap(Gdiplus::LineCapRound);
	const float dot = r * 0.14f;
	const float x0 = c.X - r * 0.32f, x1 = c.X + r * 0.32f;
	const float yTop = c.Y - r * 0.42f, yBottom = c.Y + r * 0.42f;
	const CString key = topics[index].key;
	if (key == L"branch")
	{
		g.DrawLine(&pen, x0, yBottom, x0, yTop);
		g.DrawBezier(&pen, PointF(x0, c.Y + r * 0.15f), PointF(x0, c.Y - r * 0.15f), PointF(x1, c.Y), PointF(x1, yTop));
		FillCircle(g, PointF(x0, yTop), dot, white);
		FillCircle(g, PointF(x1, yTop), dot, white);
		FillCircle(g, PointF(x0, yBottom), dot, white);
	}
	else if (key == L"merge")
	{
		g.DrawLine(&pen, x0, yBottom, x0, yTop);
		g.DrawBezier(&pen, PointF(x1, yBottom), PointF(x1, c.Y), PointF(x0, c.Y), PointF(x0, c.Y - r * 0.15f));
		FillCircle(g, PointF(x0, yTop), dot * 1.25f, white);
		FillCircle(g, PointF(x1, yBottom), dot, white);
		FillCircle(g, PointF(x0, yBottom), dot, white);
	}
	else // rebase
	{
		g.DrawLine(&pen, x0, yBottom, x0, yTop);
		Gdiplus::AdjustableArrowCap cap(3.0f, 3.0f, TRUE);
		Gdiplus::Pen arrow(white, w);
		arrow.SetCustomEndCap(&cap);
		g.DrawBezier(&arrow, PointF(x1, yBottom), PointF(x1 + r * 0.2f, c.Y), PointF(x1, c.Y - r * 0.1f), PointF(x0 + r * 0.25f, yTop));
		FillCircle(g, PointF(x0, yTop), dot, white);
		FillCircle(g, PointF(x0, yBottom), dot, white);
	}
}

void CLearnGitDlg::DrawSidebar(Gdiplus::Graphics& g, const Palette& pal)
{
	RectF side = ToRectF(m_rcSidebar);
	{
		Gdiplus::SolidBrush brush(pal.sidebar);
		g.FillRectangle(&brush, side);
		Gdiplus::Pen pen(pal.border, S(1));
		g.DrawLine(&pen, side.GetRight() - S(0.5f), side.Y, side.GetRight() - S(0.5f), side.GetBottom());
	}

	// header: logo + title
	RectF logo(S(22), S(26), S(46), S(46));
	Gdiplus::LinearGradientBrush logoBrush(logo, Color(colBlue), Color(colViolet), Gdiplus::LinearGradientModeForwardDiagonal);
	Gdiplus::GraphicsPath logoPath;
	AddRoundRect(logoPath, logo, S(13));
	g.FillPath(&logoBrush, &logoPath);
	DrawGlyph(g, 0xE82D, logo, Color(0xFFFFFFFF), S(22));
	DrawStr(g, LoadStr(IDS_LEARNGIT_TITLE), m_fontAppTitle.get(), RectF(S(80), S(24), side.Width - S(90), S(28)), pal.text, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentNear, false);
	DrawStr(g, LoadStr(IDS_LEARNGIT_SUBTITLE), m_fontSmall.get(), RectF(S(80), S(52), side.Width - S(90), S(36)), pal.muted);

	// topics
	const auto state = g.Save();
	g.SetClip(ToRectF(m_rcSidebarList));
	for (int grp = 0; grp < GROUP_COUNT; ++grp)
	{
		CString text = LoadStr(IDS_LEARNGIT_GROUP_START + grp);
		text.MakeUpper();
		DrawStr(g, text, m_fontGroup.get(), ToRectF(m_groupRects[grp]), pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, false);
	}
	for (int i = 0; i < TOPIC_COUNT; ++i)
	{
		RectF item = ToRectF(m_itemRects[i]);
		const bool selected = (i == m_topic);
		const bool hot = (m_hot == Hot::Item && m_hotItem == i);
		if (selected)
		{
			FillRound(g, item, S(10), pal.selected);
			if (!CTheme::Instance().IsDarkTheme())
				StrokeRound(g, item, S(10), pal.border, S(1));
			FillRound(g, RectF(item.X + S(3), item.Y + S(9), S(4), item.Height - S(18)), S(2), TopicColor(i));
		}
		else if (hot)
			FillRound(g, item, S(10), pal.hover);

		RectF icon(item.X + S(14), item.Y + (item.Height - S(26)) / 2.0f, S(26), S(26));
		DrawTopicIcon(g, i, icon, false);
		RectF label(icon.GetRight() + S(12), item.Y, item.GetRight() - icon.GetRight() - S(18), item.Height);
		DrawStr(g, LoadStr(topics[i].titleId), selected ? m_fontItemBold.get() : m_fontItem.get(), label, selected ? pal.text : Mix(pal.text, pal.muted, 0.25f), Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, false);
	}
	g.Restore(state);

	// fade at the edges of the scrolled list
	if (m_sidebarScroll > 0)
	{
		RectF fade(0.0f, static_cast<REAL>(m_rcSidebarList.top), side.Width - S(1), S(18));
		Gdiplus::LinearGradientBrush fb(fade, pal.sidebar, Alpha(pal.sidebar, 0), Gdiplus::LinearGradientModeVertical);
		g.FillRectangle(&fb, fade);
	}

	// keyboard hint at the bottom
	RectF hint(S(22), static_cast<REAL>(m_rcSidebarList.bottom) + S(10), side.Width - S(40), S(52));
	DrawGlyph(g, 0xE765, RectF(hint.X, hint.Y, S(18), S(18)), pal.muted, S(14));
	DrawStr(g, LoadStr(IDS_LEARNGIT_KEYS), m_fontSmall.get(), RectF(hint.X + S(24), hint.Y, hint.Width - S(24), hint.Height), pal.muted);
}

void CLearnGitDlg::DrawHero(Gdiplus::Graphics& g, const Palette& pal)
{
	const Color color = TopicColor(m_topic);
	RectF hero = ToRectF(m_rcHero);
	Gdiplus::GraphicsPath path;
	AddRoundRect(path, hero, S(18));
	Gdiplus::LinearGradientBrush brush(hero, Mix(pal.card, color, CTheme::Instance().IsDarkTheme() ? 0.28f : 0.16f), pal.card, Gdiplus::LinearGradientModeHorizontal);
	g.FillPath(&brush, &path);
	Gdiplus::Pen border(Alpha(color, 90), S(1));
	g.DrawPath(&border, &path);

	// decorative bubbles on the right
	const auto state = g.Save();
	g.SetClip(&path);
	FillCircle(g, PointF(hero.GetRight() - S(40), hero.Y + S(10)), S(70), Alpha(color, 22));
	FillCircle(g, PointF(hero.GetRight() - S(140), hero.GetBottom() + S(10)), S(46), Alpha(color, 16));
	g.Restore(state);

	RectF icon(hero.X + S(24), hero.Y + (hero.Height - S(68)) / 2.0f, S(68), S(68));
	FillCircle(g, PointF(icon.X + icon.Width / 2.0f, icon.Y + icon.Height / 2.0f + S(3)), icon.Width / 2.0f, Alpha(color, 50)); // soft shadow
	DrawTopicIcon(g, m_topic, icon, true);

	const float textX = icon.GetRight() + S(22);
	const CString title = LoadStr(topics[m_topic].titleId);
	RectF titleRc(textX, hero.Y + S(18), hero.GetRight() - textX - S(20), S(40));
	DrawStr(g, title, m_fontTitle.get(), titleRc, pal.text, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentNear, false);

	// git command chip next to the title
	const float titleW = MeasureWidth(g, title, m_fontTitle.get());
	const CString chip = topics[m_topic].gitCmd;
	const float chipW = MeasureWidth(g, chip, m_fontMono.get()) + S(20);
	float chipX = textX + titleW + S(16);
	if (chipX + chipW < hero.GetRight() - S(16))
	{
		RectF chipRc(chipX, titleRc.Y + S(8), chipW, S(24));
		FillRound(g, chipRc, S(12), Alpha(color, CTheme::Instance().IsDarkTheme() ? 70 : 40));
		DrawStr(g, chip, m_fontMono.get(), chipRc, CTheme::Instance().IsDarkTheme() ? Mix(color, Color(0xFFFFFFFF), 0.55f) : Mix(color, Color(0xFF000000), 0.35f), Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter, false);
	}

	RectF tag(textX, titleRc.GetBottom() + S(4), hero.GetRight() - textX - S(20), S(28));
	DrawStr(g, LoadStr(topics[m_topic].titleId + 1), m_fontTagline.get(), tag, pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentNear, false);
}

void CLearnGitDlg::DrawCards(Gdiplus::Graphics& g, const Palette& pal)
{
	const Color color = TopicColor(m_topic);
	RectF area = ToRectF(m_rcCards);
	if (area.Height < S(40))
		return;
	const float gap = S(16);
	const float kidW = (area.Width - 2.0f * gap) * 0.40f;
	const float otherW = (area.Width - 2.0f * gap - kidW) / 2.0f;

	struct Card { UINT headId; wchar_t glyph; UINT bodyId; float x; float w; bool kid; };
	const Card cards[] = {
		{ IDS_LEARNGIT_KID, 0xE76E, topics[m_topic].titleId + 2, area.X, kidW, true },
		{ IDS_LEARNGIT_WHEN, 0xE823, topics[m_topic].titleId + 3, area.X + kidW + gap, otherW, false },
		{ IDS_LEARNGIT_TIP, 0xE82F, topics[m_topic].titleId + 4, area.X + kidW + gap + otherW + gap, otherW, false },
	};
	for (const auto& card : cards)
	{
		RectF rc(card.x, area.Y, card.w, area.Height);
		if (card.kid)
		{
			FillRound(g, rc, S(16), Mix(pal.card, color, CTheme::Instance().IsDarkTheme() ? 0.16f : 0.08f));
			StrokeRound(g, rc, S(16), Alpha(color, 110), S(1.2f));
		}
		else
		{
			FillRound(g, rc, S(16), pal.card);
			StrokeRound(g, rc, S(16), pal.border, S(1));
		}
		RectF iconRc(rc.X + S(18), rc.Y + S(16), S(28), S(28));
		FillRound(g, iconRc, S(8), Alpha(color, card.kid ? 255 : 40));
		DrawGlyph(g, card.glyph, iconRc, card.kid ? Color(0xFFFFFFFF) : color, S(15));
		DrawStr(g, LoadStr(card.headId), m_fontCardHead.get(), RectF(iconRc.GetRight() + S(10), iconRc.Y, rc.Width - S(70), iconRc.Height), card.kid ? Mix(color, pal.text, 0.35f) : pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, false);
		RectF body(rc.X + S(18), iconRc.GetBottom() + S(12), rc.Width - S(36), rc.GetBottom() - iconRc.GetBottom() - S(26));
		DrawStr(g, LoadStr(card.bodyId), card.kid ? m_fontKid.get() : m_fontBody.get(), body, pal.text);
	}
}

void CLearnGitDlg::DrawButton(Gdiplus::Graphics& g, const CRect& rc, const CString& text, bool primary, bool enabled, bool hot, const Palette& pal)
{
	RectF r = ToRectF(rc);
	const Color color = TopicColor(m_topic);
	Color fill, textColor;
	if (primary)
	{
		if (!enabled)
		{
			fill = Mix(pal.card, pal.border, 0.6f);
			textColor = pal.muted;
		}
		else
		{
			fill = hot ? Mix(color, Color(0xFFFFFFFF), 0.15f) : color;
			textColor = Color(0xFFFFFFFF);
			FillRound(g, RectF(r.X, r.Y + S(3), r.Width, r.Height), S(12), Alpha(color, 60)); // shadow
		}
		FillRound(g, r, S(12), fill);
	}
	else
	{
		fill = hot ? pal.hover : pal.card;
		textColor = enabled ? pal.text : Alpha(pal.muted, 120);
		FillRound(g, r, S(12), fill);
		StrokeRound(g, r, S(12), pal.border, S(1));
	}
	DrawStr(g, text, m_fontButton.get(), r, textColor, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter, false);
}

void CLearnGitDlg::DrawFooter(Gdiplus::Graphics& g, const Palette& pal)
{
	const Color color = TopicColor(m_topic);
	RectF footer = ToRectF(m_rcFooter);

	CString progress;
	progress.Format(LoadStr(IDS_LEARNGIT_PROGRESS), m_topic + 1, TOPIC_COUNT);
	DrawStr(g, progress, m_fontSmall.get(), RectF(footer.X, footer.Y + S(4), S(300), S(20)), pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentNear, false);

	// progress dots, squeezed to fit left of the buttons
	const float dotsAvail = static_cast<float>(m_rcPrev.left) - S(20) - footer.X;
	float dotStep = S(13);
	const float dotsNeeded = (TOPIC_COUNT - 1) * dotStep + S(26);
	if (dotsNeeded > dotsAvail && dotsAvail > 0.0f)
		dotStep = (std::max)(S(5), (dotsAvail - S(26)) / (TOPIC_COUNT - 1));
	const float dotR = (std::min)(S(3.5f), dotStep * 0.32f);
	float x = footer.X;
	const float y = footer.Y + S(36);
	for (int i = 0; i < TOPIC_COUNT; ++i)
	{
		if (i == m_topic)
		{
			FillRound(g, RectF(x, y - S(4), S(20), S(8)), S(4), color);
			x += S(26);
		}
		else
		{
			FillCircle(g, PointF(x + dotR, y), dotR, i < m_topic ? Alpha(TopicColor(i), 170) : pal.border);
			x += dotStep;
		}
	}

	// hint why "try it" is not available
	UINT hintId = 0;
	const bool canTry = CanTry(m_topic, &hintId);
	if (!canTry && hintId)
	{
		const float hintX = footer.X + MeasureWidth(g, progress, m_fontSmall.get()) + S(14);
		const float hintW = m_rcPrev.left - S(16) - hintX;
		if (hintW > S(80))
		{
			DrawGlyph(g, 0xE946, RectF(hintX, footer.Y + S(4), S(16), S(18)), Color(colAmber), S(12));
			DrawStr(g, LoadStr(hintId), m_fontSmall.get(), RectF(hintX + S(20), footer.Y + S(4), hintW - S(20), S(20)), pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentNear, false);
		}
	}

	DrawButton(g, m_rcPrev, CString(L"‹  ") + LoadStr(IDS_LEARNGIT_PREV), false, m_topic > 0, m_hot == Hot::Prev, pal);
	DrawButton(g, m_rcNext, LoadStr(IDS_LEARNGIT_NEXT) + CString(L"  ›"), false, m_topic < TOPIC_COUNT - 1, m_hot == Hot::Next, pal);
	DrawButton(g, m_rcTry, CString(L"▶  ") + LoadStr(IDS_LEARNGIT_TRY), true, canTry, m_hot == Hot::Try, pal);
}

void CLearnGitDlg::DrawGlyph(Gdiplus::Graphics& g, wchar_t glyph, const RectF& rc, Color color, float emSize)
{
	if (!m_familyIcons || !glyph)
		return;
	Gdiplus::Font font(m_familyIcons.get(), emSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
	Gdiplus::StringFormat fmt;
	fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
	fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
	fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
	Gdiplus::SolidBrush brush(color);
	wchar_t text[2] = { glyph, 0 };
	g.DrawString(text, 1, &font, rc, &fmt, &brush);
}

void CLearnGitDlg::DrawPill(Gdiplus::Graphics& g, const PointF& center, const CString& text, Color fill, Color textColor)
{
	const float w = MeasureWidth(g, text, m_fontSmall.get()) + S(18);
	const float h = S(22);
	RectF rc(center.X - w / 2.0f, center.Y - h / 2.0f, w, h);
	FillRound(g, rc, h / 2.0f, fill);
	DrawStr(g, text, m_fontSmall.get(), rc, textColor, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter, false);
}

void CLearnGitDlg::DrawCommit(Gdiplus::Graphics& g, const PointF& pt, Color color, float scale, bool ghost)
{
	if (scale <= 0.01f)
		return;
	const Palette pal = GetPalette();
	const float r = S(9) * scale;
	if (ghost)
	{
		FillCircle(g, pt, r + S(3), pal.card);
		Gdiplus::Pen pen(Alpha(color, 120), S(2));
		pen.SetDashStyle(Gdiplus::DashStyleDot);
		g.DrawEllipse(&pen, pt.X - r, pt.Y - r, r * 2.0f, r * 2.0f);
		return;
	}
	FillCircle(g, pt, r + S(3), pal.card);
	FillCircle(g, pt, r, color);
	FillCircle(g, PointF(pt.X - r * 0.3f, pt.Y - r * 0.3f), r * 0.35f, Alpha(Color(0xFFFFFFFF), 90)); // highlight
}

void CLearnGitDlg::DrawZone(Gdiplus::Graphics& g, const RectF& rc, wchar_t glyph, const CString& label, Color color, bool active, float pulse)
{
	const Palette pal = GetPalette();
	const bool dark = CTheme::Instance().IsDarkTheme();
	Color fill = active ? Mix(pal.card, color, (dark ? 0.18f : 0.10f) + 0.12f * pulse) : Mix(pal.card, pal.bg, 0.6f);
	FillRound(g, rc, S(16), fill);
	StrokeRound(g, rc, S(16), active ? Alpha(color, 160 + static_cast<int>(95 * pulse)) : pal.border, active ? S(1.6f) : S(1));

	const float d = (std::min)(S(46), rc.Height * 0.42f);
	PointF c(rc.X + rc.Width / 2.0f, rc.Y + S(14) + d / 2.0f);
	if (pulse > 0.01f)
		StrokeCircle(g, c, d / 2.0f + S(4) + S(10) * pulse, Alpha(color, static_cast<int>(160 * (1.0f - pulse))), S(2));
	FillCircle(g, c, d / 2.0f, active ? color : Mix(pal.border, pal.card, 0.2f));
	DrawGlyph(g, glyph, RectF(c.X - d / 2.0f, c.Y - d / 2.0f, d, d), active ? Color(0xFFFFFFFF) : pal.muted, d * 0.45f);
	RectF labelRc(rc.X + S(6), c.Y + d / 2.0f + S(6), rc.Width - S(12), rc.GetBottom() - (c.Y + d / 2.0f + S(6)) - S(4));
	DrawStr(g, label, m_fontButton.get(), labelRc, active ? pal.text : pal.muted, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentNear);
}

void CLearnGitDlg::DrawDocument(Gdiplus::Graphics& g, const RectF& rc, Color accent, int lines, int highlightLine, Color highlight)
{
	const Palette pal = GetPalette();
	const bool dark = CTheme::Instance().IsDarkTheme();
	const Color paper = dark ? Color(0xFF363636) : Color(0xFFFFFFFF);
	FillRound(g, RectF(rc.X, rc.Y + S(4), rc.Width, rc.Height), S(10), Alpha(Color(0xFF000000), dark ? 70 : 22)); // shadow
	FillRound(g, rc, S(10), paper);
	StrokeRound(g, rc, S(10), Mix(paper, pal.border, 0.9f), S(1));
	// header bar
	FillRound(g, RectF(rc.X + S(10), rc.Y + S(10), rc.Width * 0.45f, S(8)), S(4), accent);
	for (int i = 0; i < lines; ++i)
	{
		RectF line = DocLine(rc, i, lines, m_scale);
		if (i == highlightLine)
			FillRound(g, RectF(line.X - S(4), line.Y + S(1), line.Width + S(8), line.Height - S(2)), S(4), highlight);
		const float w = line.Width * (0.55f + 0.4f * ((i * 37 % 10) / 10.0f));
		FillRound(g, RectF(line.X + S(4), line.Y + line.Height / 2.0f - S(3), w - S(8), S(6)), S(3), dark ? Color(0xFF555555) : Color(0xFFDADDE2));
	}
}

void CLearnGitDlg::DrawScene(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	switch (topics[m_topic].scene)
	{
	case SceneKind::Areas:		SceneAreas(g, rc, t); break;
	case SceneKind::Stash:		SceneStash(g, rc, t); break;
	case SceneKind::Graph:		SceneGraph(g, rc, t); break;
	case SceneKind::Diff:		SceneDiff(g, rc, t); break;
	case SceneKind::Status:		SceneStatus(g, rc, t); break;
	case SceneKind::Conflict:	SceneConflict(g, rc, t); break;
	case SceneKind::Blame:		SceneBlame(g, rc, t); break;
	}
}

// The four "places" of Git: working folder -> ready box (staging) -> local history -> server
void CLearnGitDlg::SceneAreas(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	enum Zone { Work, Stage, Local, Remote };
	const CString key = topics[m_topic].key;
	std::vector<std::pair<int, int>> hops;
	bool activeZone[4] = { false, false, false, false };
	bool tokenIsCommit = true;
	if (key == L"repo")
	{
		activeZone[Work] = activeZone[Local] = true;
	}
	else if (key == L"clone")
		hops = { { Remote, Local }, { Local, Work } };
	else if (key == L"add")
	{
		hops = { { Work, Stage } };
		tokenIsCommit = false;
	}
	else if (key == L"commit")
		hops = { { Stage, Local } };
	else if (key == L"push")
		hops = { { Local, Remote } };
	else if (key == L"fetch")
		hops = { { Remote, Local } };
	else if (key == L"pull")
		hops = { { Remote, Local }, { Local, Work } };
	else if (key == L"revert")
	{
		hops = { { Local, Work } };
		tokenIsCommit = false;
	}
	for (const auto& hop : hops)
		activeZone[hop.first] = activeZone[hop.second] = true;

	const Color color = TopicColor(m_topic);
	const wchar_t glyphs[4] = { 0xE8B7, 0xE7B8, 0xE81C, 0xE753 };
	const UINT labels[4] = { IDS_LEARNGIT_AREA_WORK, IDS_LEARNGIT_AREA_STAGE, IDS_LEARNGIT_AREA_LOCAL, IDS_LEARNGIT_AREA_REMOTE };
	const Color zoneColors[4] = { Color(colAmber), Color(colViolet), Color(colGreen), Color(colBlue) };

	const float margin = S(24);
	const float gap = S(22);
	const float zw = (rc.Width - 2.0f * margin - 3.0f * gap) / 4.0f;
	const float zh = (std::min)(rc.Height - S(86), S(150));
	const float zy = rc.GetBottom() - zh - S(18);
	RectF zones[4];
	for (int i = 0; i < 4; ++i)
		zones[i] = RectF(rc.X + margin + i * (zw + gap), zy, zw, zh);

	// timeline of the animation
	const double hopTime = 1.7;
	const double period = (std::max)(1.0, hops.size() * hopTime) + 1.1;
	const double local = std::fmod(t, period);
	const int currentHop = static_cast<int>(local / hopTime);
	float pulses[4] = { 0, 0, 0, 0 };
	if (hops.empty())
	{
		const float wave = 0.5f + 0.5f * std::sin(static_cast<float>(t) * 2.6f);
		pulses[Work] = wave;
		pulses[Local] = 1.0f - wave;
	}

	// arcs between zones
	auto arcPoints = [&](int from, int to, PointF& p0, PointF& c, PointF& p1)
	{
		p0 = PointF(zones[from].X + zones[from].Width / 2.0f, zones[from].Y - S(4));
		p1 = PointF(zones[to].X + zones[to].Width / 2.0f, zones[to].Y - S(4));
		c = PointF((p0.X + p1.X) / 2.0f, (std::max)(rc.Y + S(6), zones[from].Y - S(26) - std::fabs(p1.X - p0.X) * 0.35f));
	};
	for (size_t h = 0; h < hops.size(); ++h)
	{
		PointF p0, c, p1;
		arcPoints(hops[h].first, hops[h].second, p0, c, p1);
		Gdiplus::Pen pen(Alpha(color, 150), S(2.2f));
		pen.SetDashStyle(Gdiplus::DashStyleDash);
		pen.SetDashOffset(static_cast<REAL>(-t * 6.0));
		Gdiplus::AdjustableArrowCap cap(4.0f, 4.0f, TRUE);
		pen.SetCustomEndCap(&cap);
		// quadratic -> cubic bezier
		PointF c1(p0.X + 2.0f / 3.0f * (c.X - p0.X), p0.Y + 2.0f / 3.0f * (c.Y - p0.Y));
		PointF c2(p1.X + 2.0f / 3.0f * (c.X - p1.X), p1.Y + 2.0f / 3.0f * (c.Y - p1.Y));
		g.DrawBezier(&pen, p0, c1, c2, PointF(p1.X, p1.Y - S(2)));
	}

	// destination pulse
	if (!hops.empty())
	{
		if (currentHop < static_cast<int>(hops.size()))
		{
			const float u = static_cast<float>((local - currentHop * hopTime) / hopTime);
			if (u > 0.8f)
				pulses[hops[currentHop].second] = Seg(u, 0.8f, 1.0f);
		}
		else
			pulses[hops.back().second] = 1.0f - Seg(static_cast<float>(local - hops.size() * hopTime), 0.0f, 1.1f);
	}

	for (int i = 0; i < 4; ++i)
		DrawZone(g, zones[i], glyphs[i], LoadStr(labels[i]), activeZone[i] ? zoneColors[i] : color, activeZone[i], pulses[i]);

	// commit counter in "your history" for commit
	if (key == L"commit" || key == L"repo")
	{
		const RectF& z = zones[Local];
		const int dots = (key == L"commit" && currentHop >= 1) ? 4 : 3;
		const float spacing = S(16);
		const float startX = z.X + z.Width / 2.0f - (dots - 1) * spacing / 2.0f;
		const float dy = z.GetBottom() - S(14);
		Gdiplus::Pen line(Alpha(Color(colGreen), 160), S(2));
		g.DrawLine(&line, startX, dy, startX + (dots - 1) * spacing, dy);
		for (int i = 0; i < dots; ++i)
			FillCircle(g, PointF(startX + i * spacing, dy), S(4.5f), Color(colGreen));
	}

	// the moving token
	if (!hops.empty() && currentHop < static_cast<int>(hops.size()))
	{
		const float u = Ease(Seg(static_cast<float>((local - currentHop * hopTime) / hopTime), 0.1f, 0.85f));
		PointF p0, c, p1;
		arcPoints(hops[currentHop].first, hops[currentHop].second, p0, c, p1);
		p0.Y += S(30);
		p1.Y += S(30);
		const float iu = 1.0f - u;
		PointF pos(iu * iu * p0.X + 2.0f * iu * u * c.X + u * u * p1.X, iu * iu * p0.Y + 2.0f * iu * u * c.Y + u * u * p1.Y);
		if (tokenIsCommit)
		{
			FillCircle(g, PointF(pos.X, pos.Y + S(3)), S(15), Alpha(Color(0xFF000000), 40));
			FillCircle(g, pos, S(15), Color(0xFFFFFFFF));
			FillCircle(g, pos, S(11), color);
			DrawGlyph(g, 0xE73E, RectF(pos.X - S(11), pos.Y - S(11), S(22), S(22)), Color(0xFFFFFFFF), S(11));
		}
		else
			DrawDocument(g, RectF(pos.X - S(17), pos.Y - S(21), S(34), S(42)), color, 3, -1, color);
	}
}

void CLearnGitDlg::SceneStash(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	const Color color = TopicColor(m_topic);
	const float zw = (std::min)(rc.Width * 0.28f, S(220));
	const float zh = (std::min)(rc.Height - S(70), S(150));
	const float zy = rc.Y + (rc.Height - zh) / 2.0f + S(10);
	RectF work(rc.X + rc.Width * 0.22f - zw / 2.0f, zy, zw, zh);
	RectF drawer(rc.X + rc.Width * 0.78f - zw / 2.0f, zy, zw, zh);

	const float p = Phase(t, 4.4);
	const float out = Ease(Seg(p, 0.08f, 0.40f));
	const float back = Ease(Seg(p, 0.62f, 0.94f));
	const bool inDrawer = p >= 0.40f && p < 0.62f;
	DrawZone(g, work, 0xE8B7, LoadStr(IDS_LEARNGIT_AREA_WORK), Color(colAmber), true, back >= 1.0f ? 1.0f - Seg(p, 0.94f, 1.0f) : 0.0f);
	DrawZone(g, drawer, 0xE7B8, LoadStr(IDS_LEARNGIT_AREA_STASH), color, true, inDrawer ? 0.5f + 0.5f * std::sin(static_cast<float>(t) * 6.0f) : 0.0f);

	const PointF a(work.X + work.Width / 2.0f, work.Y + work.Height * 0.55f);
	const PointF b(drawer.X + drawer.Width / 2.0f, drawer.Y + drawer.Height * 0.55f);
	// arcs: going out above, coming back below
	{
		Gdiplus::Pen pen(Alpha(color, 120), S(2));
		pen.SetDashStyle(Gdiplus::DashStyleDash);
		g.DrawBezier(&pen, PointF(work.GetRight(), work.Y + S(20)), PointF(work.GetRight() + S(60), rc.Y + S(10)), PointF(drawer.X - S(60), rc.Y + S(10)), PointF(drawer.X, drawer.Y + S(20)));
		g.DrawBezier(&pen, PointF(drawer.X, drawer.GetBottom() - S(20)), PointF(drawer.X - S(60), rc.GetBottom() - S(6)), PointF(work.GetRight() + S(60), rc.GetBottom() - S(6)), PointF(work.GetRight(), work.GetBottom() - S(20)));
	}
	PointF pos;
	if (p < 0.40f)
		pos = PointF(Lerp(a.X, b.X, out), Lerp(a.Y, b.Y, out) - std::sin(out * PI) * (rc.Height * 0.35f));
	else if (p < 0.62f)
		pos = b;
	else
		pos = PointF(Lerp(b.X, a.X, back), Lerp(b.Y, a.Y, back) + std::sin(back * PI) * (rc.Height * 0.30f));
	DrawDocument(g, RectF(pos.X - S(18), pos.Y - S(22), S(36), S(44)), Color(colAmber), 3, 1, Alpha(Color(colAmber), 70));
}

void CLearnGitDlg::SceneGraph(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	const CString key = topics[m_topic].key;
	const Palette pal = GetPalette();
	const Color mainColor(colBlue);
	const Color featColor(colAmber);
	const float lineW = S(4);
	float xs[8];
	for (int i = 0; i < 8; ++i)
		xs[i] = rc.X + rc.Width * (0.08f + 0.118f * i);
	const float step = xs[1] - xs[0];
	const float yMain = rc.Y + rc.Height * 0.68f;
	const float yFeat = rc.Y + rc.Height * 0.36f;

	auto mainLine = [&](float x0, float x1)
	{
		Gdiplus::Pen pen(mainColor, lineW);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		g.DrawLine(&pen, x0, yMain, x1, yMain);
	};
	auto forkCurve = [&](float xFrom, float xTo, Color c, bool up, int alpha)
	{
		Gdiplus::Pen pen(Alpha(c, alpha), lineW);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		const float dx = (xTo - xFrom) * 0.55f;
		if (up)
			g.DrawBezier(&pen, PointF(xFrom, yMain), PointF(xFrom + dx, yMain), PointF(xTo - dx, yFeat), PointF(xTo, yFeat));
		else
			g.DrawBezier(&pen, PointF(xFrom, yFeat), PointF(xFrom + dx, yFeat), PointF(xTo - dx, yMain), PointF(xTo, yMain));
	};
	auto featLine = [&](float x0, float x1, int alpha)
	{
		Gdiplus::Pen pen(Alpha(featColor, alpha), lineW);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		g.DrawLine(&pen, x0, yFeat, x1, yFeat);
	};
	auto headPill = [&](const PointF& at, Color c)
	{
		DrawPill(g, PointF(at.X, at.Y - S(30)), L"HEAD", c, Color(0xFFFFFFFF));
		Gdiplus::Pen pen(c, S(2));
		g.DrawLine(&pen, at.X, at.Y - S(19), at.X, at.Y - S(13));
	};
	const Color pillTextMain = CTheme::Instance().IsDarkTheme() ? Mix(mainColor, Color(0xFFFFFFFF), 0.5f) : Mix(mainColor, Color(0xFF000000), 0.2f);
	const Color pillTextFeat = CTheme::Instance().IsDarkTheme() ? Mix(featColor, Color(0xFFFFFFFF), 0.5f) : Mix(featColor, Color(0xFF000000), 0.35f);
	auto laneLabel = [&](bool feature)
	{
		const float y = feature ? yFeat : yMain;
		DrawPill(g, PointF(rc.GetRight() - S(52), y), feature ? L"feature" : L"main", Alpha(feature ? featColor : mainColor, 45), feature ? pillTextFeat : pillTextMain);
	};

	if (key == L"log")
	{
		mainLine(xs[0], xs[6]);
		laneLabel(false);
		const float p = Phase(t, 7 * 0.75);
		const int idx = (std::min)(6, static_cast<int>(p * 7));
		const float local = p * 7 - idx;
		for (int i = 0; i < 7; ++i)
			DrawCommit(g, PointF(xs[i], yMain), mainColor, i == idx ? 1.25f : 1.0f, false);
		StrokeCircle(g, PointF(xs[idx], yMain), S(14) + S(6) * local, Alpha(mainColor, static_cast<int>(200 * (1.0f - local))), S(2));
		// note card above the current commit
		const float cw = S(150), ch = S(50);
		float cx = std::clamp(xs[idx] - cw / 2.0f, rc.X + S(8), rc.GetRight() - cw - S(8));
		const float bob = std::sin(static_cast<float>(t) * 3.0f) * S(2);
		RectF card(cx, yMain - S(36) - ch + bob, cw, ch);
		FillRound(g, RectF(card.X, card.Y + S(3), card.Width, card.Height), S(10), Alpha(Color(0xFF000000), 30));
		FillRound(g, card, S(10), CTheme::Instance().IsDarkTheme() ? Color(0xFF3A3A3A) : Color(0xFFFFFFFF));
		StrokeRound(g, card, S(10), pal.border, S(1));
		const Color avatar(groupColors[idx % GROUP_COUNT]);
		FillCircle(g, PointF(card.X + S(20), card.Y + ch / 2.0f), S(10), avatar);
		DrawGlyph(g, 0xE77B, RectF(card.X + S(10), card.Y + ch / 2.0f - S(10), S(20), S(20)), Color(0xFFFFFFFF), S(11));
		FillRound(g, RectF(card.X + S(38), card.Y + S(14), cw * 0.55f, S(7)), S(3.5f), Mix(pal.text, pal.card, 0.35f));
		FillRound(g, RectF(card.X + S(38), card.Y + S(28), cw * 0.38f, S(6)), S(3), Mix(pal.muted, pal.card, 0.45f));
	}
	else if (key == L"tag")
	{
		mainLine(xs[0], xs[5]);
		laneLabel(false);
		for (int i = 0; i < 6; ++i)
			DrawCommit(g, PointF(xs[i], yMain), mainColor, 1.0f, false);
		const float p = Phase(t, 3.6);
		const float drop = EaseOutBounce(Seg(p, 0.08f, 0.55f));
		const float targetY = yMain - S(44);
		const float y = Lerp(rc.Y - S(20), targetY, drop);
		const Color tagColor = TopicColor(m_topic);
		if (drop >= 0.98f)
		{
			Gdiplus::Pen pen(tagColor, S(2));
			g.DrawLine(&pen, xs[3], y + S(11), xs[3], yMain - S(12));
			StrokeCircle(g, PointF(xs[3], yMain), S(14), Alpha(tagColor, 200), S(2.5f));
		}
		DrawPill(g, PointF(xs[3], y), L"v1.0", tagColor, Color(0xFFFFFFFF));
		DrawGlyph(g, 0xE8EC, RectF(xs[3] - S(44), y - S(9), S(18), S(18)), tagColor, S(13));
	}
	else if (key == L"branch")
	{
		const float p = Phase(t, 4.0);
		const float grow = Ease(Seg(p, 0.1f, 0.75f));
		mainLine(xs[0], xs[4]);
		laneLabel(false);
		const float endX = Lerp(xs[2], xs[5], grow);
		if (grow > 0.0f)
		{
			const auto state = g.Save();
			g.SetClip(RectF(rc.X, rc.Y, endX - rc.X + lineW, rc.Height), Gdiplus::CombineModeIntersect);
			forkCurve(xs[2], xs[3], featColor, true, 255);
			featLine(xs[3], xs[5], 255);
			g.Restore(state);
		}
		for (int i = 0; i < 5; ++i)
			DrawCommit(g, PointF(xs[i], yMain), mainColor, 1.0f, false);
		for (int i = 3; i <= 5; ++i)
		{
			const float s = EaseOutBack(Seg(endX, xs[i] - step * 0.3f, xs[i]));
			DrawCommit(g, PointF(xs[i], yFeat), featColor, s, false);
		}
		if (grow >= 1.0f)
			laneLabel(true);
	}
	else if (key == L"switch")
	{
		mainLine(xs[0], xs[4]);
		forkCurve(xs[2], xs[3], featColor, true, 255);
		featLine(xs[3], xs[5], 255);
		for (int i = 0; i < 5; ++i)
			DrawCommit(g, PointF(xs[i], yMain), mainColor, 1.0f, false);
		for (int i = 3; i <= 5; ++i)
			DrawCommit(g, PointF(xs[i], yFeat), featColor, 1.0f, false);
		laneLabel(false);
		laneLabel(true);
		const float p = Phase(t, 4.4);
		const float s = Ease(Seg(p, 0.30f, 0.48f)) - Ease(Seg(p, 0.80f, 0.98f));
		const PointF head(Lerp(xs[4], xs[5], s), Lerp(yMain, yFeat, s));
		const Color headColor = Mix(mainColor, featColor, s);
		StrokeCircle(g, head, S(15), headColor, S(2.5f));
		headPill(head, headColor);
		// the working folder shows the branch you are on
		RectF folder(rc.X + S(18), rc.GetBottom() - S(54), S(40), S(40));
		FillRound(g, folder, S(10), Alpha(headColor, 50));
		DrawGlyph(g, 0xE8B7, folder, headColor, S(20));
		DrawStr(g, LoadStr(IDS_LEARNGIT_AREA_WORK), m_fontSmall.get(), RectF(folder.GetRight() + S(8), folder.Y, S(160), folder.Height), pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, false);
	}
	else if (key == L"merge")
	{
		const float p = Phase(t, 4.4);
		mainLine(xs[0], xs[5]);
		forkCurve(xs[1], xs[2], featColor, true, 255);
		featLine(xs[2], xs[4], 255);
		const float join = Ease(Seg(p, 0.25f, 0.6f));
		if (join > 0.0f)
		{
			const auto state = g.Save();
			g.SetClip(RectF(rc.X, rc.Y, xs[4] + (xs[5] - xs[4]) * join - rc.X + lineW, rc.Height), Gdiplus::CombineModeIntersect);
			forkCurve(xs[4], xs[5], featColor, false, 255);
			g.Restore(state);
		}
		for (int i = 0; i < 4; ++i)
			DrawCommit(g, PointF(xs[i], yMain), mainColor, 1.0f, false);
		for (int i = 2; i <= 4; ++i)
			DrawCommit(g, PointF(xs[i], yFeat), featColor, 1.0f, false);
		const float pop = EaseOutBack(Seg(p, 0.6f, 0.75f));
		if (pop > 0.0f)
		{
			const PointF m(xs[5], yMain);
			DrawCommit(g, m, mainColor, 1.25f * pop, false);
			StrokeCircle(g, m, S(11) * pop, featColor, S(3));
			const float ring = Seg(p, 0.75f, 1.0f);
			StrokeCircle(g, m, S(16) + S(12) * ring, Alpha(TopicColor(m_topic), static_cast<int>(200 * (1.0f - ring))), S(2));
		}
		laneLabel(false);
		laneLabel(true);
	}
	else if (key == L"rebase")
	{
		const float p = Phase(t, 4.6);
		const float e = Ease(Seg(p, 0.25f, 0.7f));
		mainLine(xs[0], xs[4]);
		if (e > 0.0f && e < 1.0f)
		{
			// ghost of the old place
			forkCurve(xs[1], xs[2], featColor, true, 70);
			featLine(xs[2], xs[3], 70);
			DrawCommit(g, PointF(xs[2], yFeat), featColor, 1.0f, true);
			DrawCommit(g, PointF(xs[3], yFeat), featColor, 1.0f, true);
		}
		const float baseX = Lerp(xs[1], xs[4], e);
		forkCurve(baseX, baseX + step, featColor, true, 255);
		featLine(baseX + step, baseX + 2.0f * step, 255);
		for (int i = 0; i < 5; ++i)
			DrawCommit(g, PointF(xs[i], yMain), mainColor, 1.0f, false);
		const float lift = std::sin(e * PI) * S(10);
		DrawCommit(g, PointF(baseX + step, yFeat - lift), featColor, 1.0f, false);
		DrawCommit(g, PointF(baseX + 2.0f * step, yFeat - lift), featColor, 1.0f, false);
		laneLabel(false);
		if (e >= 1.0f || e <= 0.0f)
			laneLabel(true);
	}
	else // reset
	{
		const float p = Phase(t, 4.2);
		const float s = Ease(Seg(p, 0.25f, 0.55f));
		mainLine(xs[0], xs[3]);
		{
			Gdiplus::Pen pen(Alpha(mainColor, static_cast<int>(255 * (1.0f - 0.7f * s))), lineW);
			if (s > 0.0f)
				pen.SetDashStyle(Gdiplus::DashStyleDash);
			g.DrawLine(&pen, xs[3], yMain, xs[5], yMain);
		}
		for (int i = 0; i < 6; ++i)
			DrawCommit(g, PointF(xs[i], yMain), mainColor, 1.0f, i > 3 && s > 0.5f);
		const PointF head(Lerp(xs[5], xs[3], s), yMain);
		const Color headColor = TopicColor(m_topic);
		StrokeCircle(g, head, S(15), headColor, S(2.5f));
		headPill(head, headColor);
		// time machine arrow
		if (s > 0.0f && s < 1.0f)
		{
			Gdiplus::Pen arrow(Alpha(headColor, 180), S(2.5f));
			Gdiplus::AdjustableArrowCap cap(4.0f, 4.0f, TRUE);
			arrow.SetCustomEndCap(&cap);
			g.DrawBezier(&arrow, PointF(xs[5], yMain + S(24)), PointF(xs[5], yMain + S(54)), PointF(xs[3], yMain + S(54)), PointF(xs[3], yMain + S(24)));
		}
		laneLabel(false);
	}
}

void CLearnGitDlg::SceneDiff(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	const float dw = (std::min)(rc.Width * 0.30f, S(230));
	const float dh = rc.Height - S(44);
	const float gap = S(70);
	const float cx = rc.X + rc.Width / 2.0f;
	RectF left(cx - gap / 2.0f - dw, rc.Y + S(20), dw, dh);
	RectF right(cx + gap / 2.0f, rc.Y + S(20), dw, dh);
	const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(t) * 3.0f);
	const int lines = 6;
	const Color red(colRed), green(colGreen);
	DrawDocument(g, left, Color(colGray), lines, 2, Alpha(red, 60 + static_cast<int>(70 * pulse)));
	DrawDocument(g, right, Color(colGray), lines, 2, Alpha(green, 60 + static_cast<int>(70 * pulse)));
	{
		RectF extra = DocLine(right, 3, lines, m_scale);
		FillRound(g, RectF(extra.X - S(4), extra.Y + S(1), extra.Width + S(8), extra.Height - S(2)), S(4), Alpha(green, 60 + static_cast<int>(70 * pulse)));
		FillRound(g, RectF(extra.X + S(4), extra.Y + extra.Height / 2.0f - S(3), extra.Width * 0.5f, S(6)), S(3), Alpha(green, 200));
	}
	auto sign = [&](const RectF& doc, int line, wchar_t glyph, Color c)
	{
		RectF l = DocLine(doc, line, lines, m_scale);
		RectF badge(doc.GetRight() - S(10), l.Y + l.Height / 2.0f - S(11), S(22), S(22));
		FillCircle(g, PointF(badge.X + S(11), badge.Y + S(11)), S(11), c);
		DrawGlyph(g, glyph, badge, Color(0xFFFFFFFF), S(11));
	};
	sign(left, 2, 0xE738, red);
	sign(right, 2, 0xE710, green);
	sign(right, 3, 0xE710, green);
	DrawGlyph(g, 0xE72A, RectF(cx - S(20), rc.Y + rc.Height / 2.0f - S(20), S(40), S(40)), GetPalette().muted, S(22));
}

void CLearnGitDlg::SceneStatus(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	const Palette pal = GetPalette();
	const float lw = (std::min)(rc.Width * 0.62f, S(460));
	const float rowH = (std::min)(S(48), (rc.Height - S(40)) / 3.0f);
	RectF list(rc.X + (rc.Width - lw) / 2.0f, rc.Y + (rc.Height - rowH * 3.0f) / 2.0f, lw, rowH * 3.0f);
	FillRound(g, list, S(12), CTheme::Instance().IsDarkTheme() ? Color(0xFF333333) : Color(0xFFFFFFFF));
	StrokeRound(g, list, S(12), pal.border, S(1));

	const UINT stateIds[3] = { IDS_LEARNGIT_ST_CHANGED, IDS_LEARNGIT_ST_NEW, IDS_LEARNGIT_ST_SAME };
	const Color stateColors[3] = { Color(colAmber), Color(colGreen), Color(colGray) };
	const float p = Phase(t, 4.0);
	const float scan = p < 0.5f ? Ease(p * 2.0f) : 1.0f - Ease((p - 0.5f) * 2.0f);
	const float scanY = list.Y + rowH * 0.5f + scan * rowH * 2.0f;
	for (int i = 0; i < 3; ++i)
	{
		RectF row(list.X, list.Y + rowH * i, list.Width, rowH);
		const float nearness = 1.0f - Clamp01(std::fabs(scanY - (row.Y + rowH / 2.0f)) / rowH);
		if (nearness > 0.0f)
			FillRound(g, RectF(row.X + S(4), row.Y + S(4), row.Width - S(8), row.Height - S(8)), S(8), Alpha(stateColors[i], static_cast<int>(45 * nearness)));
		if (i > 0)
		{
			Gdiplus::Pen sep(pal.border, S(1));
			g.DrawLine(&sep, row.X + S(12), row.Y, row.GetRight() - S(12), row.Y);
		}
		DrawGlyph(g, 0xE8A5, RectF(row.X + S(14), row.Y, S(24), row.Height), pal.muted, S(16));
		FillRound(g, RectF(row.X + S(48), row.Y + row.Height / 2.0f - S(4), row.Width * (0.30f + 0.08f * i), S(8)), S(4), Mix(pal.text, pal.card, 0.6f));
		const CString text = LoadStr(stateIds[i]);
		const float scale = 1.0f + 0.12f * nearness;
		const float pw = (MeasureWidth(g, text, m_fontSmall.get()) + S(20)) * scale;
		const float ph = S(22) * scale;
		RectF pill(row.GetRight() - S(16) - pw, row.Y + (row.Height - ph) / 2.0f, pw, ph);
		FillRound(g, pill, ph / 2.0f, Alpha(stateColors[i], 50 + static_cast<int>(80 * nearness)));
		DrawStr(g, text, m_fontSmall.get(), pill, CTheme::Instance().IsDarkTheme() ? Mix(stateColors[i], Color(0xFFFFFFFF), 0.45f) : Mix(stateColors[i], Color(0xFF000000), 0.35f), Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter, false);
	}
	// magnifier
	const float mx = list.GetRight() + S(28);
	FillCircle(g, PointF(mx, scanY), S(22), TopicColor(m_topic));
	DrawGlyph(g, 0xE721, RectF(mx - S(22), scanY - S(22), S(44), S(44)), Color(0xFFFFFFFF), S(20));
}

void CLearnGitDlg::SceneConflict(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	const float p = Phase(t, 4.8);
	const float dw = (std::min)(rc.Width * 0.24f, S(170));
	const float dh = rc.Height - S(50);
	const float cx = rc.X + rc.Width / 2.0f;
	const float y = rc.Y + S(22);
	const Color blue(colBlue), orange(0xFFF97316), red(colRed), green(colGreen);
	const float approach = Ease(Seg(p, 0.0f, 0.3f));
	const float fade = Seg(p, 0.6f, 0.72f);
	if (fade < 1.0f)
	{
		const float farDist = rc.Width * 0.30f;
		const float shake = (p > 0.3f && p < 0.6f) ? std::sin(static_cast<float>(t) * 45.0f) * S(3) : 0.0f;
		RectF left(cx - dw - Lerp(farDist, S(2), approach) + shake, y, dw, dh);
		RectF right(cx + Lerp(farDist, S(2), approach) - shake, y, dw, dh);
		DrawDocument(g, left, blue, 5, 2, Alpha(blue, 90));
		DrawDocument(g, right, orange, 5, 2, Alpha(orange, 90));
		if (fade > 0.0f)
		{
			// fade the two documents out by painting the background over them
			RectF cover(left.X - S(8), left.Y - S(8), right.GetRight() - left.X + S(16), dh + S(20));
			Gdiplus::SolidBrush coverBrush(Alpha(GetPalette().card, static_cast<int>(255 * fade)));
			g.FillRectangle(&coverBrush, cover);
		}
		const float bang = EaseOutBack(Seg(p, 0.3f, 0.42f)) * (1.0f - Seg(p, 0.56f, 0.62f));
		if (bang > 0.0f)
		{
			const PointF c(cx, y + dh * 0.45f);
			FillCircle(g, c, S(30) * bang + S(10) * bang * (0.5f + 0.5f * std::sin(static_cast<float>(t) * 12.0f)), Alpha(red, 60));
			FillCircle(g, c, S(26) * bang, red);
			DrawGlyph(g, 0xE7BA, RectF(c.X - S(26), c.Y - S(26), S(52), S(52)), Color(0xFFFFFFFF), S(24) * bang);
		}
	}
	const float merged = Ease(Seg(p, 0.66f, 0.82f));
	if (merged > 0.0f)
	{
		RectF doc(cx - dw / 2.0f, y + (1.0f - merged) * S(20), dw, dh);
		DrawDocument(g, doc, green, 5, -1, green);
		for (int i = 0; i < 5; ++i)
		{
			RectF l = DocLine(doc, i, 5, m_scale);
			FillRound(g, RectF(l.X - S(4), l.Y + l.Height / 2.0f - S(5), S(4), S(10)), S(2), (i % 2) ? orange : blue);
		}
		const float check = EaseOutBack(Seg(p, 0.8f, 0.92f));
		if (check > 0.0f)
		{
			const PointF c(doc.GetRight() - S(4), doc.Y + S(6));
			FillCircle(g, c, S(16) * check, green);
			DrawGlyph(g, 0xE73E, RectF(c.X - S(16), c.Y - S(16), S(32), S(32)), Color(0xFFFFFFFF), S(16) * check);
		}
	}
}

void CLearnGitDlg::SceneBlame(Gdiplus::Graphics& g, const RectF& rc, double t)
{
	const Palette pal = GetPalette();
	const float dw = (std::min)(rc.Width * 0.56f, S(440));
	RectF doc(rc.X + (rc.Width - dw) / 2.0f + S(30), rc.Y + S(16), dw, rc.Height - S(32));
	const int lines = 6;
	DrawDocument(g, doc, Color(colGray), lines, -1, Color(colGray));
	const Color authors[3] = { Color(colBlue), Color(colPink), Color(colGreen) };
	const int lineAuthor[lines] = { 0, 0, 1, 2, 1, 0 };
	const float p = Phase(t, 4.6);
	for (int i = 0; i < lines; ++i)
	{
		const float s = EaseOutBack(Seg(p, 0.05f + i * 0.09f, 0.15f + i * 0.09f));
		if (s <= 0.0f)
			continue;
		RectF l = DocLine(doc, i, lines, m_scale);
		const Color c = authors[lineAuthor[i]];
		FillRound(g, RectF(doc.X + S(3), l.Y + S(3), S(4), l.Height - S(6)), S(2), c);
		const float r = (std::min)(S(12), l.Height * 0.42f) * s;
		const PointF center(doc.X - S(26), l.Y + l.Height / 2.0f);
		FillCircle(g, center, r, c);
		DrawGlyph(g, 0xE77B, RectF(center.X - r, center.Y - r, r * 2.0f, r * 2.0f), Color(0xFFFFFFFF), r);
		(void)pal;
	}
}
