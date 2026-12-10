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
#include <map>
#include <set>

namespace Workspace
{
	/// a ref (branch, tag, ...) pointing to a commit
	struct Ref
	{
		enum Kind { Here, Current, Head, Local, Remote, Tag };
		CString name;
		Kind kind = Local;
		bool synced = false;	///< a remote branch with the same name points here too
	};

	/// a line of the graph between a row and the row below it
	struct Edge
	{
		short from = 0;		///< lane at this row
		short to = 0;		///< lane at the next row
		BYTE color = 0;
		bool dashed = false;
		bool tail = false;	///< continues below the last loaded row
		int seg = 0;		///< which line of the graph this piece belongs to
	};

	struct Commit
	{
		CString hash;
		std::vector<CString> parents;
		CString author;
		CString email;
		CString subject;
		__time64_t time = 0;
		std::vector<Ref> refs;
		bool wip = false;	///< pseudo entry for the uncommitted changes
		bool head = false;
		int col = 0;
		int color = 0;
		int seg = 0;		///< line of the graph the commit sits on
		int parentRow = -1;	///< row of the first parent, -1 if not loaded
		std::vector<Edge> edges;
	};

	struct FileChange
	{
		CString path;
		CString oldPath;
		wchar_t status = L'M';	///< M, A, D, R, C, T, U or ? (untracked)
		int added = -1;
		int deleted = -1;
	};

	struct LoadResult
	{
		int generation = 0;
		CString repo;
		bool isRepo = false;
		bool hasHead = false;
		CString error;
		CString branch;
		bool detached = false;
		std::vector<Commit> commits;
		std::vector<FileChange> wip;
		int totalCommits = -1;
		int branchCount = 0;
		int ahead = -1;
		int behind = -1;
		int people = 0;
		int maxLanes = 1;
		int segCount = 0;
		__time64_t statsTime = 0;	///< "now" used for the activity weeks
		int activity[12] = {};
		bool truncated = false;
	};

	struct DetailResult
	{
		int generation = 0;
		CString hash;
		CString body;
		std::vector<FileChange> files;
		bool failed = false;
	};

	/// one line of the "what changed" preview of the Save page
	struct DiffLine
	{
		enum Kind : BYTE { Context, Added, Removed, Hunk, Note };
		Kind kind = Context;
		int oldNo = 0;
		int newNo = 0;
		CString text;
	};

	struct DiffResult
	{
		int generation = 0;
		CString path;
		std::vector<DiffLine> lines;
		int added = 0;
		int deleted = 0;
		bool binary = false;
		bool folder = false;
		bool truncated = false;
	};

	struct SaveResult
	{
		bool ok = false;
		bool push = false;
		int files = 0;
		CString hash;
		CString output;
	};

	/// a file on the Save page, with its checkbox
	struct SaveFile
	{
		FileChange change;
		bool checked = true;
	};

	struct SyncCommit
	{
		CString hash;
		CString author;
		CString email;
		CString subject;
		__time64_t time = 0;
	};

	/// what the Send / Receive page shows: which commits go where
	struct SyncInfo
	{
		int generation = 0;
		bool push = false;
		bool reached = true;	///< false: the server could not be reached (fetch failed)
		CString output;			///< what git said when something failed
		CString branch;
		CString remote;
		CString target;			///< the server branch we compare with, e.g. origin/main
		bool hasUpstream = false;
		bool detached = false;
		bool noRemote = false;
		std::vector<SyncCommit> commits;
		int total = 0;
		int ahead = 0;
		int behind = 0;
	};

	struct SyncResult
	{
		int generation = 0;
		bool ok = false;
		CString output;
	};
}

/**
 * \ingroup TortoiseProc
 * The "Workspace": a modern home window. Pick a repository on the left, see its
 * history as a friendly graph, the details of every commit, and big action
 * buttons where each one has a "?" that explains what it does.
 * Git data is only read here (by running git); actions start the usual dialogs.
 */
class CWorkspaceDlg : public CResizableStandAloneDialog
{
	DECLARE_DYNAMIC(CWorkspaceDlg)

public:
	CWorkspaceDlg(CWnd* pParent = nullptr);
	~CWorkspaceDlg() override;

	enum { IDD = IDD_WORKSPACE };

	/// repository or folder to open first (may be empty)
	CString m_sPath;

protected:
	BOOL OnInitDialog() override;
	BOOL PreTranslateMessage(MSG* pMsg) override;
	void SetTheme(bool bDark) override;
	void OnCancel() override;
	void OnOK() override {}

	afx_msg void OnPaint();
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	afx_msg void OnSize(UINT nType, int cx, int cy);
	afx_msg void OnTimer(UINT_PTR nIDEvent);
	afx_msg void OnMouseMove(UINT nFlags, CPoint point);
	afx_msg void OnMouseLeave();
	afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
	afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
	afx_msg void OnContextMenu(CWnd* pWnd, CPoint point);
	afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
	afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
	afx_msg void OnActivate(UINT nState, CWnd* pWndOther, BOOL bMinimized);
	afx_msg void OnDestroy();
	afx_msg LRESULT OnLoaded(WPARAM wParam, LPARAM lParam);
	afx_msg LRESULT OnDetails(WPARAM wParam, LPARAM lParam);
	afx_msg LRESULT OnDiffLoaded(WPARAM wParam, LPARAM lParam);
	afx_msg LRESULT OnSaved(WPARAM wParam, LPARAM lParam);
	afx_msg LRESULT OnSyncInfo(WPARAM wParam, LPARAM lParam);
	afx_msg LRESULT OnSyncDone(WPARAM wParam, LPARAM lParam);
	afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
	afx_msg void OnEditChange();
	afx_msg void OnEditFocus();

	DECLARE_MESSAGE_MAP()

private:
	enum class HitKind
	{
		None, Repo, OpenFolder, Learn, ClassicLog, Settings, Refresh,
		Action, Help, Row, File, PopWatch, PopDo, PopClose, Popover,
		CreateRepo, Clone, ScrollThumb, ScrollTrack, CopyHash,
		ActivityBar, FileDiff, FileUndo, FileMore, CommitAction,
		// Save page
		SvBack, SvAdvanced, SvFile, SvCheck, SvCheckAll, SvSave, SvSavePush, SvOpenDiff, SvUndo, SvCounter,
		// Send / Receive page
		SyBack, SyAdvanced, SyGo, SyRetry, SySwitch, SySettings, SyRow
	};
	enum class SyncPhase { Checking, Ready, Running, Failed };
	/// buttons of the details panel (HitKind::CommitAction)
	enum CommitButton { CB_VIEW, CB_REVERT, CB_RESET, CB_MORE, CB_UNDOALL };
	struct Hit
	{
		CRect rc;
		HitKind kind = HitKind::None;
		int index = -1;
	};
	struct Palette
	{
		Gdiplus::Color bg, sidebar, card, text, muted, border, hover, accent, accentSoft, shadow;
		bool dark = false;
	};
	enum class State { Welcome, Loading, Ready, NotRepo, Error };

	// data
	void LoadRecent();
	void SaveRecent() const;
	void AddRecent(const CString& repo);
	void OpenRepo(const CString& path);
	void BrowseForRepo();
	void Reload(bool keepView);
	void RequestDetails();
	void SelectRow(int row, bool ensureVisible);
	void UpdateTitle();
	const Workspace::Commit* SelectedCommit() const;
	const std::vector<Workspace::FileChange>* SelectedFiles() const;

	// actions
	void RunProc(const CString& command, const CString& path, const CString& extra = CString(), bool refreshAfter = true);
	void DoAction(int action);
	void OpenFileDiff(int file);
	void ShowCommitChanges();
	void ShowHelp(int action);
	void CopySelectedHash();
	void ShowCommitMenu(CPoint screen);
	void ShowFileMenu(int file, CPoint screen);
	void RevertCommit();
	void ResetToCommit();
	void UndoFile(int file);
	void RestoreFile(int file, bool before);
	void SaveFileVersion(int file);
	void JumpToWeek(int week);
	void ShowToast(const CString& text, bool error = false);
	CString FullPath(const Workspace::FileChange& f) const;
	int HotFile() const;
	void UpdateHighlight(bool animate);
	int HighlightAlpha(int seg, float t) const;

	// Save page: a friendly replacement of the commit window inside the Workspace
	void OpenSavePage();
	void CloseSavePage();
	void SyncSaveFiles();
	void SelectSaveFile(int index, bool ensureVisible);
	void ToggleSaveFile(int index);
	void ToggleAllSaveFiles();
	void RequestDiff();
	void SaveChanges(bool push);
	void SaveFileAction(int index, bool undo);
	void ShowSaveFileMenu(int index, CPoint screen);
	int CheckedSaveFiles() const;
	bool SaveHasConflicts() const;
	CString SaveSubject() const;
	void LayoutSavePage();
	void UpdateSaveEdits();
	void UpdateEditFont();
	void DrawSavePage(Gdiplus::Graphics& g, const Palette& pal);
	void DrawSaveList(Gdiplus::Graphics& g, const Palette& pal);
	void DrawSaveDiff(Gdiplus::Graphics& g, const Palette& pal);
	void DrawSaveMessage(Gdiplus::Graphics& g, const Palette& pal);
	void DrawStepTitle(Gdiplus::Graphics& g, const Palette& pal, float x, float y, int step, const CString& text, const Gdiplus::Color& color);
	void DrawCheckbox(Gdiplus::Graphics& g, const Palette& pal, const Gdiplus::RectF& rc, bool checked, bool hot, bool disabled);
	void DrawStatusBadge(Gdiplus::Graphics& g, const Gdiplus::RectF& rc, wchar_t status);

	// Send (push) / Receive (pull, fetch) page
	void OpenSyncPage(bool push);
	void CloseSyncPage();
	void CheckSync();
	void RunSyncAction();
	void SyncPrimaryAction();
	UINT SyncErrorText() const;
	void LayoutSyncPage();
	void DrawPageTop(Gdiplus::Graphics& g, const Palette& pal, const CString& title, const CString& sub, HitKind back, HitKind advanced, const CString& advancedTip);
	void DrawSyncPage(Gdiplus::Graphics& g, const Palette& pal);
	void DrawSyncHero(Gdiplus::Graphics& g, const Palette& pal);
	void DrawSyncList(Gdiplus::Graphics& g, const Palette& pal);
	void DrawPrimaryButton(Gdiplus::Graphics& g, const Palette& pal, const Gdiplus::RectF& rc, wchar_t glyph, const CString& text, const Gdiplus::Color& color, bool enabled, bool busy, HitKind kind);

	// drawing
	Palette GetPalette() const;
	Gdiplus::Color Deep(const Gdiplus::Color& c) const;
	Gdiplus::Color Soft(const Gdiplus::Color& c) const;
	void UpdateFonts();
	float RowHeight() const;
	float ThumbHeight() const;
	float S(float v) const { return v * m_scale; }
	int SI(float v) const { return static_cast<int>(v * m_scale + 0.5f); }
	void AddHit(const CRect& rc, HitKind kind, int index = -1);
	const Hit* HitTest(CPoint pt) const;
	bool IsHot(HitKind kind, int index = -1) const;
	void Render(Gdiplus::Graphics& g, const CRect& client);
	void DrawSidebar(Gdiplus::Graphics& g, const Palette& pal);
	void DrawHeader(Gdiplus::Graphics& g, const Palette& pal);
	void DrawActions(Gdiplus::Graphics& g, const Palette& pal);
	void DrawHistory(Gdiplus::Graphics& g, const Palette& pal);
	void DrawRow(Gdiplus::Graphics& g, const Palette& pal, int row, const Gdiplus::RectF& rc, float appear);
	void DrawGraph(Gdiplus::Graphics& g, const Palette& pal, int first, int last, float top);
	void DrawDetails(Gdiplus::Graphics& g, const Palette& pal);
	void DrawWelcome(Gdiplus::Graphics& g, const Palette& pal, const CRect& area);
	void DrawLoading(Gdiplus::Graphics& g, const Palette& pal);
	void DrawPopover(Gdiplus::Graphics& g, const Palette& pal, const CRect& client);
	void DrawOverlays(Gdiplus::Graphics& g, const Palette& pal, const CRect& client);
	float DrawSmallButton(Gdiplus::Graphics& g, const Palette& pal, float x, float y, wchar_t glyph, const CString& text, const Gdiplus::Color& color, bool hot, int index, HitKind kind = HitKind::CommitAction, const CRect* clip = nullptr);
	void SetTooltip(const Gdiplus::RectF& anchor, const CString& title, const CString& sub = CString());
	void DrawActionIcon(Gdiplus::Graphics& g, int action, const Gdiplus::RectF& rc, const Gdiplus::Color& color);
	void DrawGlyph(Gdiplus::Graphics& g, wchar_t glyph, const Gdiplus::RectF& rc, const Gdiplus::Color& color, float emSize);
	float DrawRefPill(Gdiplus::Graphics& g, const Palette& pal, const Workspace::Ref& ref, float x, float cy, float maxWidth);
	void DrawAvatar(Gdiplus::Graphics& g, const CString& name, const CString& key, const Gdiplus::PointF& center, float radius);
	float DrawChip(Gdiplus::Graphics& g, float x, float cy, wchar_t glyph, int custom, const CString& text, const Gdiplus::Color& color);
	void DrawButton(Gdiplus::Graphics& g, const Palette& pal, const CRect& rc, const CString& text, bool primary, bool hot, const Gdiplus::Color* fill = nullptr);

	// animation
	void StartAnimation();
	bool NeedsAnimation() const;
	int MaxScroll() const;
	void ClampScroll();

	// layout (computed in Layout(), DIP scaled)
	void Layout();
	CRect m_rcSidebar;
	CRect m_rcMain;
	CRect m_rcHeader;
	CRect m_rcActions;
	CRect m_rcHistory;
	CRect m_rcList;
	CRect m_rcDetails;
	CRect m_rcScrollbar;
	CRect m_rcPopover;
	std::vector<CRect> m_helpRects;
	float m_laneW = 18.0f;
	float m_graphLeft = 0.0f;
	float m_graphW = 0.0f;

	// state
	State m_state = State::Welcome;
	std::vector<CString> m_recent;
	CString m_sRepo;
	int m_generation = 0;
	int m_detailGeneration = 0;
	bool m_bReloading = false;
	bool m_bRefreshOnActivate = false;
	ULONGLONG m_lastLoad = 0;
	ULONGLONG m_loadedAt = 0;
	std::unique_ptr<Workspace::LoadResult> m_data;
	std::map<CString, std::unique_ptr<Workspace::DetailResult>> m_detailCache;
	std::set<CString> m_detailPending;
	CString m_sPendingSelection;
	CString m_sErrorText;

	int m_sel = -1;
	float m_scroll = 0.0f;
	float m_scrollTarget = 0.0f;
	float m_detailScroll = 0.0f;
	float m_detailContentHeight = 0.0f;
	bool m_bDraggingThumb = false;
	int m_dragStartY = 0;
	float m_dragStartScroll = 0.0f;

	int m_popAction = -1;
	ULONGLONG m_popStart = 0;
	ULONGLONG m_copiedAt = 0;
	int m_lastClickRow = -1;
	ULONGLONG m_lastClickTime = 0;

	// graph highlight: the line of the selected commit and its ancestors stays bright
	std::vector<char> m_hlNew;	///< empty = everything bright
	std::vector<char> m_hlOld;
	ULONGLONG m_hlAt = 0;

	// little message at the bottom ("Done!")
	CString m_toast;
	bool m_toastError = false;
	ULONGLONG m_toastAt = 0;

	// tooltip drawn on top of everything (set while painting)
	bool m_hasTip = false;
	Gdiplus::RectF m_tipAnchor;
	CString m_tipTitle;
	CString m_tipSub;

	// Save page
	bool m_bSaveOpen = false;
	ULONGLONG m_saveOpenedAt = 0;
	std::vector<Workspace::SaveFile> m_saveFiles;
	int m_saveSel = -1;
	float m_saveListScroll = 0.0f;
	float m_saveListContent = 0.0f;
	float m_diffScroll = 0.0f;
	float m_diffContent = 0.0f;
	int m_diffGeneration = 0;
	bool m_bDiffLoading = false;
	std::unique_ptr<Workspace::DiffResult> m_diff;
	bool m_bSaving = false;
	bool m_bMerging = false;
	CString m_sUserName;
	CString m_sUserEmail;
	CEdit m_editSubject;
	CEdit m_editBody;
	CFont m_editFont;
	CBrush m_editBrush;
	COLORREF m_editBrushColor = CLR_INVALID;
	CRect m_rcSaveTop;
	CRect m_rcSaveList;
	CRect m_rcSaveRows;
	CRect m_rcSaveDiff;
	CRect m_rcSaveLines;
	CRect m_rcSaveMsg;
	CRect m_rcSubjectFrame;
	CRect m_rcBodyFrame;

	// Send / Receive page
	bool m_bSyncOpen = false;
	bool m_bSyncPush = false;
	ULONGLONG m_syncOpenedAt = 0;
	ULONGLONG m_syncPhaseAt = 0;
	SyncPhase m_syncPhase = SyncPhase::Checking;
	int m_syncGeneration = 0;
	std::unique_ptr<Workspace::SyncInfo> m_sync;
	CString m_syncOutput;		///< what git said when the last step failed
	int m_syncDoneCount = 0;
	float m_syncScroll = 0.0f;
	float m_syncContent = 0.0f;
	CRect m_rcSyncHero;
	CRect m_rcSyncList;
	CRect m_rcSyncRows;

	std::vector<Hit> m_hits;
	Hit m_hot;
	bool m_bTracking = false;
	bool m_bReduceMotion = false;
	bool m_bTimer = false;
	float m_scale = 1.0f;

	CString m_sIconFont;
	std::unique_ptr<Gdiplus::FontFamily> m_family;
	std::unique_ptr<Gdiplus::FontFamily> m_familyIcons;
	std::unique_ptr<Gdiplus::Font> m_fontBrand;
	std::unique_ptr<Gdiplus::Font> m_fontRepoTitle;
	std::unique_ptr<Gdiplus::Font> m_fontSection;
	std::unique_ptr<Gdiplus::Font> m_fontItem;
	std::unique_ptr<Gdiplus::Font> m_fontItemBold;
	std::unique_ptr<Gdiplus::Font> m_fontSmall;
	std::unique_ptr<Gdiplus::Font> m_fontSmallBold;
	std::unique_ptr<Gdiplus::Font> m_fontPill;
	std::unique_ptr<Gdiplus::Font> m_fontStat;
	std::unique_ptr<Gdiplus::Font> m_fontButton;
	std::unique_ptr<Gdiplus::Font> m_fontBody;
	std::unique_ptr<Gdiplus::Font> m_fontDetailTitle;
	std::unique_ptr<Gdiplus::Font> m_fontWelcome;
	std::unique_ptr<Gdiplus::Font> m_fontMono;
};
