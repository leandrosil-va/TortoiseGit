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
#pragma once
#include "StandAloneDlg.h"
#include <memory>
#include <vector>

/**
 * \ingroup TortoiseProc
 * "Learn Git": an illustrated, animated beginner guide that explains what each
 * Git function does in very simple words, and lets the user try it right away.
 * Everything is custom drawn with GDI+; it does not touch any Git data.
 */
class CLearnGitDlg : public CResizableStandAloneDialog
{
	DECLARE_DYNAMIC(CLearnGitDlg)

public:
	CLearnGitDlg(CWnd* pParent = nullptr);
	~CLearnGitDlg() override;

	enum { IDD = IDD_LEARNGIT };

	/// path the guide was opened for (may be empty); used for "Try it now"
	CString m_sPath;
	/// key of the topic to show first, e.g. "commit" (may be empty)
	CString m_sTopic;

	/// maps a TortoiseGitProc dialog template id to a topic key (empty if unknown)
	static CString TopicForDialog(UINT nIDTemplate);

protected:
	BOOL OnInitDialog() override;
	BOOL PreTranslateMessage(MSG* pMsg) override;
	void SetTheme(bool bDark) override;

	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg void OnMouseLeave();
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
	afx_msg void OnDestroy();

	DECLARE_MESSAGE_MAP()

private:
	enum class Hot { None, Item, Prev, Next, Try };

	struct Palette
	{
		Gdiplus::Color bg, sidebar, card, text, muted, border, hover, selected;
	};

	void SelectTopic(int index);
	void Layout();
	void InvalidateStatic();
	void UpdateFonts();
	bool CanTry(int index, UINT* hintId) const;
	void TryIt();
	Palette GetPalette() const;
	float S(float v) const { return v * m_scale; }

	void RenderStatic(Gdiplus::Graphics& g);
	void DrawSidebar(Gdiplus::Graphics& g, const Palette& pal);
	void DrawHero(Gdiplus::Graphics& g, const Palette& pal);
	void DrawCards(Gdiplus::Graphics& g, const Palette& pal);
	void DrawFooter(Gdiplus::Graphics& g, const Palette& pal);
	void DrawTopicIcon(Gdiplus::Graphics& g, int index, const Gdiplus::RectF& rc, bool large);
	void DrawButton(Gdiplus::Graphics& g, const CRect& rc, const CString& text, bool primary, bool enabled, bool hot, const Palette& pal);

	void DrawScene(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);
	void SceneAreas(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);
	void SceneStash(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);
	void SceneGraph(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);
	void SceneDiff(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);
	void SceneStatus(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);
	void SceneConflict(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);
	void SceneBlame(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, double t);

	// low level drawing helpers
	void DrawZone(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, wchar_t glyph, const CString& label, Gdiplus::Color color, bool active, float pulse);
	void DrawDocument(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, Gdiplus::Color accent, int lines, int highlightLine, Gdiplus::Color highlight);
	void DrawGlyph(Gdiplus::Graphics& g, wchar_t glyph, const Gdiplus::RectF& rc, Gdiplus::Color color, float emSize);
	void DrawPill(Gdiplus::Graphics& g, const Gdiplus::PointF& center, const CString& text, Gdiplus::Color fill, Gdiplus::Color textColor);
	void DrawCommit(Gdiplus::Graphics& g, const Gdiplus::PointF& pt, Gdiplus::Color color, float scale, bool ghost);

	int m_topic = 0;
	Hot m_hot = Hot::None;
	int m_hotItem = -1;
	int m_sidebarScroll = 0;
	int m_sidebarContentHeight = 0;
	bool m_bTracking = false;
	bool m_bReduceMotion = false;
	ULONGLONG m_animStart = 0;
	float m_scale = 1.0f;

	CRect m_rcSidebar;
	CRect m_rcSidebarList;
	CRect m_rcHero;
	CRect m_rcScene;
	CRect m_rcCards;
	CRect m_rcFooter;
	CRect m_rcPrev;
	CRect m_rcNext;
	CRect m_rcTry;
	std::vector<CRect> m_itemRects;
	std::vector<CRect> m_groupRects;

	CBitmap m_cache;
	CSize m_cacheSize;
	bool m_bCacheValid = false;

	CString m_sIconFont;
	std::unique_ptr<Gdiplus::FontFamily> m_family;
	std::unique_ptr<Gdiplus::FontFamily> m_familyIcons;
	std::unique_ptr<Gdiplus::Font> m_fontAppTitle;
	std::unique_ptr<Gdiplus::Font> m_fontTitle;
	std::unique_ptr<Gdiplus::Font> m_fontTagline;
	std::unique_ptr<Gdiplus::Font> m_fontGroup;
	std::unique_ptr<Gdiplus::Font> m_fontItem;
	std::unique_ptr<Gdiplus::Font> m_fontItemBold;
	std::unique_ptr<Gdiplus::Font> m_fontCardHead;
	std::unique_ptr<Gdiplus::Font> m_fontBody;
	std::unique_ptr<Gdiplus::Font> m_fontKid;
	std::unique_ptr<Gdiplus::Font> m_fontSmall;
	std::unique_ptr<Gdiplus::Font> m_fontButton;
	std::unique_ptr<Gdiplus::Font> m_fontMono;
};
