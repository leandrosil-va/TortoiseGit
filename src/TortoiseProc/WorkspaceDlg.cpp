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
#include "WorkspaceDlg.h"
#include "Git.h"
#include "GitAdminDir.h"
#include "Theme.h"
#include "DPIAware.h"
#include "CommonAppUtils.h"
#include "BrowseFolder.h"
#include "StringUtils.h"
#include "AppUtils.h"
#include "MessageBox.h"
#include "GitHash.h"
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <cmath>
#include <algorithm>

using Gdiplus::Color;
using Gdiplus::RectF;
using Gdiplus::PointF;
using Gdiplus::REAL;
using namespace Workspace;

namespace
{
constexpr UINT WM_WS_LOADED = WM_APP + 0x61;
constexpr UINT WM_WS_DETAILS = WM_APP + 0x62;
constexpr UINT WM_WS_DIFF = WM_APP + 0x63;
constexpr UINT WM_WS_SAVED = WM_APP + 0x64;
constexpr UINT WM_WS_SYNCINFO = WM_APP + 0x65;
constexpr UINT WM_WS_SYNCDONE = WM_APP + 0x66;
constexpr int MAX_SYNC_COMMITS = 200;
constexpr UINT IDC_WS_SUBJECT = 0x5101;
constexpr UINT IDC_WS_BODY = 0x5102;
constexpr int MAX_DIFF_LINES = 4000;
constexpr DWORD MAX_PREVIEW_BYTES = 512 * 1024;
constexpr int SUBJECT_LIMIT = 72;
constexpr UINT_PTR ANIM_TIMER = 1;
constexpr UINT_PTR DETAIL_TIMER = 2;
constexpr int MAX_COMMITS = 2000;
constexpr int MAX_RECENT = 12;
constexpr float PI = 3.14159265f;

constexpr Gdiplus::ARGB colBlue = 0xFF3B82F6;
constexpr Gdiplus::ARGB colGreen = 0xFF10B981;
constexpr Gdiplus::ARGB colAmber = 0xFFF59E0B;
constexpr Gdiplus::ARGB colRed = 0xFFEF4444;
constexpr Gdiplus::ARGB colViolet = 0xFF8B5CF6;
constexpr Gdiplus::ARGB colPink = 0xFFEC4899;
constexpr Gdiplus::ARGB colCyan = 0xFF06B6D4;
constexpr Gdiplus::ARGB colGray = 0xFF9CA3AF;
constexpr Gdiplus::ARGB laneColors[8] = { colBlue, colViolet, colGreen, colAmber, colPink, colCyan, 0xFFF97316, 0xFF84CC16 };

/// the big action buttons; topic = index into the Learn Git topics (strings IDS_LEARNGIT_REPO_TITLE + topic * 5)
struct ActionInfo
{
	int topic;
	LPCWSTR key;		///< Learn Git topic key
	LPCWSTR command;	///< TortoiseGitProc command
	wchar_t glyph;		///< icon, 0 = custom drawn
	int custom;			///< 1 = branch icon, 2 = merge icon
	Gdiplus::ARGB color;
};
constexpr ActionInfo actions[] = {
	{ 4,	L"commit",	L"commit",		0xE722, 0, colGreen },
	{ 11,	L"pull",	L"pull",		0xE896, 0, colViolet },
	{ 9,	L"push",	L"push",		0xE898, 0, colViolet },
	{ 10,	L"fetch",	L"fetch",		0xE753, 0, colViolet },
	{ 12,	L"branch",	L"branch",		0,		1, colAmber },
	{ 13,	L"switch",	L"switch",		0xE8AB, 0, colAmber },
	{ 14,	L"merge",	L"merge",		0,		2, colAmber },
	{ 17,	L"stash",	L"stashsave",	0xE7B8, 0, colPink },
};
constexpr int ACTION_COUNT = static_cast<int>(_countof(actions));
constexpr int ACTION_COMMIT = 0;
constexpr int ACTION_PULL = 1;
constexpr int ACTION_PUSH = 2;
constexpr int ACTION_FETCH = 3;
constexpr int ACTION_STASH = 7;

UINT TopicString(int topic, int part) { return IDS_LEARNGIT_REPO_TITLE + topic * 5 + part; }

CString LoadStr(UINT id)
{
	CString s;
	s.LoadString(id);
	return s;
}

CString FormatStr(UINT id, int n)
{
	CString s;
	s.Format(LoadStr(id), n);
	return s;
}

/// short button label, e.g. "Switch" instead of "Switch/Checkout"
CString ActionLabel(int action)
{
	CString label = LoadStr(TopicString(actions[action].topic, 0));
	if (const int slash = label.Find(L'/'); slash > 0)
		label = label.Left(slash);
	return label.Trim();
}

CString FormatNumber(int n)
{
	CString s;
	s.Format(L"%d", n);
	wchar_t sep[8] = {};
	if (!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_STHOUSAND, sep, _countof(sep)))
		wcscpy_s(sep, L",");
	CString out;
	const int len = s.GetLength();
	for (int i = 0; i < len; ++i)
	{
		out += s[i];
		const int rest = len - 1 - i;
		if (rest > 0 && rest % 3 == 0 && s[i] != L'-')
			out += sep;
	}
	return out;
}

CString RelativeTime(__time64_t t)
{
	const __time64_t diff = _time64(nullptr) - t;
	constexpr __time64_t day = 86400;
	if (diff < 60)
		return LoadStr(IDS_WS_NOW);
	if (diff < 3600)
		return FormatStr(IDS_WS_MINUTES, static_cast<int>(diff / 60));
	if (diff < day)
		return FormatStr(IDS_WS_HOURS, static_cast<int>(diff / 3600));
	if (diff < 2 * day)
		return LoadStr(IDS_WS_YESTERDAY);
	if (diff < 7 * day)
		return FormatStr(IDS_WS_DAYS, static_cast<int>(diff / day));
	if (diff < 14 * day)
		return LoadStr(IDS_WS_WEEK);
	if (diff < 30 * day)
		return FormatStr(IDS_WS_WEEKS, static_cast<int>(diff / (7 * day)));
	if (diff < 60 * day)
		return LoadStr(IDS_WS_MONTH);
	if (diff < 365 * day)
		return FormatStr(IDS_WS_MONTHS, static_cast<int>(diff / (30 * day)));
	if (diff < 2 * 365 * day)
		return LoadStr(IDS_WS_YEAR);
	return FormatStr(IDS_WS_YEARS, static_cast<int>(diff / (365 * day)));
}

CString AbsoluteTime(__time64_t t)
{
	ULARGE_INTEGER u;
	u.QuadPart = static_cast<ULONGLONG>(t) * 10000000ULL + 116444736000000000ULL;
	FILETIME ft{ u.LowPart, u.HighPart };
	SYSTEMTIME utc{}, local{};
	if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
		return CString();
	wchar_t date[100] = {};
	wchar_t time[50] = {};
	GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &local, nullptr, date, _countof(date), nullptr);
	GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, time, _countof(time));
	CString s(date);
	s += L", ";
	s += time;
	return s;
}

std::vector<CString> Split(const CString& s, wchar_t sep)
{
	std::vector<CString> out;
	int start = 0;
	for (;;)
	{
		const int pos = s.Find(sep, start);
		if (pos < 0)
		{
			out.push_back(s.Mid(start));
			break;
		}
		out.push_back(s.Mid(start, pos - start));
		start = pos + 1;
	}
	return out;
}

std::vector<CString> Lines(const CString& s)
{
	std::vector<CString> out;
	for (auto line : Split(s, L'\n'))
	{
		line.TrimRight(L'\r');
		if (!line.IsEmpty())
			out.push_back(line);
	}
	return out;
}

CString Unquote(CString path)
{
	path.Trim();
	if (path.GetLength() >= 2 && path[0] == L'"' && path[path.GetLength() - 1] == L'"')
		path = path.Mid(1, path.GetLength() - 2);
	return path;
}

CString Initials(const CString& name)
{
	CString initials;
	bool takeNext = true;
	for (int i = 0; i < name.GetLength() && initials.GetLength() < 2; ++i)
	{
		const wchar_t ch = name[i];
		if (ch == L' ' || ch == L'.' || ch == L'-' || ch == L'_')
		{
			takeNext = true;
			continue;
		}
		if (takeNext && iswalnum(ch))
			initials += static_cast<wchar_t>(towupper(ch));
		takeNext = false;
	}
	if (initials.IsEmpty())
		initials = L"?";
	return initials;
}

Color ColorFor(const CString& key)
{
	unsigned int h = 2166136261u;
	for (int i = 0; i < key.GetLength(); ++i)
		h = (h ^ static_cast<unsigned int>(towlower(key[i]))) * 16777619u;
	return Color(laneColors[h % _countof(laneColors)]);
}

CString RepoName(const CString& path)
{
	CString p = path;
	p.TrimRight(L'\\');
	const int pos = p.ReverseFind(L'\\');
	return pos >= 0 ? p.Mid(pos + 1) : p;
}

CString ParentDir(const CString& path)
{
	CString p = path;
	p.TrimRight(L'\\');
	const int pos = p.ReverseFind(L'\\');
	return pos > 0 ? p.Left(pos) : CString();
}

CString QuotePath(CString path)
{
	path.TrimRight(L'\\');
	if (path.GetLength() == 2 && path[1] == L':')
		path += L'\\'; // keep drive roots valid
	return L"\"" + path + L"\"";
}

// ---- background loading (runs in worker threads; only reads the repository) ----

void ComputeLanes(std::vector<Commit>& commits, int& maxLanes, int& segCount)
{
	constexpr int NONE = -1;
	constexpr int OUTSIDE = INT_MAX;
	std::unordered_map<std::wstring, int> index;
	index.reserve(commits.size() * 2);
	for (int i = 0; i < static_cast<int>(commits.size()); ++i)
		index[std::wstring(commits[i].hash)] = i;

	std::vector<int> lanes;		// row each lane is heading to
	std::vector<int> laneColor;
	std::vector<int> origin;	// lane (at the current row) where the line starts
	std::vector<char> dashed;
	int nextColor = 0;
	maxLanes = 1;

	auto freeLane = [&]() -> int {
		for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
		{
			if (lanes[i] == NONE)
				return i;
		}
		lanes.push_back(NONE);
		laneColor.push_back(0);
		origin.push_back(static_cast<int>(lanes.size()) - 1);
		dashed.push_back(0);
		return static_cast<int>(lanes.size()) - 1;
	};
	auto target = [&index](const CString& hash) -> int {
		auto it = index.find(std::wstring(hash));
		return it == index.end() ? OUTSIDE : it->second;
	};

	const int n = static_cast<int>(commits.size());
	for (int r = 0; r < n; ++r)
	{
		auto& c = commits[r];
		int col = -1;
		for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
		{
			if (lanes[i] == r)
			{
				col = i;
				break;
			}
		}

		// lines from the previous row down to this one
		if (r > 0)
		{
			auto& edges = commits[r - 1].edges;
			for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
			{
				if (lanes[i] == NONE)
					continue;
				Edge e;
				e.from = static_cast<short>(origin[i]);
				e.to = static_cast<short>(lanes[i] == r ? col : i);
				e.color = static_cast<BYTE>(laneColor[i] % 8);
				e.seg = laneColor[i];
				e.dashed = !!dashed[i];
				edges.push_back(e);
			}
		}

		int color;
		if (col >= 0)
			color = laneColor[col];
		else
		{
			col = freeLane();
			color = nextColor++;
		}
		for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
		{
			if (lanes[i] == r)
				lanes[i] = NONE;
			origin[i] = i;
		}

		c.col = col;
		c.color = color % 8;
		c.seg = color;
		if (!c.parents.empty())
		{
			lanes[col] = target(c.parents[0]);
			c.parentRow = lanes[col] == OUTSIDE ? -1 : lanes[col];
			laneColor[col] = color;
			dashed[col] = c.wip ? 1 : 0;
		}
		for (size_t k = 1; k < c.parents.size(); ++k)
		{
			const int t = target(c.parents[k]);
			int parentColor = -1;
			if (t != OUTSIDE)
			{
				for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
				{
					if (lanes[i] == t)
					{
						parentColor = laneColor[i];
						break;
					}
				}
			}
			if (parentColor < 0)
				parentColor = nextColor++;
			const int j = freeLane();
			lanes[j] = t;
			laneColor[j] = parentColor;
			origin[j] = col;
			dashed[j] = 0;
		}
		while (!lanes.empty() && lanes.back() == NONE)
		{
			lanes.pop_back();
			laneColor.pop_back();
			origin.pop_back();
			dashed.pop_back();
		}
		maxLanes = (std::max)({ maxLanes, static_cast<int>(lanes.size()), col + 1 });
	}

	// lines that continue below the last loaded commit
	if (n > 0)
	{
		for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
		{
			if (lanes[i] == NONE)
				continue;
			Edge e;
			e.from = static_cast<short>(origin[i]);
			e.to = static_cast<short>(i);
			e.color = static_cast<BYTE>(laneColor[i] % 8);
			e.seg = laneColor[i];
			e.tail = true;
			commits[n - 1].edges.push_back(e);
		}
	}
	segCount = nextColor;
}

void ParseDecorations(const CString& decorations, const std::vector<CString>& remotes, Commit& c)
{
	for (auto item : Split(decorations, L','))
	{
		item.Trim();
		if (item.IsEmpty())
			continue;
		Ref ref;
		if (CStringUtils::StartsWith(item, L"HEAD -> "))
		{
			ref.name = item.Mid(8);
			ref.kind = Ref::Current;
		}
		else if (item == L"HEAD")
		{
			ref.name = item;
			ref.kind = Ref::Head;
		}
		else if (CStringUtils::StartsWith(item, L"tag: "))
		{
			ref.name = item.Mid(5);
			ref.kind = Ref::Tag;
		}
		else
		{
			bool remote = false;
			for (const auto& r : remotes)
			{
				if (CStringUtils::StartsWith(item, r + L"/"))
					remote = true;
			}
			if (remote && CStringUtils::EndsWith(item, L"/HEAD"))
				continue;
			ref.name = item;
			ref.kind = remote ? Ref::Remote : Ref::Local;
		}
		c.refs.push_back(ref);
	}
	// "master" and "origin/master" on the same commit: show one pill with a cloud
	for (auto& local : c.refs)
	{
		if (local.kind != Ref::Current && local.kind != Ref::Local)
			continue;
		for (auto& remote : c.refs)
		{
			if (remote.kind != Ref::Remote)
				continue;
			const int slash = remote.name.Find(L'/');
			if (slash > 0 && remote.name.Mid(slash + 1) == local.name)
			{
				local.synced = true;
				remote.name.Empty();
			}
		}
	}
	c.refs.erase(std::remove_if(c.refs.begin(), c.refs.end(), [](const Ref& r) { return r.kind == Ref::Remote && r.name.IsEmpty(); }), c.refs.end());
	std::stable_sort(c.refs.begin(), c.refs.end(), [](const Ref& a, const Ref& b) { return a.kind < b.kind; });
}

std::unique_ptr<LoadResult> LoadRepository(CGit& git, int generation)
{
	auto res = std::make_unique<LoadResult>();
	res->generation = generation;
	res->repo = git.m_CurrentDir;
	res->isRepo = true;

	CString out;
	auto run = [&git, &out](const CString& cmd) {
		out.Empty();
		return git.Run(cmd, &out, CP_UTF8) == 0;
	};

	CString headHash;
	if (run(L"git.exe rev-parse -q --verify HEAD"))
	{
		headHash = out.Trim();
		res->hasHead = !headHash.IsEmpty();
	}
	if (run(L"git.exe symbolic-ref -q --short HEAD"))
		res->branch = out.Trim();
	else
	{
		res->detached = true;
		res->branch = headHash.Left(8);
	}

	std::vector<CString> remotes;
	if (run(L"git.exe remote"))
		remotes = Lines(out);

	// uncommitted changes
	if (run(L"git.exe -c core.quotepath=false status --porcelain=v1 --untracked-files=normal"))
	{
		for (const auto& line : Lines(out))
		{
			if (line.GetLength() < 4)
				continue;
			FileChange f;
			const wchar_t x = line[0];
			const wchar_t y = line[1];
			CString path = line.Mid(3);
			if (const int arrow = path.Find(L" -> "); arrow > 0)
			{
				f.oldPath = Unquote(path.Left(arrow));
				path = path.Mid(arrow + 4);
			}
			f.path = Unquote(path);
			if (x == L'?')
				f.status = L'?';
			else if (x == L'U' || y == L'U' || (x == L'A' && y == L'A') || (x == L'D' && y == L'D'))
				f.status = L'U';
			else
				f.status = x != L' ' ? x : y;
			res->wip.push_back(f);
		}
	}

	if (res->hasHead)
	{
		CString cmd;
		cmd.Format(L"git.exe -c log.showSignature=false log --topo-order -n %d --format=%%H%%x1f%%P%%x1f%%an%%x1f%%ae%%x1f%%at%%x1f%%D%%x1f%%s%%x1e HEAD --branches --", MAX_COMMITS);
		if (run(cmd))
		{
			for (auto record : Split(out, L'\x1e'))
			{
				record.TrimLeft(L"\r\n");
				if (record.IsEmpty())
					continue;
				auto fields = Split(record, L'\x1f');
				if (fields.size() < 7)
					continue;
				Commit c;
				c.hash = fields[0];
				for (const auto& p : Split(fields[1], L' '))
				{
					if (!p.IsEmpty())
						c.parents.push_back(p);
				}
				c.author = fields[2];
				c.email = fields[3];
				c.time = _wtoi64(fields[4]);
				c.subject = fields[6];
				for (size_t k = 7; k < fields.size(); ++k)
					c.subject += fields[k];
				c.head = c.hash == headHash;
				ParseDecorations(fields[5], remotes, c);
				if (c.head)
					c.refs.insert(c.refs.begin(), Ref{ CString(), Ref::Here });
				res->commits.push_back(std::move(c));
			}
		}
		else
			res->error = out.Trim();
		res->truncated = static_cast<int>(res->commits.size()) >= MAX_COMMITS;

		if (run(L"git.exe rev-list --count HEAD"))
			res->totalCommits = _wtoi(out);
		if (run(L"git.exe rev-list --left-right --count HEAD...@{upstream}"))
		{
			auto parts = Split(out.Trim(), L'\t');
			if (parts.size() == 2)
			{
				res->ahead = _wtoi(parts[0]);
				res->behind = _wtoi(parts[1]);
			}
		}
	}
	if (run(L"git.exe for-each-ref --format=x refs/heads"))
		res->branchCount = static_cast<int>(Lines(out).size());

	// small statistics
	const __time64_t now = _time64(nullptr);
	std::unordered_set<std::wstring> people;
	for (const auto& c : res->commits)
	{
		CString email = c.email;
		people.insert(std::wstring(email.MakeLower()));
		const __time64_t week = (now - c.time) / (7 * 86400);
		if (week >= 0 && week < 12)
			++res->activity[11 - week];
	}
	res->people = static_cast<int>(people.size());

	if (!res->wip.empty())
	{
		Commit w;
		w.wip = true;
		w.hash = L"WIP";
		w.time = now;
		if (res->hasHead)
			w.parents.push_back(headHash);
		res->commits.insert(res->commits.begin(), std::move(w));
	}

	res->statsTime = now;
	ComputeLanes(res->commits, res->maxLanes, res->segCount);
	return res;
}

std::unique_ptr<DetailResult> LoadDetails(CGit& git, int generation, const CString& hash, const std::vector<CString>& parents)
{
	auto res = std::make_unique<DetailResult>();
	res->generation = generation;
	res->hash = hash;

	CString out;
	auto run = [&git, &out](const CString& cmd) {
		out.Empty();
		return git.Run(cmd, &out, CP_UTF8) == 0;
	};

	if (run(L"git.exe -c log.showSignature=false log -1 --format=%B " + hash))
	{
		CString body = out;
		body.Replace(L"\r\n", L"\n");
		body.Trim();
		const int nl = body.Find(L'\n');
		res->body = nl >= 0 ? body.Mid(nl + 1).Trim() : CString();
	}

	const CString range = parents.empty() ? L"--root " + hash : parents[0] + L" " + hash;
	if (!run(L"git.exe -c core.quotepath=false diff-tree -r -M --no-commit-id --name-status " + range))
	{
		res->failed = true;
		return res;
	}
	for (const auto& line : Lines(out))
	{
		auto fields = Split(line, L'\t');
		if (fields.size() < 2 || fields[0].IsEmpty())
			continue;
		FileChange f;
		f.status = fields[0][0];
		if ((f.status == L'R' || f.status == L'C') && fields.size() >= 3)
		{
			f.oldPath = Unquote(fields[1]);
			f.path = Unquote(fields[2]);
		}
		else
			f.path = Unquote(fields[1]);
		res->files.push_back(f);
	}

	if (run(L"git.exe -c core.quotepath=false diff-tree -r -M --no-commit-id --numstat " + range))
	{
		auto lines = Lines(out);
		if (lines.size() == res->files.size())
		{
			for (size_t i = 0; i < lines.size(); ++i)
			{
				auto fields = Split(lines[i], L'\t');
				if (fields.size() < 3 || fields[0] == L"-")
					continue;
				res->files[i].added = _wtoi(fields[0]);
				res->files[i].deleted = _wtoi(fields[1]);
			}
		}
	}
	return res;
}

// ---- Save page: preview of the changes and the commit itself ----

CString QuoteArg(const CString& s)
{
	return L"\"" + s + L"\"";
}

CString CleanDiffText(CString line)
{
	line.TrimRight(L'\r');
	line.Replace(L"\t", L"    ");
	return line;
}

/// text of a file, UTF-8 or the ANSI code page
CString DecodeText(const char* data, int len)
{
	if (len >= 3 && static_cast<BYTE>(data[0]) == 0xEF && static_cast<BYTE>(data[1]) == 0xBB && static_cast<BYTE>(data[2]) == 0xBF)
	{
		data += 3;
		len -= 3;
	}
	if (len <= 0)
		return CString();
	UINT codePage = CP_UTF8;
	DWORD flags = MB_ERR_INVALID_CHARS;
	int n = MultiByteToWideChar(codePage, flags, data, len, nullptr, 0);
	if (n <= 0)
	{
		codePage = CP_ACP;
		flags = 0;
		n = MultiByteToWideChar(codePage, flags, data, len, nullptr, 0);
	}
	CString s;
	if (n > 0)
	{
		MultiByteToWideChar(codePage, flags, data, len, s.GetBuffer(n), n);
		s.ReleaseBuffer(n);
	}
	return s;
}

bool WriteUtf8File(const CString& path, const CString& text, bool nulSeparated = false)
{
	CStringA data;
	if (!text.IsEmpty())
	{
		const int n = WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), nullptr, 0, nullptr, nullptr);
		WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), data.GetBuffer(n), n, nullptr, nullptr);
		data.ReleaseBuffer(n);
	}
	if (nulSeparated)
	{
		// git reads NUL separated paths (--pathspec-file-nul)
		const int len = data.GetLength();
		char* p = data.GetBuffer(len);
		for (int i = 0; i < len; ++i)
		{
			if (p[i] == '\n')
				p[i] = '\0';
		}
		data.ReleaseBufferSetLength(len);
	}
	const HANDLE h = CreateFile(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	const BOOL ok = WriteFile(h, static_cast<LPCSTR>(data), static_cast<DWORD>(data.GetLength()), &written, nullptr);
	CloseHandle(h);
	return ok && written == static_cast<DWORD>(data.GetLength());
}

CString NewTempFile()
{
	wchar_t dir[MAX_PATH + 1] = {};
	wchar_t file[MAX_PATH + 1] = {};
	if (!GetTempPath(_countof(dir), dir) || !GetTempFileName(dir, L"tgw", 0, file))
		return CString();
	return file;
}

/// a whole file as "added" lines (new files and repositories without commits)
void AddFileAsNew(DiffResult& res, const CString& fullPath)
{
	const HANDLE h = CreateFile(fullPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE)
		return;
	LARGE_INTEGER size{};
	GetFileSizeEx(h, &size);
	const DWORD toRead = static_cast<DWORD>((std::min)(size.QuadPart, static_cast<LONGLONG>(MAX_PREVIEW_BYTES)));
	std::string data(toRead, '\0');
	DWORD read = 0;
	if (toRead > 0)
		ReadFile(h, data.data(), toRead, &read, nullptr);
	CloseHandle(h);
	data.resize(read);
	res.truncated = size.QuadPart > MAX_PREVIEW_BYTES;
	if (data.find('\0') != std::string::npos)
	{
		res.binary = true;
		return;
	}
	auto lines = Split(DecodeText(data.data(), static_cast<int>(data.size())), L'\n');
	if (!lines.empty() && lines.back().IsEmpty())
		lines.pop_back();
	int no = 0;
	for (const auto& line : lines)
	{
		if (static_cast<int>(res.lines.size()) >= MAX_DIFF_LINES)
		{
			res.truncated = true;
			break;
		}
		DiffLine d;
		d.kind = DiffLine::Added;
		d.newNo = ++no;
		d.text = CleanDiffText(line);
		res.lines.push_back(std::move(d));
		++res.added;
	}
}

std::unique_ptr<DiffResult> LoadWorkingDiff(CGit& git, int generation, const FileChange& f, bool hasHead)
{
	auto res = std::make_unique<DiffResult>();
	res->generation = generation;
	res->path = f.path;

	CString out;
	if (f.status == L'?' && f.path.Right(1) == L"/")
	{
		// a new folder: list what is inside
		res->folder = true;
		if (git.Run(L"git.exe --literal-pathspecs -c core.quotepath=false ls-files --others --exclude-standard -- " + QuoteArg(f.path), &out, CP_UTF8) == 0)
		{
			for (const auto& line : Lines(out))
			{
				if (static_cast<int>(res->lines.size()) >= MAX_DIFF_LINES)
				{
					res->truncated = true;
					break;
				}
				DiffLine d;
				d.kind = DiffLine::Note;
				d.text = Unquote(line);
				res->lines.push_back(std::move(d));
				++res->added;
			}
		}
		return res;
	}

	if (f.status == L'?' || !hasHead)
	{
		CString full = git.m_CurrentDir;
		full.TrimRight(L'\\');
		CString rel = f.path;
		rel.Replace(L'/', L'\\');
		AddFileAsNew(*res, full + L'\\' + rel);
		return res;
	}

	CString cmd = L"git.exe --literal-pathspecs -c core.quotepath=false diff HEAD --no-color --no-ext-diff -M -U3 --";
	if (!f.oldPath.IsEmpty())
		cmd += L" " + QuoteArg(f.oldPath);
	cmd += L" " + QuoteArg(f.path);
	if (git.Run(cmd, &out, CP_UTF8) != 0)
	{
		DiffLine d;
		d.kind = DiffLine::Hunk;
		d.text = out.Trim();
		res->lines.push_back(d);
		return res;
	}

	bool inHunk = false;
	int oldNo = 0;
	int newNo = 0;
	for (const auto& raw : Split(out, L'\n'))
	{
		const CString line = CleanDiffText(raw);
		if (CStringUtils::StartsWith(line, L"@@"))
		{
			inHunk = true;
			DiffLine d;
			d.kind = DiffLine::Hunk;
			const int minus = line.Find(L'-');
			const int plus = line.Find(L" +");
			oldNo = minus >= 0 ? _wtoi(line.Mid(minus + 1)) : 0;
			newNo = plus >= 0 ? _wtoi(line.Mid(plus + 2)) : 0;
			d.newNo = newNo;
			const int end = line.Find(L"@@", 2);
			if (end > 0)
				d.text = line.Mid(end + 2).Trim();
			res->lines.push_back(std::move(d));
			continue;
		}
		if (CStringUtils::StartsWith(line, L"diff --git"))
		{
			inHunk = false;
			continue;
		}
		if (!inHunk)
		{
			if (CStringUtils::StartsWith(line, L"Binary files") || CStringUtils::StartsWith(line, L"GIT binary patch"))
				res->binary = true;
			continue;
		}
		if (line.IsEmpty() || line[0] == L'\\')
			continue;
		if (static_cast<int>(res->lines.size()) >= MAX_DIFF_LINES)
		{
			res->truncated = true;
			break;
		}
		DiffLine d;
		d.text = line.Mid(1);
		switch (line[0])
		{
		case L'+':
			d.kind = DiffLine::Added;
			d.newNo = newNo++;
			++res->added;
			break;
		case L'-':
			d.kind = DiffLine::Removed;
			d.oldNo = oldNo++;
			++res->deleted;
			break;
		default:
			d.kind = DiffLine::Context;
			d.oldNo = oldNo++;
			d.newNo = newNo++;
			break;
		}
		res->lines.push_back(std::move(d));
	}
	return res;
}

/// commits the chosen files; only plain git commands, the same ones you would type
std::unique_ptr<SaveResult> RunSave(CGit& git, const CString& message, const std::vector<CString>& paths, const std::vector<CString>& untracked, bool merging, bool push, int files)
{
	auto res = std::make_unique<SaveResult>();
	res->push = push;
	res->files = files;

	const CString msgFile = NewTempFile();
	const CString pathFile = NewTempFile();
	const CString newFile = NewTempFile();
	auto cleanup = [&]() {
		for (const auto& f : { msgFile, pathFile, newFile })
		{
			if (!f.IsEmpty())
				DeleteFile(f);
		}
	};
	if (msgFile.IsEmpty() || pathFile.IsEmpty() || newFile.IsEmpty() || !WriteUtf8File(msgFile, message))
	{
		res->output = L"Could not write a temporary file.";
		cleanup();
		return res;
	}

	CString out;
	CString err;
	auto run = [&](const CString& cmd) {
		out.Empty();
		err.Empty();
		const bool ok = git.Run(cmd, &out, &err, CP_UTF8) == 0;
		CString text = out.Trim();
		if (!err.Trim().IsEmpty())
			text += (text.IsEmpty() ? L"" : L"\n") + err.Trim();
		res->output = text;
		return ok;
	};
	auto joined = [](const std::vector<CString>& list) {
		CString s;
		for (const auto& p : list)
			s += p + L"\n";
		return s;
	};

	bool ok = true;
	if (merging)
	{
		// a merge is finished as a whole
		ok = run(L"git.exe add -A");
		if (ok)
			ok = run(L"git.exe commit -F " + QuoteArg(msgFile));
	}
	else
	{
		if (!untracked.empty())
		{
			ok = WriteUtf8File(newFile, joined(untracked), true) && run(L"git.exe --literal-pathspecs add --pathspec-from-file=" + QuoteArg(newFile) + L" --pathspec-file-nul");
		}
		if (ok)
			ok = WriteUtf8File(pathFile, joined(paths), true) && run(L"git.exe --literal-pathspecs commit -F " + QuoteArg(msgFile) + L" --pathspec-from-file=" + QuoteArg(pathFile) + L" --pathspec-file-nul");
	}
	res->ok = ok;
	if (ok)
	{
		CString hash;
		if (git.Run(L"git.exe rev-parse HEAD", &hash, CP_UTF8) == 0)
			res->hash = hash.Trim();
	}
	cleanup();
	return res;
}

// ---- Send / Receive page ----

CString JoinOutput(CString out, CString err)
{
	out.Trim();
	err.Trim();
	if (out.IsEmpty())
		return err;
	if (err.IsEmpty())
		return out;
	return out + L"\n" + err;
}

/// which commits would be sent / received; for Receive the server is asked first (fetch)
std::unique_ptr<SyncInfo> LoadSyncInfo(CGit& git, int generation, bool push)
{
	auto res = std::make_unique<SyncInfo>();
	res->generation = generation;
	res->push = push;

	CString out;
	auto run = [&git, &out](const CString& cmd) {
		out.Empty();
		return git.Run(cmd, &out, CP_UTF8) == 0;
	};

	if (!run(L"git.exe symbolic-ref -q --short HEAD"))
	{
		res->detached = true;
		return res;
	}
	res->branch = out.Trim();
	if (run(L"git.exe rev-parse --abbrev-ref --symbolic-full-name @{u}") && !out.Trim().IsEmpty())
	{
		res->hasUpstream = true;
		res->target = out.Trim();
	}
	if (run(L"git.exe config --get " + QuoteArg(L"branch." + res->branch + L".remote")))
		res->remote = out.Trim();
	if (res->remote.IsEmpty() || res->remote == L".")
	{
		std::vector<CString> remotes;
		if (run(L"git.exe remote"))
			remotes = Lines(out);
		if (remotes.empty())
		{
			res->noRemote = !res->hasUpstream;
			if (res->noRemote)
				return res;
		}
		else
		{
			res->remote = remotes[0];
			for (const auto& r : remotes)
			{
				if (r == L"origin")
					res->remote = r;
			}
		}
	}

	// ask the server what it has now, so "behind" is true for both pages
	if (!res->remote.IsEmpty() && res->remote != L".")
	{
		CString o;
		CString e;
		if (git.Run(L"git.exe fetch " + QuoteArg(res->remote), &o, &e, CP_UTF8) != 0)
		{
			res->reached = false;
			res->output = JoinOutput(o, e);
			if (!push)
				return res; // nothing to receive when the server cannot be reached
		}
	}

	if (!res->hasUpstream && !res->remote.IsEmpty())
	{
		const CString candidate = res->remote + L"/" + res->branch;
		if (run(L"git.exe rev-parse -q --verify " + QuoteArg(L"refs/remotes/" + candidate)))
			res->target = candidate;
	}
	if (!res->target.IsEmpty() && run(L"git.exe rev-list --left-right --count " + QuoteArg(L"HEAD..." + res->target)))
	{
		auto parts = Split(out.Trim(), L'\t');
		if (parts.size() == 2)
		{
			res->ahead = _wtoi(parts[0]);
			res->behind = _wtoi(parts[1]);
		}
	}

	CString range;
	if (push)
		range = res->target.IsEmpty() ? L"HEAD --not " + QuoteArg(L"--remotes=" + res->remote) : QuoteArg(res->target + L"..HEAD");
	else if (!res->target.IsEmpty())
		range = QuoteArg(L"HEAD.." + res->target);
	else
		return res;

	if (run(L"git.exe rev-list --count " + range))
		res->total = _wtoi(out);
	CString cmd;
	cmd.Format(L"git.exe -c log.showSignature=false log -n %d --format=%%H%%x1f%%an%%x1f%%ae%%x1f%%at%%x1f%%s%%x1e %s --", MAX_SYNC_COMMITS, static_cast<LPCWSTR>(range));
	if (run(cmd))
	{
		for (auto record : Split(out, L'\x1e'))
		{
			record.TrimLeft(L"\r\n");
			auto fields = Split(record, L'\x1f');
			if (fields.size() < 5)
				continue;
			SyncCommit c;
			c.hash = fields[0];
			c.author = fields[1];
			c.email = fields[2];
			c.time = _wtoi64(fields[3]);
			c.subject = fields[4];
			res->commits.push_back(std::move(c));
		}
	}
	return res;
}

/// the plain "git push" / "git pull", the same you would type
std::unique_ptr<SyncResult> RunSync(CGit& git, int generation, bool push, const CString& remote, const CString& branch, bool hasUpstream)
{
	auto res = std::make_unique<SyncResult>();
	res->generation = generation;
	CString cmd;
	if (push)
		cmd = hasUpstream ? CString(L"git.exe push") : L"git.exe push -u " + QuoteArg(remote) + L" " + QuoteArg(branch);
	else
	{
		cmd = L"git.exe pull --no-edit";
		CString rebase;
		if (git.Run(L"git.exe config --get pull.rebase", &rebase, CP_UTF8) != 0 || rebase.Trim().IsEmpty())
			cmd += L" --no-rebase"; // newer git refuses to guess when both sides have new commits
		if (!hasUpstream)
			cmd += L" " + QuoteArg(remote) + L" " + QuoteArg(branch);
	}
	CString out;
	CString err;
	res->ok = git.Run(cmd, &out, &err, CP_UTF8) == 0;
	res->output = JoinOutput(out, err);
	return res;
}

/// what the Send / Receive page offers right now
enum class SyncMode { Detached, NoRemote, Behind, Nothing, NotOnServer, Go };

SyncMode GetSyncMode(const SyncInfo& s)
{
	if (s.detached)
		return SyncMode::Detached;
	if (s.noRemote)
		return SyncMode::NoRemote;
	if (s.push)
	{
		if (s.behind > 0 && !s.target.IsEmpty())
			return SyncMode::Behind;
		if (s.target.IsEmpty())
			return SyncMode::Go; // a new branch: sending creates it on the server
		return s.total > 0 ? SyncMode::Go : SyncMode::Nothing;
	}
	if (s.target.IsEmpty())
		return SyncMode::NotOnServer;
	return s.total > 0 ? SyncMode::Go : SyncMode::Nothing;
}

// ---- drawing helpers ----

float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
float Lerp(float a, float b, float t) { return a + (b - a) * t; }
float Ease(float x)
{
	x = Clamp01(x);
	return 1.0f - std::pow(1.0f - x, 3.0f);
}
float EaseOutBack(float x)
{
	x = Clamp01(x);
	const float c1 = 1.70158f;
	const float c3 = c1 + 1.0f;
	return 1.0f + c3 * std::pow(x - 1.0f, 3.0f) + c1 * std::pow(x - 1.0f, 2.0f);
}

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
CRect ToCRect(const RectF& rc)
{
	return CRect(static_cast<int>(rc.X), static_cast<int>(rc.Y), static_cast<int>(std::ceil(rc.GetRight())), static_cast<int>(std::ceil(rc.GetBottom())));
}

void AddRoundRect(Gdiplus::GraphicsPath& path, const RectF& r, float radius)
{
	const float d = (std::min)(radius * 2.0f, (std::min)(r.Width, r.Height));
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

void StrokeCircle(Gdiplus::Graphics& g, const PointF& center, float radius, const Color& c, float width, bool dashed = false)
{
	Gdiplus::Pen pen(c, width);
	if (dashed)
		pen.SetDashStyle(Gdiplus::DashStyleDash);
	g.DrawEllipse(&pen, center.X - radius, center.Y - radius, radius * 2.0f, radius * 2.0f);
}

/// single line, vertically centered, with ellipsis
void DrawLine(Gdiplus::Graphics& g, const CString& text, const Gdiplus::Font* font, const RectF& rc, const Color& c, Gdiplus::StringAlignment h = Gdiplus::StringAlignmentNear, Gdiplus::StringTrimming trimming = Gdiplus::StringTrimmingEllipsisCharacter)
{
	if (!font || text.IsEmpty() || rc.Width <= 0.0f)
		return;
	Gdiplus::StringFormat fmt;
	fmt.SetAlignment(h);
	fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
	fmt.SetTrimming(trimming);
	fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
	Gdiplus::SolidBrush brush(c);
	g.DrawString(text, text.GetLength(), font, rc, &fmt, &brush);
}

/// wrapped text, returns the used height
float DrawWrapped(Gdiplus::Graphics& g, const CString& text, const Gdiplus::Font* font, float x, float y, float width, const Color& c, Gdiplus::StringAlignment h = Gdiplus::StringAlignmentNear)
{
	if (!font || text.IsEmpty() || width <= 0.0f)
		return 0.0f;
	Gdiplus::StringFormat fmt;
	fmt.SetAlignment(h);
	Gdiplus::SizeF size;
	g.MeasureString(text, text.GetLength(), font, Gdiplus::SizeF(width, 100000.0f), &fmt, &size);
	Gdiplus::SolidBrush brush(c);
	g.DrawString(text, text.GetLength(), font, RectF(x, y, width, size.Height + 2.0f), &fmt, &brush);
	return size.Height;
}

float MeasureWrapped(Gdiplus::Graphics& g, const CString& text, const Gdiplus::Font* font, float width)
{
	if (!font || text.IsEmpty() || width <= 0.0f)
		return 0.0f;
	Gdiplus::StringFormat fmt;
	Gdiplus::SizeF size;
	g.MeasureString(text, text.GetLength(), font, Gdiplus::SizeF(width, 100000.0f), &fmt, &size);
	return size.Height;
}

float MeasureWidth(Gdiplus::Graphics& g, const CString& text, const Gdiplus::Font* font)
{
	if (!font || text.IsEmpty())
		return 0.0f;
	Gdiplus::StringFormat fmt;
	fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
	Gdiplus::SizeF size;
	g.MeasureString(text, text.GetLength(), font, Gdiplus::SizeF(100000.0f, 1000.0f), &fmt, &size);
	return size.Width + 1.0f;
}

/// tiny branch (kind 1) or merge (kind 2) icon
void DrawMiniGraph(Gdiplus::Graphics& g, const RectF& rc, const Color& c, int kind)
{
	const float w = rc.Width;
	const float h = rc.Height;
	Gdiplus::Pen pen(c, (std::max)(1.4f, w * 0.1f));
	pen.SetStartCap(Gdiplus::LineCapRound);
	pen.SetEndCap(Gdiplus::LineCapRound);
	const float r = w * 0.13f;
	const PointF a(rc.X + w * 0.3f, rc.Y + h * 0.18f);
	const PointF b(rc.X + w * 0.3f, rc.Y + h * 0.82f);
	const PointF side(rc.X + w * 0.74f, rc.Y + (kind == 1 ? h * 0.3f : h * 0.18f));
	g.DrawLine(&pen, a.X, a.Y + r, b.X, b.Y - r);
	if (kind == 1)
		g.DrawBezier(&pen, side.X, side.Y + r, side.X, rc.Y + h * 0.62f, a.X, rc.Y + h * 0.5f, a.X, rc.Y + h * 0.7f);
	else
		g.DrawBezier(&pen, side.X, side.Y + r, side.X, rc.Y + h * 0.55f, b.X, rc.Y + h * 0.45f, b.X, b.Y - r);
	StrokeCircle(g, a, r, c, pen.GetWidth());
	StrokeCircle(g, b, r, c, pen.GetWidth());
	StrokeCircle(g, side, r, c, pen.GetWidth());
}

/// background of the text boxes; in dark mode the theme paints edit controls itself
template <typename P>
Color FieldColor(const P& pal)
{
	if (pal.dark)
		return FromCOLORREF(CTheme::darkBkColor);
	return pal.bg;
}

void SetupGraphics(Gdiplus::Graphics& g)
{
	g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
	g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
	g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
}
} // namespace

IMPLEMENT_DYNAMIC(CWorkspaceDlg, CResizableStandAloneDialog)

CWorkspaceDlg::CWorkspaceDlg(CWnd* pParent /*=nullptr*/)
	: CResizableStandAloneDialog(CWorkspaceDlg::IDD, pParent)
{
}

CWorkspaceDlg::~CWorkspaceDlg()
{
}

BEGIN_MESSAGE_MAP(CWorkspaceDlg, CResizableStandAloneDialog)
	ON_WM_PAINT()
	ON_WM_ERASEBKGND()
	ON_WM_SIZE()
	ON_WM_TIMER()
	ON_WM_MOUSEMOVE()
	ON_WM_MOUSELEAVE()
	ON_WM_LBUTTONDOWN()
	ON_WM_LBUTTONUP()
	ON_WM_CONTEXTMENU()
	ON_WM_MOUSEWHEEL()
	ON_WM_SETCURSOR()
	ON_WM_ACTIVATE()
	ON_WM_DESTROY()
	ON_MESSAGE(WM_WS_LOADED, &CWorkspaceDlg::OnLoaded)
	ON_MESSAGE(WM_WS_DETAILS, &CWorkspaceDlg::OnDetails)
	ON_MESSAGE(WM_WS_DIFF, &CWorkspaceDlg::OnDiffLoaded)
	ON_MESSAGE(WM_WS_SAVED, &CWorkspaceDlg::OnSaved)
	ON_MESSAGE(WM_WS_SYNCINFO, &CWorkspaceDlg::OnSyncInfo)
	ON_MESSAGE(WM_WS_SYNCDONE, &CWorkspaceDlg::OnSyncDone)
	ON_WM_CTLCOLOR()
	ON_EN_CHANGE(IDC_WS_SUBJECT, &CWorkspaceDlg::OnEditChange)
	ON_EN_CHANGE(IDC_WS_BODY, &CWorkspaceDlg::OnEditChange)
	ON_EN_SETFOCUS(IDC_WS_SUBJECT, &CWorkspaceDlg::OnEditFocus)
	ON_EN_SETFOCUS(IDC_WS_BODY, &CWorkspaceDlg::OnEditFocus)
	ON_EN_KILLFOCUS(IDC_WS_SUBJECT, &CWorkspaceDlg::OnEditFocus)
	ON_EN_KILLFOCUS(IDC_WS_BODY, &CWorkspaceDlg::OnEditFocus)
END_MESSAGE_MAP()

BOOL CWorkspaceDlg::OnInitDialog()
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

	// text boxes of the Save page (hidden until it opens)
	ModifyStyle(0, WS_CLIPCHILDREN);
	m_editSubject.CreateEx(0, L"EDIT", nullptr, WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, CRect(0, 0, 0, 0), this, IDC_WS_SUBJECT);
	m_editBody.CreateEx(0, L"EDIT", nullptr, WS_CHILD | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, CRect(0, 0, 0, 0), this, IDC_WS_BODY);
	m_editSubject.SetCueBanner(LoadStr(IDS_WS_SAVE_CUE), TRUE);
	UpdateEditFont();

	SetMinTrackSize(CSize(SI(1000), SI(640)));
	EnableSaveRestore(L"WorkspaceDlg");

	// make sure the window fits on the screen
	CRect wr;
	GetWindowRect(&wr);
	MONITORINFO mi = { sizeof(MONITORINFO) };
	if (GetMonitorInfo(MonitorFromWindow(GetSafeHwnd(), MONITOR_DEFAULTTONEAREST), &mi) && !IsZoomed())
	{
		const CRect work(mi.rcWork);
		if (wr.Width() > work.Width() || wr.Height() > work.Height() || !work.PtInRect(wr.TopLeft()))
		{
			const int w = (std::min)(wr.Width(), work.Width() * 94 / 100);
			const int h = (std::min)(wr.Height(), work.Height() * 94 / 100);
			SetWindowPos(nullptr, work.left + (work.Width() - w) / 2, work.top + (work.Height() - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
		}
	}

	LoadRecent();
	Layout();

	CString start = m_sPath;
	if (start.IsEmpty())
	{
		for (const auto& repo : m_recent)
		{
			if (PathIsDirectory(repo))
			{
				start = repo;
				break;
			}
		}
	}
	if (!start.IsEmpty())
		OpenRepo(start);
	else
		UpdateTitle();

	return FALSE;
}

void CWorkspaceDlg::OnDestroy()
{
	KillTimer(ANIM_TIMER);
	KillTimer(DETAIL_TIMER);
	++m_generation; // results that still arrive are ignored
	++m_diffGeneration;
	++m_syncGeneration;
	CResizableStandAloneDialog::OnDestroy();
}

void CWorkspaceDlg::OnCancel()
{
	if (m_bSyncOpen)
	{
		CloseSyncPage();
		return;
	}
	if (m_bSaveOpen)
	{
		CloseSavePage();
		return;
	}
	if (m_popAction >= 0)
	{
		m_popAction = -1;
		Invalidate(FALSE);
		return;
	}
	CResizableStandAloneDialog::OnCancel();
}

void CWorkspaceDlg::UpdateFonts()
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
	m_fontBrand = make(17.0f, Gdiplus::FontStyleBold);
	m_fontRepoTitle = make(24.0f, Gdiplus::FontStyleBold);
	m_fontSection = make(11.0f, Gdiplus::FontStyleBold);
	m_fontItem = make(13.5f, Gdiplus::FontStyleRegular);
	m_fontItemBold = make(13.5f, Gdiplus::FontStyleBold);
	m_fontSmall = make(12.0f, Gdiplus::FontStyleRegular);
	m_fontSmallBold = make(12.0f, Gdiplus::FontStyleBold);
	m_fontPill = make(11.5f, Gdiplus::FontStyleBold);
	m_fontStat = make(19.0f, Gdiplus::FontStyleBold);
	m_fontButton = make(13.5f, Gdiplus::FontStyleBold);
	m_fontBody = make(14.0f, Gdiplus::FontStyleRegular);
	m_fontDetailTitle = make(16.5f, Gdiplus::FontStyleBold);
	m_fontWelcome = make(28.0f, Gdiplus::FontStyleBold);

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

CWorkspaceDlg::Palette CWorkspaceDlg::GetPalette() const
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
		p.hover = FromCOLORREF(GetSysColor(COLOR_BTNFACE));
		p.accent = FromCOLORREF(GetSysColor(COLOR_HIGHLIGHT));
		p.accentSoft = Alpha(p.accent, 90);
		p.shadow = Color(0, 0, 0, 0);
		p.dark = false;
	}
	else if (CTheme::Instance().IsDarkTheme())
	{
		p.bg = Color(0xFF1C1C1E);
		p.sidebar = Color(0xFF161618);
		p.card = Color(0xFF26262A);
		p.text = Color(0xFFF3F4F6);
		p.muted = Color(0xFFA1A1AA);
		p.border = Color(0xFF34343A);
		p.hover = Color(0xFF2E2E33);
		p.accent = Color(0xFF60A5FA);
		p.accentSoft = Color(0x3360A5FA);
		p.shadow = Color(0, 0, 0, 0);
		p.dark = true;
	}
	else
	{
		p.bg = Color(0xFFF5F7FA);
		p.sidebar = Color(0xFFECEFF4);
		p.card = Color(0xFFFFFFFF);
		p.text = Color(0xFF1F2937);
		p.muted = Color(0xFF6B7280);
		p.border = Color(0xFFE3E7ED);
		p.hover = Color(0xFFF1F4F8);
		p.accent = Color(colBlue);
		p.accentSoft = Color(0x1F3B82F6);
		p.shadow = Color(0, 15, 23, 42);
		p.dark = false;
	}
	return p;
}

Color CWorkspaceDlg::Deep(const Color& c) const
{
	return CTheme::Instance().IsDarkTheme() ? Mix(c, Color(0xFFFFFFFF), 0.35f) : Mix(c, Color(0xFF000000), 0.28f);
}

Color CWorkspaceDlg::Soft(const Color& c) const
{
	return Alpha(c, CTheme::Instance().IsDarkTheme() ? 56 : 34);
}

void CWorkspaceDlg::SetTheme(bool bDark)
{
	CResizableStandAloneDialog::SetTheme(bDark);
	if (m_editSubject.GetSafeHwnd())
	{
		m_editSubject.Invalidate();
		m_editBody.Invalidate();
	}
	Invalidate(FALSE);
}

void CWorkspaceDlg::UpdateTitle()
{
	CString title;
	if (!m_sRepo.IsEmpty())
	{
		title = RepoName(m_sRepo);
		title += L" - ";
	}
	title += LoadStr(IDS_WS_TITLE);
	title += L" - TortoiseGit";
	SetWindowText(title);
}

// ---- repositories ----

void CWorkspaceDlg::LoadRecent()
{
	m_recent.clear();
	CRegString reg(L"Software\\TortoiseGit\\WorkspaceRecent");
	for (const auto& item : Split(CString(reg), L'*'))
	{
		if (!item.IsEmpty() && m_recent.size() < MAX_RECENT)
			m_recent.push_back(item);
	}
}

void CWorkspaceDlg::SaveRecent() const
{
	CString value;
	for (const auto& item : m_recent)
	{
		if (!value.IsEmpty())
			value += L'*';
		value += item;
	}
	CRegString reg(L"Software\\TortoiseGit\\WorkspaceRecent");
	reg = value;
}

void CWorkspaceDlg::AddRecent(const CString& repo)
{
	auto it = std::find_if(m_recent.begin(), m_recent.end(), [&repo](const CString& r) { return r.CompareNoCase(repo) == 0; });
	if (it != m_recent.end())
		m_recent.erase(it);
	m_recent.insert(m_recent.begin(), repo);
	if (m_recent.size() > MAX_RECENT)
		m_recent.resize(MAX_RECENT);
	SaveRecent();
}

void CWorkspaceDlg::OpenRepo(const CString& path)
{
	CString p = path;
	p.TrimRight(L'\\');
	if (p.GetLength() == 2 && p[1] == L':')
		p += L'\\';

	if (m_bSaveOpen)
		CloseSavePage();
	if (m_bSyncOpen)
	{
		m_syncPhase = SyncPhase::Ready; // a running push/pull keeps going, but this page is gone
		CloseSyncPage();
	}
	m_popAction = -1;
	m_data.reset();
	m_sel = -1;
	m_scroll = m_scrollTarget = 0.0f;
	m_detailScroll = 0.0f;
	m_detailCache.clear();
	m_detailPending.clear();
	m_sErrorText.Empty();

	CString top;
	if (GitAdminDir::IsBareRepo(p))
		top = p;
	else if (!GitAdminDir::HasAdminDir(p, true, &top))
	{
		++m_generation;
		m_bReloading = false;
		m_sRepo = p;
		m_state = State::NotRepo;
		UpdateTitle();
		Invalidate(FALSE);
		return;
	}
	if (top.IsEmpty())
		top = p;

	m_sRepo = top;
	g_Git.m_CurrentDir = top; // the reset/revert dialogs started from here work on this repository
	AddRecent(top);
	UpdateTitle();
	Reload(false);
}

void CWorkspaceDlg::UpdateHighlight(bool animate)
{
	const ULONGLONG now = GetTickCount64();
	m_hlOld = std::move(m_hlNew);
	m_hlNew.clear();
	if (m_data && m_sel >= 0 && m_sel < static_cast<int>(m_data->commits.size()) && m_data->segCount > 0)
	{
		m_hlNew.assign(m_data->segCount, 0);
		const auto& commits = m_data->commits;
		int r = m_sel;
		for (int guard = 0; r >= 0 && r < static_cast<int>(commits.size()) && guard < static_cast<int>(commits.size()); ++guard)
		{
			const int seg = commits[r].seg;
			if (seg >= 0 && seg < m_data->segCount)
				m_hlNew[seg] = 1;
			r = commits[r].parentRow;
		}
	}
	if (!animate || m_bReduceMotion)
		m_hlOld = m_hlNew;
	m_hlAt = now;
	StartAnimation();
}

int CWorkspaceDlg::HighlightAlpha(int seg, float t) const
{
	constexpr int dim = 64;
	auto alphaOf = [seg](const std::vector<char>& set) {
		if (set.empty())
			return 255;
		return seg >= 0 && seg < static_cast<int>(set.size()) && set[seg] ? 255 : dim;
	};
	const int a = alphaOf(m_hlOld);
	const int b = alphaOf(m_hlNew);
	return static_cast<int>(a + (b - a) * t);
}

void CWorkspaceDlg::BrowseForRepo()
{
	CBrowseFolder browser;
	browser.SetInfo(LoadStr(IDS_WS_OPENFOLDER));
	CString path = m_sRepo;
	if (browser.Show(GetSafeHwnd(), path) == CBrowseFolder::OK && !path.IsEmpty())
		OpenRepo(path);
}

void CWorkspaceDlg::Reload(bool keepView)
{
	if (m_sRepo.IsEmpty())
		return;
	if (!keepView || !m_data)
	{
		m_state = State::Loading;
		m_data.reset();
		m_sel = -1;
	}
	m_sPendingSelection.Empty();
	if (const auto* c = SelectedCommit())
		m_sPendingSelection = c->hash;

	const int generation = ++m_generation;
	auto git = std::make_unique<CGit>();
	git->m_IsUseGitDLL = false;
	git->m_CurrentDir = m_sRepo;
	const HWND hWnd = GetSafeHwnd();
	std::thread([hWnd, generation](std::unique_ptr<CGit> pGit) {
		std::unique_ptr<LoadResult> res;
		try
		{
			res = LoadRepository(*pGit, generation);
		}
		catch (...)
		{
			res = std::make_unique<LoadResult>();
			res->generation = generation;
			res->error = L"Unexpected error while reading the repository.";
		}
		if (::PostMessage(hWnd, WM_WS_LOADED, 0, reinterpret_cast<LPARAM>(res.get())))
			res.release();
	}, std::move(git)).detach();

	m_bReloading = true;
	StartAnimation();
	Invalidate(FALSE);
}

LRESULT CWorkspaceDlg::OnLoaded(WPARAM /*wParam*/, LPARAM lParam)
{
	std::unique_ptr<LoadResult> res(reinterpret_cast<LoadResult*>(lParam));
	if (!res || res->generation != m_generation)
		return 0;

	m_bReloading = false;
	m_lastLoad = GetTickCount64();
	if (!res->error.IsEmpty() && res->commits.empty())
	{
		m_state = State::Error;
		m_sErrorText = res->error;
		m_data.reset();
		Invalidate(FALSE);
		return 0;
	}

	const bool firstLoad = !m_data;
	m_data = std::move(res);
	m_state = State::Ready;
	if (firstLoad)
		m_loadedAt = GetTickCount64();

	int sel = -1;
	const int count = static_cast<int>(m_data->commits.size());
	if (!m_sPendingSelection.IsEmpty())
	{
		for (int i = 0; i < count; ++i)
		{
			if (m_data->commits[i].hash == m_sPendingSelection)
			{
				sel = i;
				break;
			}
		}
	}
	if (sel < 0 && count > 0)
		sel = 0;
	m_sel = sel;
	UpdateHighlight(false);
	ClampScroll();
	if (firstLoad)
		m_scroll = m_scrollTarget = 0.0f;
	if (m_bSaveOpen)
		SyncSaveFiles();
	RequestDetails();
	StartAnimation();
	Invalidate(FALSE);
	return 0;
}

void CWorkspaceDlg::RequestDetails()
{
	const Commit* c = SelectedCommit();
	if (!c || c->wip || m_detailCache.find(c->hash) != m_detailCache.end() || m_detailPending.find(c->hash) != m_detailPending.end())
		return;

	m_detailPending.insert(c->hash);
	const int generation = ++m_detailGeneration;
	auto git = std::make_unique<CGit>();
	git->m_IsUseGitDLL = false;
	git->m_CurrentDir = m_sRepo;
	const HWND hWnd = GetSafeHwnd();
	std::thread([hWnd, generation](std::unique_ptr<CGit> pGit, CString hash, std::vector<CString> parents) {
		std::unique_ptr<DetailResult> res;
		try
		{
			res = LoadDetails(*pGit, generation, hash, parents);
		}
		catch (...)
		{
			res = std::make_unique<DetailResult>();
			res->hash = hash;
			res->failed = true;
		}
		if (::PostMessage(hWnd, WM_WS_DETAILS, 0, reinterpret_cast<LPARAM>(res.get())))
			res.release();
	}, std::move(git), c->hash, c->parents).detach();
	StartAnimation();
}

LRESULT CWorkspaceDlg::OnDetails(WPARAM /*wParam*/, LPARAM lParam)
{
	std::unique_ptr<DetailResult> res(reinterpret_cast<DetailResult*>(lParam));
	if (!res)
		return 0;
	m_detailPending.erase(res->hash);
	if (m_detailCache.size() > 300)
		m_detailCache.clear();
	const CString hash = res->hash;
	m_detailCache[hash] = std::move(res);
	if (const Commit* c = SelectedCommit(); c && c->hash == hash)
		Invalidate(FALSE);
	return 0;
}

const Commit* CWorkspaceDlg::SelectedCommit() const
{
	if (!m_data || m_sel < 0 || m_sel >= static_cast<int>(m_data->commits.size()))
		return nullptr;
	return &m_data->commits[m_sel];
}

void CWorkspaceDlg::SelectRow(int row, bool ensureVisible)
{
	if (!m_data || m_data->commits.empty())
		return;
	row = std::clamp(row, 0, static_cast<int>(m_data->commits.size()) - 1);
	if (row != m_sel)
	{
		m_sel = row;
		m_detailScroll = 0.0f;
		UpdateHighlight(true);
		SetTimer(DETAIL_TIMER, 120, nullptr);
	}
	if (ensureVisible)
	{
		const float rh = RowHeight();
		const float top = row * rh;
		const float height = static_cast<float>(m_rcList.Height());
		if (top < m_scrollTarget)
			m_scrollTarget = top;
		else if (top + rh > m_scrollTarget + height)
			m_scrollTarget = top + rh - height;
		ClampScroll();
		StartAnimation();
	}
	Invalidate(FALSE);
}

// ---- actions ----

void CWorkspaceDlg::RunProc(const CString& command, const CString& path, const CString& extra, bool refreshAfter)
{
	CString cmd = L"/command:" + command;
	if (!path.IsEmpty())
		cmd += L" /path:" + QuotePath(path);
	if (!extra.IsEmpty())
		cmd += L" " + extra;
	CCommonAppUtils::RunTortoiseGitProc(cmd);
	if (refreshAfter)
		m_bRefreshOnActivate = true;
}

void CWorkspaceDlg::DoAction(int action)
{
	if (action < 0 || action >= ACTION_COUNT || m_sRepo.IsEmpty())
		return;
	m_popAction = -1;
	if (action == ACTION_COMMIT && m_state == State::Ready)
	{
		OpenSavePage();
		return;
	}
	if ((action == ACTION_PUSH || action == ACTION_PULL || action == ACTION_FETCH) && m_state == State::Ready && m_data && m_data->hasHead)
	{
		OpenSyncPage(action == ACTION_PUSH);
		return;
	}
	RunProc(actions[action].command, m_sRepo);
	Invalidate(FALSE);
}

void CWorkspaceDlg::ShowHelp(int action)
{
	if (m_popAction == action)
		m_popAction = -1;
	else
	{
		m_popAction = action;
		m_popStart = GetTickCount64();
		StartAnimation();
	}
	Invalidate(FALSE);
}

const std::vector<FileChange>* CWorkspaceDlg::SelectedFiles() const
{
	const Commit* c = SelectedCommit();
	if (!c)
		return nullptr;
	if (c->wip)
		return &m_data->wip;
	auto it = m_detailCache.find(c->hash);
	if (it == m_detailCache.end() || !it->second)
		return nullptr;
	return &it->second->files;
}

void CWorkspaceDlg::OpenFileDiff(int file)
{
	const Commit* c = SelectedCommit();
	const auto* files = SelectedFiles();
	if (!c || !files || file < 0 || file >= static_cast<int>(files->size()))
		return;
	const FileChange& f = (*files)[file];
	CString full = m_sRepo;
	full.TrimRight(L'\\');
	full += L'\\';
	CString rel = f.path;
	rel.Replace(L'/', L'\\');
	full += rel;

	if (c->wip)
	{
		RunProc(L"diff", full, CString(), false);
		return;
	}
	if (c->parents.empty())
	{
		RunProc(L"showcompare", m_sRepo, L"/revision1:" + c->hash + L"~0 /revision2:" + c->hash, false);
		return;
	}
	RunProc(L"diff", full, L"/startrev:" + c->parents[0] + L" /endrev:" + c->hash, false);
}

void CWorkspaceDlg::ShowCommitChanges()
{
	const Commit* c = SelectedCommit();
	if (!c)
		return;
	if (c->wip)
	{
		DoAction(ACTION_COMMIT);
		return;
	}
	if (c->parents.empty())
		return;
	RunProc(L"showcompare", m_sRepo, L"/revision1:" + c->parents[0] + L" /revision2:" + c->hash, false);
}

void CWorkspaceDlg::CopySelectedHash()
{
	const Commit* c = SelectedCommit();
	if (!c || c->wip)
		return;
	CStringUtils::WriteAsciiStringToClipboard(c->hash, GetSafeHwnd());
	m_copiedAt = GetTickCount64();
	StartAnimation();
	Invalidate(FALSE);
}

CString CWorkspaceDlg::FullPath(const FileChange& f) const
{
	CString full = m_sRepo;
	full.TrimRight(L'\\');
	CString rel = f.path;
	rel.Replace(L'/', L'\\');
	return full + L'\\' + rel;
}

int CWorkspaceDlg::HotFile() const
{
	switch (m_hot.kind)
	{
	case HitKind::File:
	case HitKind::FileDiff:
	case HitKind::FileUndo:
	case HitKind::FileMore:
		return m_hot.index;
	default:
		return -1;
	}
}

void CWorkspaceDlg::ShowToast(const CString& text, bool error)
{
	m_toast = text;
	m_toastError = error;
	m_toastAt = GetTickCount64();
	StartAnimation();
	Invalidate(FALSE);
}

void CWorkspaceDlg::JumpToWeek(int week)
{
	if (!m_data || week < 0 || week >= 12)
		return;
	const __time64_t from = m_data->statsTime - static_cast<__time64_t>(12 - week) * 7 * 86400;
	const __time64_t to = m_data->statsTime - static_cast<__time64_t>(11 - week) * 7 * 86400;
	const auto& commits = m_data->commits;
	for (int r = 0; r < static_cast<int>(commits.size()); ++r)
	{
		if (!commits[r].wip && commits[r].time > from && commits[r].time <= to)
		{
			SelectRow(r, false);
			// put it near the top so the story of that week is visible
			m_scrollTarget = (std::max)(0.0f, r * RowHeight() - RowHeight() * 2);
			ClampScroll();
			StartAnimation();
			return;
		}
	}
	ShowToast(LoadStr(IDS_WS_NOCOMMITSWEEK), true);
}

void CWorkspaceDlg::RevertCommit()
{
	const Commit* c = SelectedCommit();
	if (!c || c->wip || !m_data || !m_data->hasHead)
		return;
	const CString hash = c->hash;
	const CString subject = c->subject;
	const bool merge = c->parents.size() > 1;

	// mixing an undo into unsaved work is confusing: save or put it aside first
	bool dirty = false;
	for (const auto& f : m_data->wip)
		dirty = dirty || f.status != L'?';
	if (dirty)
	{
		const UINT choice = CMessageBox::Show(GetSafeHwnd(), LoadStr(IDS_WS_REVERTCOMMIT_DIRTY), L"TortoiseGit", 1, IDI_INFORMATION,
			ActionLabel(ACTION_COMMIT), ActionLabel(ACTION_STASH), LoadStr(IDS_WS_CANCEL));
		if (choice == 1)
			DoAction(ACTION_COMMIT);
		else if (choice == 2)
			DoAction(ACTION_STASH);
		return;
	}

	CString ask;
	ask.Format(LoadStr(IDS_WS_REVERTCOMMIT_ASK), static_cast<LPCWSTR>(subject));
	if (merge)
		ask += L"\n\n" + LoadStr(IDS_WS_REVERTCOMMIT_MERGE);
	if (CMessageBox::Show(GetSafeHwnd(), ask, L"TortoiseGit", 2, IDI_QUESTION, LoadStr(IDS_WS_REVERT_BTN), LoadStr(IDS_WS_CANCEL)) != 1)
		return;

	g_Git.m_CurrentDir = m_sRepo;
	CWaitCursor wait;
	if (g_Git.GitRevert(merge ? 1 : 0, CGitHash::FromHexStr(hash)))
	{
		const CString err = g_Git.GetGitLastErr(LoadStr(IDS_WS_REVERTCOMMIT_FAIL), CGit::GIT_CMD_REVERT);
		CMessageBox::Show(GetSafeHwnd(), err, L"TortoiseGit", MB_OK | MB_ICONWARNING);
		Reload(true);
		return;
	}
	Reload(true);
	// the undo is now in "changes not saved yet": offer to save it right away
	if (CMessageBox::Show(GetSafeHwnd(), LoadStr(IDS_WS_REVERTCOMMIT_DONE), L"TortoiseGit", 1, IDI_INFORMATION, ActionLabel(ACTION_COMMIT), LoadStr(IDS_WS_LATER)) == 1)
		DoAction(ACTION_COMMIT);
}

void CWorkspaceDlg::ResetToCommit()
{
	const Commit* c = SelectedCommit();
	if (!c || c->wip || !m_data || !m_data->hasHead)
		return;
	g_Git.m_CurrentDir = m_sRepo;
	// the usual reset dialog explains soft, mixed and hard
	if (CAppUtils::GitReset(GetSafeHwnd(), c->hash))
		ShowToast(LoadStr(IDS_WS_RESET_DONE));
	Reload(true);
}

void CWorkspaceDlg::UndoFile(int file)
{
	const Commit* c = SelectedCommit();
	const auto* files = SelectedFiles();
	if (!c || !files || file < 0 || file >= static_cast<int>(files->size()))
		return;
	const FileChange& f = (*files)[file];
	if (!c->wip)
	{
		RestoreFile(file, f.status == L'D');
		return;
	}
	const CString full = FullPath(f);
	switch (f.status)
	{
	case L'?':
		RunProc(L"add", full);
		break;
	case L'U':
		RunProc(L"conflicteditor", full);
		break;
	default:
		// the revert dialog shows the file with a checkbox and asks before throwing anything away
		RunProc(L"revert", full);
		break;
	}
}

void CWorkspaceDlg::RestoreFile(int file, bool before)
{
	const Commit* c = SelectedCommit();
	const auto* files = SelectedFiles();
	if (!c || c->wip || !files || file < 0 || file >= static_cast<int>(files->size()))
		return;
	const FileChange f = (*files)[file];
	if (!before && f.status == L'D')
		before = true; // the file does not exist in this commit, only before it
	if (before && (c->parents.empty() || f.status == L'A'))
	{
		ShowToast(LoadStr(IDS_WS_F_NOTBEFORE), true);
		return;
	}
	const CString rev = before ? c->parents[0] : c->hash;
	CString path = before && !f.oldPath.IsEmpty() ? f.oldPath : f.path;
	path.Replace(L'\\', L'/');
	const int slash = path.ReverseFind(L'/');
	const CString name = slash >= 0 ? path.Mid(slash + 1) : path;

	CString ask;
	ask.Format(LoadStr(before ? IDS_WS_F_RESTOREBEFORE_ASK : IDS_WS_F_RESTORE_ASK), static_cast<LPCWSTR>(name), static_cast<LPCWSTR>(c->subject));
	if (CMessageBox::Show(GetSafeHwnd(), ask, L"TortoiseGit", 2, IDI_QUESTION, LoadStr(IDS_WS_F_RESTORE_BTN), LoadStr(IDS_WS_CANCEL)) != 1)
		return;

	g_Git.m_CurrentDir = m_sRepo;
	CString cmd;
	cmd.Format(L"git.exe checkout %s -- \"%s\"", static_cast<LPCWSTR>(rev), static_cast<LPCWSTR>(path));
	CString out;
	CWaitCursor wait;
	if (g_Git.Run(cmd, &out, CP_UTF8))
	{
		CMessageBox::Show(GetSafeHwnd(), LoadStr(IDS_WS_F_ERROR) + L"\n\n" + out, L"TortoiseGit", MB_OK | MB_ICONERROR);
		return;
	}
	CString done;
	done.Format(LoadStr(IDS_WS_F_RESTORE_DONE), static_cast<LPCWSTR>(name));
	ShowToast(done);
	Reload(true);
}

void CWorkspaceDlg::SaveFileVersion(int file)
{
	const Commit* c = SelectedCommit();
	const auto* files = SelectedFiles();
	if (!c || c->wip || !files || file < 0 || file >= static_cast<int>(files->size()))
		return;
	const FileChange& f = (*files)[file];
	const bool before = f.status == L'D';
	if (before && c->parents.empty())
		return;
	const CString rev = before ? c->parents[0] : c->hash;
	CString name = f.path;
	name.Replace(L'/', L'\\');
	name = name.Mid(name.ReverseFind(L'\\') + 1);
	CString ext = PathFindExtension(name);
	CString suggested = name.Left(name.GetLength() - ext.GetLength()) + L"-" + rev.Left(7) + ext;
	CFileDialog dlg(FALSE, nullptr, suggested, OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR, nullptr, this);
	if (dlg.DoModal() != IDOK)
		return;
	RunProc(L"cat", FullPath(f), L"/revision:" + rev + L" /savepath:" + QuotePath(dlg.GetPathName()), false);
}

void CWorkspaceDlg::ShowCommitMenu(CPoint screen)
{
	const Commit* c = SelectedCommit();
	if (!c || !m_data)
		return;
	enum { ID_COPY = 1, ID_COMPARE, ID_BROWSE, ID_BRANCH, ID_TAG, ID_SWITCH, ID_REVERT, ID_RESET, ID_UNDOALL, ID_STASH };
	CMenu menu;
	if (!menu.CreatePopupMenu())
		return;
	if (c->wip)
	{
		menu.AppendMenu(MF_STRING, ID_COMPARE, ActionLabel(ACTION_COMMIT));
		menu.AppendMenu(MF_STRING, ID_STASH, ActionLabel(ACTION_STASH));
		menu.AppendMenu(MF_SEPARATOR);
		menu.AppendMenu(MF_STRING, ID_UNDOALL, LoadStr(IDS_WS_ACT_UNDOALL));
	}
	else
	{
		if (!c->parents.empty())
			menu.AppendMenu(MF_STRING, ID_COMPARE, LoadStr(IDS_WS_MENU_COMPARE));
		menu.AppendMenu(MF_STRING, ID_BROWSE, LoadStr(IDS_WS_MENU_BROWSE));
		menu.AppendMenu(MF_SEPARATOR);
		menu.AppendMenu(MF_STRING, ID_BRANCH, LoadStr(IDS_WS_MENU_BRANCH));
		menu.AppendMenu(MF_STRING, ID_TAG, LoadStr(IDS_WS_MENU_TAG));
		menu.AppendMenu(MF_STRING, ID_SWITCH, LoadStr(IDS_WS_MENU_SWITCH));
		if (m_data->hasHead)
		{
			menu.AppendMenu(MF_SEPARATOR);
			menu.AppendMenu(MF_STRING, ID_REVERT, LoadStr(IDS_WS_ACT_REVERTCOMMIT) + L"...");
			menu.AppendMenu(MF_STRING, ID_RESET, LoadStr(IDS_WS_ACT_RESET) + L"...");
		}
		menu.AppendMenu(MF_SEPARATOR);
		menu.AppendMenu(MF_STRING, ID_COPY, LoadStr(IDS_WS_MENU_COPYHASH));
	}
	const int cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_RIGHTBUTTON, screen.x, screen.y, this);
	const CString hash = c->hash;
	switch (cmd)
	{
	case ID_COMPARE:
		ShowCommitChanges();
		break;
	case ID_BROWSE:
		RunProc(L"repobrowser", m_sRepo, L"/rev:" + hash, false);
		break;
	case ID_BRANCH:
		RunProc(L"branch", m_sRepo, L"/rev:" + hash);
		break;
	case ID_TAG:
		RunProc(L"tag", m_sRepo, L"/rev:" + hash);
		break;
	case ID_SWITCH:
		RunProc(L"switch", m_sRepo, L"/rev:" + hash);
		break;
	case ID_REVERT:
		RevertCommit();
		break;
	case ID_RESET:
		ResetToCommit();
		break;
	case ID_UNDOALL:
		RunProc(L"revert", m_sRepo);
		break;
	case ID_STASH:
		DoAction(ACTION_STASH);
		break;
	case ID_COPY:
		CopySelectedHash();
		break;
	default:
		break;
	}
}

void CWorkspaceDlg::ShowFileMenu(int file, CPoint screen)
{
	const Commit* c = SelectedCommit();
	const auto* files = SelectedFiles();
	if (!c || !files || file < 0 || file >= static_cast<int>(files->size()))
		return;
	const FileChange f = (*files)[file];
	const CString full = FullPath(f);
	const bool exists = PathFileExists(full) != FALSE;
	CString rel = f.path;
	rel.Replace(L'\\', L'/');

	enum { ID_DIFF = 1, ID_OPEN, ID_EXPLORER, ID_UNDO, ID_ADD, ID_IGNORE, ID_RESOLVE, ID_RESOLVED, ID_HISTORY, ID_BLAME, ID_COPY, ID_RESTORE, ID_RESTOREBEFORE, ID_SAVEAS };
	CMenu menu;
	if (!menu.CreatePopupMenu())
		return;
	if (!(c->wip && (f.status == L'?' || f.status == L'D')))
		menu.AppendMenu(MF_STRING, ID_DIFF, LoadStr(IDS_WS_F_DIFF));
	if (exists)
	{
		menu.AppendMenu(MF_STRING, ID_OPEN, LoadStr(IDS_WS_F_OPEN));
		menu.AppendMenu(MF_STRING, ID_EXPLORER, LoadStr(IDS_WS_F_EXPLORER));
	}
	menu.AppendMenu(MF_SEPARATOR);
	if (c->wip)
	{
		if (f.status == L'?')
		{
			menu.AppendMenu(MF_STRING, ID_ADD, LoadStr(IDS_WS_F_ADD));
			menu.AppendMenu(MF_STRING, ID_IGNORE, LoadStr(IDS_WS_F_IGNORE));
		}
		else if (f.status == L'U')
		{
			menu.AppendMenu(MF_STRING, ID_RESOLVE, LoadStr(IDS_WS_F_RESOLVE));
			menu.AppendMenu(MF_STRING, ID_RESOLVED, LoadStr(IDS_WS_F_RESOLVED));
			menu.AppendMenu(MF_STRING, ID_UNDO, LoadStr(IDS_WS_F_UNDO));
		}
		else
			menu.AppendMenu(MF_STRING, ID_UNDO, LoadStr(IDS_WS_F_UNDO));
	}
	else if (m_data->hasHead)
	{
		if (f.status != L'D')
			menu.AppendMenu(MF_STRING, ID_RESTORE, LoadStr(IDS_WS_F_RESTORE) + L"...");
		if (!c->parents.empty() && f.status != L'A')
			menu.AppendMenu(MF_STRING, ID_RESTOREBEFORE, LoadStr(IDS_WS_F_RESTOREBEFORE) + L"...");
		menu.AppendMenu(MF_STRING, ID_SAVEAS, LoadStr(IDS_WS_F_SAVEAS));
	}
	if (f.status != L'?')
	{
		menu.AppendMenu(MF_SEPARATOR);
		menu.AppendMenu(MF_STRING, ID_HISTORY, LoadStr(IDS_WS_F_HISTORY));
		if (exists || !c->wip)
			menu.AppendMenu(MF_STRING, ID_BLAME, LoadStr(IDS_WS_F_BLAME));
	}
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING, ID_COPY, LoadStr(IDS_WS_F_COPYPATH));

	const int cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_RIGHTBUTTON, screen.x, screen.y, this);
	switch (cmd)
	{
	case ID_DIFF:
		OpenFileDiff(file);
		break;
	case ID_OPEN:
		ShellExecute(GetSafeHwnd(), L"open", full, nullptr, nullptr, SW_SHOWNORMAL);
		break;
	case ID_EXPLORER:
	{
		PIDLIST_ABSOLUTE pidl = ILCreateFromPath(full);
		if (pidl)
		{
			SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
			ILFree(pidl);
		}
		break;
	}
	case ID_UNDO:
		RunProc(L"revert", full);
		break;
	case ID_ADD:
		RunProc(L"add", full);
		break;
	case ID_IGNORE:
		RunProc(L"ignore", full);
		break;
	case ID_RESOLVE:
		RunProc(L"conflicteditor", full);
		break;
	case ID_RESOLVED:
		RunProc(L"resolve", full);
		break;
	case ID_RESTORE:
		RestoreFile(file, false);
		break;
	case ID_RESTOREBEFORE:
		RestoreFile(file, true);
		break;
	case ID_SAVEAS:
		SaveFileVersion(file);
		break;
	case ID_HISTORY:
		RunProc(L"log", full, CString(), false);
		break;
	case ID_BLAME:
		RunProc(L"blame", full, c->wip ? CString() : L"/endrev:" + c->hash, false);
		break;
	case ID_COPY:
		CStringUtils::WriteAsciiStringToClipboard(rel, GetSafeHwnd());
		ShowToast(LoadStr(IDS_WS_COPIED));
		break;
	default:
		break;
	}
}

// ---- animation / scrolling ----

float CWorkspaceDlg::RowHeight() const
{
	return S(38.0f);
}

int CWorkspaceDlg::MaxScroll() const
{
	if (!m_data)
		return 0;
	const float content = m_data->commits.size() * RowHeight();
	return (std::max)(0, static_cast<int>(content - m_rcList.Height()));
}

void CWorkspaceDlg::ClampScroll()
{
	const float maxScroll = static_cast<float>(MaxScroll());
	m_scrollTarget = std::clamp(m_scrollTarget, 0.0f, maxScroll);
	m_scroll = std::clamp(m_scroll, 0.0f, maxScroll);
}

void CWorkspaceDlg::StartAnimation()
{
	if (m_bTimer || !GetSafeHwnd())
		return;
	SetTimer(ANIM_TIMER, 16, nullptr);
	m_bTimer = true;
}

bool CWorkspaceDlg::NeedsAnimation() const
{
	const ULONGLONG now = GetTickCount64();
	if (std::fabs(m_scrollTarget - m_scroll) > 0.5f)
		return true;
	if (m_bReloading || m_state == State::Loading)
		return true;
	if (!m_toast.IsEmpty() && now - m_toastAt < 4200)
		return true;
	if (m_bSaving || (m_bSaveOpen && m_bDiffLoading))
		return true;
	if (m_bSyncOpen && (m_syncPhase == SyncPhase::Checking || m_syncPhase == SyncPhase::Running))
		return true;
	if (m_bReduceMotion)
		return false;
	if (m_bSyncOpen && (now - m_syncOpenedAt < 320 || now - m_syncPhaseAt < 900))
		return true;
	if (m_bSaveOpen && now - m_saveOpenedAt < 320)
		return true;
	if (m_data && now - m_loadedAt < 4900)
		return true;
	if (now - m_hlAt < 300)
		return true;
	if (m_popAction >= 0 && now - m_popStart < 400)
		return true;
	if (m_copiedAt && now - m_copiedAt < 1700)
		return true;
	if (const Commit* c = SelectedCommit(); c && !c->wip && m_detailCache.find(c->hash) == m_detailCache.end())
		return true;
	return false;
}

void CWorkspaceDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == DETAIL_TIMER)
	{
		KillTimer(DETAIL_TIMER);
		RequestDetails();
		return;
	}
	if (nIDEvent == ANIM_TIMER)
	{
		if (m_bReduceMotion)
			m_scroll = m_scrollTarget;
		else
		{
			m_scroll += (m_scrollTarget - m_scroll) * 0.28f;
			if (std::fabs(m_scrollTarget - m_scroll) <= 0.5f)
				m_scroll = m_scrollTarget;
		}
		UpdateSaveEdits();
		if (!NeedsAnimation())
		{
			KillTimer(ANIM_TIMER);
			m_bTimer = false;
		}
		if (IsWindowVisible() && !IsIconic())
			Invalidate(FALSE);
		return;
	}
	CResizableStandAloneDialog::OnTimer(nIDEvent);
}

// ---- input ----

BOOL CWorkspaceDlg::PreTranslateMessage(MSG* pMsg)
{
	if (m_bSyncOpen && pMsg->message == WM_KEYDOWN)
	{
		switch (pMsg->wParam)
		{
		case VK_ESCAPE:
			CloseSyncPage();
			return TRUE;
		case VK_RETURN:
			SyncPrimaryAction();
			return TRUE;
		case VK_F5:
			if (m_syncPhase != SyncPhase::Running)
				CheckSync();
			return TRUE;
		default:
			break;
		}
		return CResizableStandAloneDialog::PreTranslateMessage(pMsg);
	}
	if (m_bSaveOpen && pMsg->message == WM_KEYDOWN)
	{
		const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		const HWND focus = ::GetFocus();
		const bool inEdit = focus == m_editSubject.GetSafeHwnd() || focus == m_editBody.GetSafeHwnd();
		switch (pMsg->wParam)
		{
		case VK_RETURN:
			if (ctrl)
			{
				SaveChanges(false);
				return TRUE;
			}
			if (focus == m_editSubject.GetSafeHwnd())
			{
				m_editBody.SetFocus();
				return TRUE;
			}
			break;
		case VK_ESCAPE:
			CloseSavePage();
			return TRUE;
		case VK_F5:
			Reload(true);
			return TRUE;
		case 'A':
			if (ctrl && inEdit)
			{
				::SendMessage(focus, EM_SETSEL, 0, -1);
				return TRUE;
			}
			break;
		default:
			break;
		}
		if (!inEdit)
		{
			switch (pMsg->wParam)
			{
			case VK_UP:
				SelectSaveFile(m_saveSel - 1, true);
				return TRUE;
			case VK_DOWN:
				SelectSaveFile(m_saveSel + 1, true);
				return TRUE;
			case VK_SPACE:
				ToggleSaveFile(m_saveSel);
				return TRUE;
			default:
				break;
			}
		}
		return CResizableStandAloneDialog::PreTranslateMessage(pMsg);
	}
	if (pMsg->message == WM_KEYDOWN)
	{
		const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		const int page = (std::max)(1, static_cast<int>(m_rcList.Height() / RowHeight()) - 1);
		switch (pMsg->wParam)
		{
		case VK_ESCAPE:
			if (m_popAction >= 0)
			{
				m_popAction = -1;
				Invalidate(FALSE);
				return TRUE;
			}
			break;
		case VK_UP:
			SelectRow(m_sel - 1, true);
			return TRUE;
		case VK_DOWN:
			SelectRow(m_sel + 1, true);
			return TRUE;
		case VK_PRIOR:
			SelectRow(m_sel - page, true);
			return TRUE;
		case VK_NEXT:
			SelectRow(m_sel + page, true);
			return TRUE;
		case VK_HOME:
			SelectRow(0, true);
			return TRUE;
		case VK_END:
			if (m_data)
				SelectRow(static_cast<int>(m_data->commits.size()) - 1, true);
			return TRUE;
		case VK_F5:
			if (m_state == State::NotRepo)
				OpenRepo(m_sRepo);
			else
				Reload(true);
			return TRUE;
		case VK_RETURN:
			ShowCommitChanges();
			return TRUE;
		case 'O':
			if (ctrl)
			{
				BrowseForRepo();
				return TRUE;
			}
			break;
		case 'C':
			if (ctrl)
			{
				CopySelectedHash();
				return TRUE;
			}
			break;
		}
	}
	return CResizableStandAloneDialog::PreTranslateMessage(pMsg);
}

void CWorkspaceDlg::AddHit(const CRect& rc, HitKind kind, int index)
{
	if (rc.IsRectEmpty())
		return;
	m_hits.push_back({ rc, kind, index });
}

const CWorkspaceDlg::Hit* CWorkspaceDlg::HitTest(CPoint pt) const
{
	for (auto it = m_hits.rbegin(); it != m_hits.rend(); ++it)
	{
		if (it->rc.PtInRect(pt))
			return &*it;
	}
	return nullptr;
}

bool CWorkspaceDlg::IsHot(HitKind kind, int index) const
{
	return m_hot.kind == kind && (index < 0 || m_hot.index == index);
}

float CWorkspaceDlg::ThumbHeight() const
{
	if (!m_data || m_data->commits.empty())
		return 0.0f;
	const float track = static_cast<float>(m_rcScrollbar.Height());
	const float content = m_data->commits.size() * RowHeight();
	return (std::max)(S(36.0f), track * m_rcList.Height() / (std::max)(content, 1.0f));
}

void CWorkspaceDlg::OnMouseMove(UINT nFlags, CPoint point)
{
	if (!m_bTracking)
	{
		TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, GetSafeHwnd(), 0 };
		m_bTracking = !!TrackMouseEvent(&tme);
	}

	if (m_bDraggingThumb)
	{
		const float range = m_rcScrollbar.Height() - ThumbHeight();
		if (range > 0.0f)
		{
			m_scrollTarget = m_dragStartScroll + (point.y - m_dragStartY) * MaxScroll() / range;
			ClampScroll();
			m_scroll = m_scrollTarget;
			Invalidate(FALSE);
		}
		return;
	}

	Hit hot;
	if (const Hit* hit = HitTest(point))
		hot = *hit;
	if (hot.kind != m_hot.kind || hot.index != m_hot.index)
	{
		m_hot = hot;
		Invalidate(FALSE);
	}
	CResizableStandAloneDialog::OnMouseMove(nFlags, point);
}

void CWorkspaceDlg::OnMouseLeave()
{
	m_bTracking = false;
	if (m_hot.kind != HitKind::None)
	{
		m_hot = Hit();
		Invalidate(FALSE);
	}
	CResizableStandAloneDialog::OnMouseLeave();
}

void CWorkspaceDlg::OnLButtonDown(UINT nFlags, CPoint point)
{
	const Hit* hit = HitTest(point);
	if (hit && m_popAction < 0)
	{
		switch (hit->kind)
		{
		case HitKind::ScrollThumb:
			m_bDraggingThumb = true;
			m_dragStartY = point.y;
			m_dragStartScroll = m_scrollTarget;
			SetCapture();
			return;
		case HitKind::ScrollTrack:
		{
			const float pageSize = static_cast<float>(m_rcList.Height()) - RowHeight();
			const float thumbTop = m_rcScrollbar.top + (m_rcScrollbar.Height() - ThumbHeight()) * (MaxScroll() > 0 ? m_scroll / MaxScroll() : 0.0f);
			m_scrollTarget += point.y < thumbTop ? -pageSize : pageSize;
			ClampScroll();
			StartAnimation();
			return;
		}
		case HitKind::Row:
		{
			const ULONGLONG now = GetTickCount64();
			const bool doubleClick = hit->index == m_lastClickRow && now - m_lastClickTime < GetDoubleClickTime();
			m_lastClickRow = hit->index;
			m_lastClickTime = now;
			SelectRow(hit->index, false);
			if (doubleClick)
			{
				m_lastClickRow = -1;
				ShowCommitChanges();
			}
			return;
		}
		default:
			break;
		}
	}
	CResizableStandAloneDialog::OnLButtonDown(nFlags, point);
}

void CWorkspaceDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
	if (m_bDraggingThumb)
	{
		m_bDraggingThumb = false;
		ReleaseCapture();
		return;
	}

	const Hit* pHit = HitTest(point);
	const Hit hit = pHit ? *pHit : Hit();
	if (m_popAction >= 0)
	{
		switch (hit.kind)
		{
		case HitKind::Popover:
			return;
		case HitKind::PopClose:
			m_popAction = -1;
			Invalidate(FALSE);
			return;
		case HitKind::PopWatch:
			RunProc(L"learngit", m_sRepo, L"/topic:" + CString(actions[m_popAction].key), false);
			m_popAction = -1;
			Invalidate(FALSE);
			return;
		case HitKind::PopDo:
			DoAction(m_popAction);
			return;
		case HitKind::Help:
			ShowHelp(hit.index);
			return;
		default:
			m_popAction = -1; // a click outside closes the explanation
			Invalidate(FALSE);
			return;
		}
	}

	switch (hit.kind)
	{
	case HitKind::Repo:
		if (hit.index >= 0 && hit.index < static_cast<int>(m_recent.size()))
		{
			const CString repo = m_recent[hit.index];
			if (repo.CompareNoCase(m_sRepo) != 0 || m_state != State::Ready)
				OpenRepo(repo);
		}
		break;
	case HitKind::OpenFolder:
		BrowseForRepo();
		break;
	case HitKind::Learn:
		RunProc(L"learngit", m_sRepo, CString(), false);
		break;
	case HitKind::ClassicLog:
		if (!m_sRepo.IsEmpty() && m_state == State::Ready)
			RunProc(L"log", m_sRepo);
		break;
	case HitKind::Settings:
		RunProc(L"settings", CString(), CString(), false);
		break;
	case HitKind::Refresh:
		if (m_state == State::NotRepo || m_state == State::Error)
			OpenRepo(m_sRepo);
		else
			Reload(true);
		break;
	case HitKind::Action:
		DoAction(hit.index);
		break;
	case HitKind::Help:
		ShowHelp(hit.index);
		break;
	case HitKind::File:
		OpenFileDiff(hit.index);
		break;
	case HitKind::CreateRepo:
		RunProc(L"repocreate", m_sRepo);
		break;
	case HitKind::Clone:
		RunProc(L"clone", CString(), CString(), false);
		break;
	case HitKind::CopyHash:
		CopySelectedHash();
		break;
	case HitKind::ActivityBar:
		JumpToWeek(hit.index);
		break;
	case HitKind::FileDiff:
		OpenFileDiff(hit.index);
		break;
	case HitKind::FileUndo:
		UndoFile(hit.index);
		break;
	case HitKind::FileMore:
	{
		CPoint screen = point;
		ClientToScreen(&screen);
		ShowFileMenu(hit.index, screen);
		break;
	}
	case HitKind::CommitAction:
		switch (hit.index)
		{
		case CB_VIEW:
			ShowCommitChanges();
			break;
		case CB_REVERT:
			RevertCommit();
			break;
		case CB_RESET:
			ResetToCommit();
			break;
		case CB_UNDOALL:
			RunProc(L"revert", m_sRepo);
			break;
		case CB_MORE:
		{
			CPoint screen = point;
			ClientToScreen(&screen);
			ShowCommitMenu(screen);
			break;
		}
		default:
			break;
		}
		break;
	case HitKind::SyBack:
		CloseSyncPage();
		break;
	case HitKind::SyAdvanced:
	{
		const bool push = m_bSyncPush;
		CloseSyncPage();
		RunProc(push ? L"push" : L"pull", m_sRepo);
		break;
	}
	case HitKind::SyGo:
		SyncPrimaryAction();
		break;
	case HitKind::SyRetry:
		CheckSync();
		break;
	case HitKind::SySwitch:
		OpenSyncPage(!m_bSyncPush);
		break;
	case HitKind::SySettings:
		CloseSyncPage();
		RunProc(L"settings", m_sRepo, L"/page:gitremote");
		break;
	case HitKind::SyRow:
		break;
	case HitKind::SvBack:
		CloseSavePage();
		break;
	case HitKind::SvAdvanced:
		CloseSavePage();
		RunProc(L"commit", m_sRepo);
		break;
	case HitKind::SvFile:
		SetFocus();
		SelectSaveFile(hit.index, false);
		break;
	case HitKind::SvCheck:
		ToggleSaveFile(hit.index);
		break;
	case HitKind::SvCheckAll:
		ToggleAllSaveFiles();
		break;
	case HitKind::SvSave:
		SaveChanges(false);
		break;
	case HitKind::SvSavePush:
		SaveChanges(true);
		break;
	case HitKind::SvOpenDiff:
		SaveFileAction(hit.index < 0 ? m_saveSel : hit.index, false);
		break;
	case HitKind::SvUndo:
		SaveFileAction(hit.index, true);
		break;
	default:
		break;
	}
	CResizableStandAloneDialog::OnLButtonUp(nFlags, point);
}

void CWorkspaceDlg::OnContextMenu(CWnd* /*pWnd*/, CPoint point)
{
	if (m_bSyncOpen)
		return;
	if (m_bSaveOpen)
	{
		int index = -1;
		if (point.x == -1 && point.y == -1)
		{
			index = m_saveSel;
			point = CPoint(m_rcSaveRows.left + SI(80), m_rcSaveRows.top + SI(22));
			ClientToScreen(&point);
		}
		else
		{
			CPoint client = point;
			ScreenToClient(&client);
			if (const Hit* pHit = HitTest(client); pHit && (pHit->kind == HitKind::SvFile || pHit->kind == HitKind::SvCheck || pHit->kind == HitKind::SvUndo || (pHit->kind == HitKind::SvOpenDiff && pHit->index >= 0)))
				index = pHit->index;
		}
		if (index >= 0)
		{
			SelectSaveFile(index, false);
			ShowSaveFileMenu(index, point);
		}
		return;
	}
	CPoint client = point;
	Hit hit;
	if (point.x == -1 && point.y == -1)
	{
		if (m_sel < 0)
			return;
		hit.kind = HitKind::Row;
		hit.index = m_sel;
		client = CPoint(m_rcList.left + SI(60), m_rcList.top + static_cast<int>(m_sel * RowHeight() - m_scroll + RowHeight() / 2));
		point = client;
		ClientToScreen(&point);
	}
	else
	{
		ScreenToClient(&client);
		if (const Hit* pHit = HitTest(client))
			hit = *pHit;
	}

	enum { ID_EXPLORER = 1, ID_REMOVE };
	CMenu menu;
	if (!menu.CreatePopupMenu())
		return;

	if (m_popAction >= 0)
		return;
	if (hit.kind == HitKind::Row)
	{
		SelectRow(hit.index, false);
		ShowCommitMenu(point);
	}
	else if (hit.kind == HitKind::File || hit.kind == HitKind::FileDiff || hit.kind == HitKind::FileUndo || hit.kind == HitKind::FileMore)
		ShowFileMenu(hit.index, point);
	else if (hit.kind == HitKind::Repo && hit.index >= 0 && hit.index < static_cast<int>(m_recent.size()))
	{
		menu.AppendMenu(MF_STRING, ID_EXPLORER, LoadStr(IDS_WS_MENU_EXPLORER));
		menu.AppendMenu(MF_STRING, ID_REMOVE, LoadStr(IDS_WS_MENU_REMOVE));
		const int cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_RIGHTBUTTON, point.x, point.y, this);
		const CString repo = m_recent[hit.index];
		if (cmd == ID_EXPLORER)
			ShellExecute(GetSafeHwnd(), L"open", repo, nullptr, nullptr, SW_SHOWNORMAL);
		else if (cmd == ID_REMOVE)
		{
			m_recent.erase(m_recent.begin() + hit.index);
			SaveRecent();
			Invalidate(FALSE);
		}
	}
}

BOOL CWorkspaceDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
	CPoint client = pt;
	ScreenToClient(&client);
	const float steps = static_cast<float>(zDelta) / WHEEL_DELTA;
	if (m_bSyncOpen)
	{
		const float maxScroll = (std::max)(0.0f, m_syncContent - m_rcSyncRows.Height());
		m_syncScroll = std::clamp(m_syncScroll - steps * S(60.0f), 0.0f, maxScroll);
		Invalidate(FALSE);
		return TRUE;
	}
	if (m_bSaveOpen)
	{
		if (m_rcSaveList.PtInRect(client))
		{
			const float maxScroll = (std::max)(0.0f, m_saveListContent - m_rcSaveRows.Height());
			m_saveListScroll = std::clamp(m_saveListScroll - steps * S(88.0f), 0.0f, maxScroll);
			Invalidate(FALSE);
		}
		else if (m_rcSaveDiff.PtInRect(client))
		{
			const float maxScroll = (std::max)(0.0f, m_diffContent - m_rcSaveLines.Height());
			m_diffScroll = std::clamp(m_diffScroll - steps * S(60.0f), 0.0f, maxScroll);
			Invalidate(FALSE);
		}
		return TRUE;
	}
	if (m_popAction >= 0 && m_rcPopover.PtInRect(client))
		return TRUE;
	if (m_rcDetails.PtInRect(client) && m_state == State::Ready)
	{
		const float maxScroll = (std::max)(0.0f, m_detailContentHeight - (m_rcDetails.Height() - S(36.0f)));
		m_detailScroll = std::clamp(m_detailScroll - steps * S(60.0f), 0.0f, maxScroll);
		Invalidate(FALSE);
		return TRUE;
	}
	if (m_rcHistory.PtInRect(client) && m_data)
	{
		m_scrollTarget -= steps * RowHeight() * 3.0f;
		ClampScroll();
		StartAnimation();
		return TRUE;
	}
	return CResizableStandAloneDialog::OnMouseWheel(nFlags, zDelta, pt);
}

BOOL CWorkspaceDlg::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
	if (nHitTest == HTCLIENT)
	{
		switch (m_hot.kind)
		{
		case HitKind::None:
		case HitKind::Row:
		case HitKind::Popover:
		case HitKind::ScrollTrack:
		case HitKind::ScrollThumb:
			break;
		default:
			SetCursor(::LoadCursor(nullptr, IDC_HAND));
			return TRUE;
		}
	}
	return CResizableStandAloneDialog::OnSetCursor(pWnd, nHitTest, message);
}

void CWorkspaceDlg::OnActivate(UINT nState, CWnd* pWndOther, BOOL bMinimized)
{
	CResizableStandAloneDialog::OnActivate(nState, pWndOther, bMinimized);
	if (nState == WA_INACTIVE || bMinimized || m_sRepo.IsEmpty() || m_state == State::Loading)
		return;
	const bool stale = m_state == State::Ready && GetTickCount64() - m_lastLoad > 60 * 1000;
	if (!m_bRefreshOnActivate && !stale)
		return;
	m_bRefreshOnActivate = false;
	if (m_state == State::NotRepo)
		OpenRepo(m_sRepo);
	else
		Reload(true);
}

// ---- layout & painting ----

BOOL CWorkspaceDlg::OnEraseBkgnd(CDC* /*pDC*/)
{
	return TRUE;
}

void CWorkspaceDlg::OnSize(UINT nType, int cx, int cy)
{
	CResizableStandAloneDialog::OnSize(nType, cx, cy);
	if (!GetSafeHwnd() || !m_family)
		return;
	const float scale = CDPIAware::Instance().GetDPI(GetSafeHwnd()) / 96.0f;
	if (scale > 0.0f && std::fabs(scale - m_scale) > 0.001f)
	{
		UpdateFonts();
		UpdateEditFont();
	}
	Layout();
	ClampScroll();
	Invalidate(FALSE);
}

void CWorkspaceDlg::Layout()
{
	CRect client;
	GetClientRect(&client);
	m_rcSidebar = client;
	m_rcSidebar.right = client.left + SI(236);

	m_rcMain = client;
	m_rcMain.left = m_rcSidebar.right;
	m_rcMain.DeflateRect(SI(20), SI(18), SI(20), SI(20));

	m_rcHeader = m_rcMain;
	m_rcHeader.bottom = m_rcHeader.top + SI(86);

	m_rcActions = m_rcMain;
	m_rcActions.top = m_rcHeader.bottom + SI(10);
	m_rcActions.bottom = m_rcActions.top + SI(46);

	CRect content = m_rcMain;
	content.top = m_rcActions.bottom + SI(18);
	const int detailsWidth = std::clamp(content.Width() * 34 / 100, SI(330), SI(460));
	m_rcHistory = content;
	m_rcHistory.right = content.right - detailsWidth - SI(16);
	m_rcDetails = content;
	m_rcDetails.left = m_rcHistory.right + SI(16);

	m_rcList = m_rcHistory;
	m_rcList.DeflateRect(SI(4), SI(50), SI(4), SI(8));
	m_rcScrollbar = m_rcList;
	m_rcScrollbar.left = m_rcList.right - SI(10);
	m_rcScrollbar.right = m_rcList.right - SI(2);

	LayoutSavePage();
	LayoutSyncPage();
	UpdateSaveEdits();
}

void CWorkspaceDlg::OnPaint()
{
	CPaintDC dc(this);
	CRect rc;
	GetClientRect(&rc);
	if (rc.IsRectEmpty())
		return;

	CDC memDC;
	memDC.CreateCompatibleDC(&dc);
	CBitmap bmp;
	bmp.CreateCompatibleBitmap(&dc, rc.Width(), rc.Height());
	CBitmap* pOld = memDC.SelectObject(&bmp);
	{
		Gdiplus::Graphics g(memDC.GetSafeHdc());
		SetupGraphics(g);
		Render(g, rc);
	}
	dc.BitBlt(0, 0, rc.Width(), rc.Height(), &memDC, 0, 0, SRCCOPY);
	memDC.SelectObject(pOld);
}

float CWorkspaceDlg::DrawSmallButton(Gdiplus::Graphics& g, const Palette& pal, float x, float y, wchar_t glyph, const CString& text, const Color& color, bool hot, int index, HitKind kind, const CRect* clip)
{
	const float h = S(30.0f);
	const float textW = text.IsEmpty() ? 0.0f : MeasureWidth(g, text, m_fontSmallBold.get());
	const float w = S(38.0f) + (text.IsEmpty() ? 0.0f : textW + S(6.0f));
	const RectF rc(x, y, w, h);
	FillRound(g, rc, h / 2.0f, hot ? Soft(color) : pal.card);
	StrokeRound(g, rc, h / 2.0f, hot ? Alpha(color, 200) : pal.border, S(1.0f));
	const float iconX = text.IsEmpty() ? x + (w - S(16.0f)) / 2.0f : x + S(12.0f);
	DrawGlyph(g, glyph, RectF(iconX, y, S(16.0f), h), color, S(12.5f));
	if (!text.IsEmpty())
		DrawLine(g, text, m_fontSmallBold.get(), RectF(x + S(34.0f), y, textW + 1.0f, h), hot ? Deep(color) : pal.text);
	else if (hot)
		SetTooltip(rc, LoadStr(IDS_WS_ACT_MORE));
	CRect hit = ToCRect(rc);
	hit.IntersectRect(hit, clip ? *clip : m_rcDetails);
	AddHit(hit, kind, index);
	return w;
}

void CWorkspaceDlg::SetTooltip(const RectF& anchor, const CString& title, const CString& sub)
{
	m_hasTip = true;
	m_tipAnchor = anchor;
	m_tipTitle = title;
	m_tipSub = sub;
}

void CWorkspaceDlg::DrawOverlays(Gdiplus::Graphics& g, const Palette& pal, const CRect& client)
{
	const RectF bounds = ToRectF(client);

	// tooltip: a small dark bubble under (or above) the thing the mouse is on
	if (m_hasTip && !m_tipTitle.IsEmpty())
	{
		const float pad = S(10.0f);
		const float titleW = MeasureWidth(g, m_tipTitle, m_fontSmallBold.get());
		const float subW = m_tipSub.IsEmpty() ? 0.0f : MeasureWidth(g, m_tipSub, m_fontSmall.get());
		const float w = (std::max)(titleW, subW) + 2 * pad;
		const float h = m_tipSub.IsEmpty() ? S(28.0f) : S(46.0f);
		float tx = m_tipAnchor.X + m_tipAnchor.Width / 2.0f - w / 2.0f;
		tx = std::clamp(tx, bounds.X + S(6.0f), bounds.GetRight() - w - S(6.0f));
		float ty = m_tipAnchor.GetBottom() + S(6.0f);
		if (ty + h > bounds.GetBottom() - S(6.0f))
			ty = m_tipAnchor.Y - h - S(6.0f);
		const RectF tip(tx, ty, w, h);
		const Color back = pal.dark ? Color(0xF2F3F4F6) : Color(0xF21F2937);
		const Color fore = pal.dark ? Color(0xFF1F2937) : Color(0xFFF9FAFB);
		FillRound(g, RectF(tip.X, tip.Y + S(2.0f), tip.Width, tip.Height), S(8.0f), Color(40, 0, 0, 0));
		FillRound(g, tip, S(8.0f), back);
		if (m_tipSub.IsEmpty())
			DrawLine(g, m_tipTitle, m_fontSmallBold.get(), RectF(tip.X + pad, tip.Y, titleW + 1.0f, tip.Height), fore);
		else
		{
			DrawLine(g, m_tipTitle, m_fontSmallBold.get(), RectF(tip.X + pad, tip.Y + S(5.0f), titleW + 1.0f, S(18.0f)), fore);
			DrawLine(g, m_tipSub, m_fontSmall.get(), RectF(tip.X + pad, tip.Y + S(23.0f), subW + 1.0f, S(17.0f)), Alpha(fore, 190));
		}
	}

	// toast: "Done!" message that slides up from the bottom and goes away by itself
	if (!m_toast.IsEmpty())
	{
		const ULONGLONG age = GetTickCount64() - m_toastAt;
		if (age >= 4200)
			m_toast.Empty();
		else
		{
			const float in = m_bReduceMotion ? 1.0f : EaseOutBack(age / 320.0f);
			const float out = age > 3800 ? Clamp01((4200 - age) / 400.0f) : 1.0f;
			const Color color(m_toastError ? colRed : colGreen);
			const float textW = (std::min)(MeasureWidth(g, m_toast, m_fontItemBold.get()), bounds.Width * 0.6f);
			const float w = textW + S(64.0f);
			const float h = S(44.0f);
			// on the Save page the message sits above the text boxes, so it never covers the buttons
			const RectF area = ToRectF(m_bSaveOpen ? m_rcSaveDiff : m_rcMain);
			const float cx = area.X + area.Width / 2.0f;
			const float bottom = m_bSaveOpen ? area.GetBottom() + S(30.0f) : bounds.GetBottom() - S(24.0f);
			const RectF rc(cx - w / 2.0f, bottom - h * in, w, h);
			const int a = static_cast<int>(255 * out);
			FillRound(g, RectF(rc.X, rc.Y + S(3.0f), rc.Width, rc.Height), h / 2.0f, Color(static_cast<BYTE>(50 * out), 0, 0, 0));
			FillRound(g, rc, h / 2.0f, Alpha(pal.card, a));
			StrokeRound(g, rc, h / 2.0f, Alpha(color, a), S(1.5f));
			FillCircle(g, PointF(rc.X + S(24.0f), rc.Y + h / 2.0f), S(11.0f), Alpha(color, a));
			DrawGlyph(g, m_toastError ? 0xE711 : 0xE73E, RectF(rc.X + S(13.0f), rc.Y, S(22.0f), h), Alpha(Color(0xFFFFFFFF), a), S(11.0f));
			DrawLine(g, m_toast, m_fontItemBold.get(), RectF(rc.X + S(44.0f), rc.Y, textW + 1.0f, h), Alpha(pal.text, a));
		}
	}
}

void CWorkspaceDlg::Render(Gdiplus::Graphics& g, const CRect& client)
{
	m_hits.clear();
	m_hasTip = false;
	const Palette pal = GetPalette();
	g.Clear(pal.bg);

	DrawSidebar(g, pal);
	switch (m_state)
	{
	case State::Welcome:
	case State::NotRepo:
	case State::Error:
		DrawWelcome(g, pal, m_rcMain);
		break;
	case State::Loading:
		DrawHeader(g, pal);
		DrawActions(g, pal);
		DrawLoading(g, pal);
		break;
	case State::Ready:
		if (m_bSaveOpen)
		{
			DrawSavePage(g, pal);
			break;
		}
		if (m_bSyncOpen)
		{
			DrawSyncPage(g, pal);
			break;
		}
		DrawHeader(g, pal);
		DrawActions(g, pal);
		DrawHistory(g, pal);
		DrawDetails(g, pal);
		break;
	}
	DrawPopover(g, pal, client);
	DrawOverlays(g, pal, client);
}

void CWorkspaceDlg::DrawGlyph(Gdiplus::Graphics& g, wchar_t glyph, const RectF& rc, const Color& color, float emSize)
{
	if (!m_familyIcons || !glyph)
		return;
	Gdiplus::Font font(m_familyIcons.get(), emSize, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
	Gdiplus::StringFormat fmt;
	fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
	fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
	Gdiplus::SolidBrush brush(color);
	const wchar_t text[2] = { glyph, 0 };
	g.DrawString(text, 1, &font, rc, &fmt, &brush);
}

void CWorkspaceDlg::DrawActionIcon(Gdiplus::Graphics& g, int action, const RectF& rc, const Color& color)
{
	const auto& info = actions[action];
	if (info.custom)
		DrawMiniGraph(g, rc, color, info.custom);
	else
		DrawGlyph(g, info.glyph, rc, color, rc.Height * 0.85f);
}

void CWorkspaceDlg::DrawAvatar(Gdiplus::Graphics& g, const CString& name, const CString& key, const PointF& center, float radius)
{
	const Color color = ColorFor(key);
	const RectF rc(center.X - radius, center.Y - radius, radius * 2.0f, radius * 2.0f);
	Gdiplus::LinearGradientBrush grad(rc, Mix(color, Color(0xFFFFFFFF), 0.2f), Mix(color, Color(0xFF000000), 0.1f), Gdiplus::LinearGradientModeForwardDiagonal);
	g.FillEllipse(&grad, rc);
	Gdiplus::Font font(m_family.get(), radius * 0.82f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
	Gdiplus::StringFormat fmt;
	fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
	fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
	Gdiplus::SolidBrush white(Color(0xFFFFFFFF));
	const CString initials = Initials(name);
	g.DrawString(initials, initials.GetLength(), &font, RectF(rc.X, rc.Y + radius * 0.04f, rc.Width, rc.Height), &fmt, &white);
}

float CWorkspaceDlg::DrawRefPill(Gdiplus::Graphics& g, const Palette& pal, const Ref& ref, float x, float cy, float maxWidth)
{
	Color color;
	CString text = ref.name;
	bool solid = false;
	switch (ref.kind)
	{
	case Ref::Here:
		color = pal.accent;
		text = LoadStr(IDS_WS_HERE);
		solid = true;
		break;
	case Ref::Current:
		color = Color(colGreen);
		solid = true;
		break;
	case Ref::Head:
		color = Color(colRed);
		break;
	case Ref::Local:
		color = Color(colGreen);
		break;
	case Ref::Remote:
		color = Color(colBlue);
		break;
	case Ref::Tag:
	default:
		color = Color(colAmber);
		break;
	}
	const float h = S(20.0f);
	const float pad = S(8.0f);
	const float icon = ref.kind == Ref::Here ? S(9.0f) : (ref.kind == Ref::Tag ? S(12.0f) : 0.0f);
	const float cloud = ref.synced ? S(16.0f) : 0.0f;
	const float textWidth = (std::min)(MeasureWidth(g, text, m_fontPill.get()), maxWidth - 2 * pad - icon - cloud);
	const RectF rc(x, cy - h / 2.0f, textWidth + 2 * pad + icon + cloud, h);
	if (solid)
	{
		Gdiplus::LinearGradientBrush grad(rc, Mix(color, Color(0xFFFFFFFF), 0.12f), color, Gdiplus::LinearGradientModeHorizontal);
		Gdiplus::GraphicsPath path;
		AddRoundRect(path, rc, h / 2.0f);
		g.FillPath(&grad, &path);
	}
	else
		FillRound(g, rc, h / 2.0f, Soft(color));
	const Color textColor = solid ? Color(0xFFFFFFFF) : Deep(color);
	if (ref.kind == Ref::Here)
		FillCircle(g, PointF(rc.X + pad + S(3.0f), cy), S(3.0f), textColor);
	else if (ref.kind == Ref::Tag)
		DrawGlyph(g, 0xE8EC, RectF(rc.X + pad - S(2.0f), cy - S(7.0f), S(13.0f), S(14.0f)), textColor, S(10.0f));
	DrawLine(g, text, m_fontPill.get(), RectF(rc.X + pad + icon, rc.Y, textWidth + 1.0f, h), textColor);
	if (ref.synced)
		DrawGlyph(g, 0xE753, RectF(rc.X + pad + icon + textWidth + S(2.0f), cy - S(7.0f), S(14.0f), S(14.0f)), textColor, S(11.0f));
	return rc.Width;
}

float CWorkspaceDlg::DrawChip(Gdiplus::Graphics& g, float x, float cy, wchar_t glyph, int custom, const CString& text, const Color& color)
{
	const float h = S(28.0f);
	const float pad = S(11.0f);
	const float icon = S(15.0f);
	const float textWidth = MeasureWidth(g, text, m_fontSmallBold.get());
	const RectF rc(x, cy - h / 2.0f, pad + icon + S(6.0f) + textWidth + pad, h);
	FillRound(g, rc, h / 2.0f, Soft(color));
	const Color deep = Deep(color);
	const RectF iconRc(rc.X + pad, cy - icon / 2.0f, icon, icon);
	if (custom)
		DrawMiniGraph(g, iconRc, deep, custom);
	else
		DrawGlyph(g, glyph, iconRc, deep, S(13.0f));
	DrawLine(g, text, m_fontSmallBold.get(), RectF(iconRc.GetRight() + S(6.0f), rc.Y, textWidth + 1.0f, h), deep);
	return rc.Width;
}

void CWorkspaceDlg::DrawButton(Gdiplus::Graphics& g, const Palette& pal, const CRect& rc, const CString& text, bool primary, bool hot, const Color* fill)
{
	const RectF r = ToRectF(rc);
	const float radius = r.Height / 2.0f;
	if (primary)
	{
		const Color base = fill ? *fill : pal.accent;
		const Color top = hot ? Mix(base, Color(0xFFFFFFFF), 0.18f) : Mix(base, Color(0xFFFFFFFF), 0.08f);
		Gdiplus::LinearGradientBrush grad(r, top, base, Gdiplus::LinearGradientModeVertical);
		Gdiplus::GraphicsPath path;
		AddRoundRect(path, r, radius);
		g.FillPath(&grad, &path);
		DrawLine(g, text, m_fontButton.get(), r, Color(0xFFFFFFFF), Gdiplus::StringAlignmentCenter);
	}
	else
	{
		FillRound(g, r, radius, hot ? pal.hover : pal.card);
		StrokeRound(g, r, radius, hot ? Alpha(pal.text, 90) : pal.border, S(1.0f));
		DrawLine(g, text, m_fontButton.get(), r, pal.text, Gdiplus::StringAlignmentCenter);
	}
}

void CWorkspaceDlg::DrawSidebar(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF sb = ToRectF(m_rcSidebar);
	{
		Gdiplus::SolidBrush brush(pal.sidebar);
		g.FillRectangle(&brush, sb);
		Gdiplus::Pen pen(pal.border, S(1.0f));
		g.DrawLine(&pen, sb.GetRight() - 0.5f, sb.Y, sb.GetRight() - 0.5f, sb.GetBottom());
	}

	// brand
	const float left = sb.X + S(18.0f);
	float y = sb.Y + S(20.0f);
	const RectF logo(left, y, S(40.0f), S(40.0f));
	{
		Gdiplus::LinearGradientBrush grad(logo, Color(0xFF6366F1), Color(0xFF06B6D4), Gdiplus::LinearGradientModeForwardDiagonal);
		Gdiplus::GraphicsPath path;
		AddRoundRect(path, logo, S(12.0f));
		g.FillPath(&grad, &path);
		DrawMiniGraph(g, RectF(logo.X + S(9.0f), logo.Y + S(8.0f), S(22.0f), S(24.0f)), Color(0xFFFFFFFF), 2);
	}
	DrawLine(g, L"TortoiseGit", m_fontBrand.get(), RectF(logo.GetRight() + S(12.0f), y - S(1.0f), sb.Width - S(90.0f), S(24.0f)), pal.text);
	DrawLine(g, LoadStr(IDS_WS_TITLE), m_fontSmall.get(), RectF(logo.GetRight() + S(12.0f), y + S(21.0f), sb.Width - S(90.0f), S(18.0f)), pal.muted);
	y += S(70.0f);

	CString section = LoadStr(IDS_WS_REPOS);
	section.MakeUpper();
	DrawLine(g, section, m_fontSection.get(), RectF(left + S(2.0f), y, sb.Width - S(40.0f), S(18.0f)), pal.muted);
	y += S(26.0f);

	const float itemX = sb.X + S(10.0f);
	const float itemW = sb.Width - S(20.0f);
	const float bottomItems = sb.GetBottom() - S(16.0f) - 3 * S(40.0f);
	const float listLimit = bottomItems - S(56.0f);

	for (int i = 0; i < static_cast<int>(m_recent.size()); ++i)
	{
		if (y + S(50.0f) > listLimit)
			break;
		const RectF item(itemX, y, itemW, S(50.0f));
		const bool current = m_recent[i].CompareNoCase(m_sRepo) == 0;
		const bool hot = IsHot(HitKind::Repo, i);
		if (current)
		{
			FillRound(g, item, S(12.0f), pal.card);
			StrokeRound(g, item, S(12.0f), pal.border, S(1.0f));
			FillRound(g, RectF(item.X + S(3.0f), item.Y + S(14.0f), S(3.5f), item.Height - S(28.0f)), S(2.0f), pal.accent);
		}
		else if (hot)
			FillRound(g, item, S(12.0f), pal.hover);

		const CString name = RepoName(m_recent[i]);
		const Color color = ColorFor(m_recent[i]);
		const RectF badge(item.X + S(12.0f), item.Y + S(10.0f), S(30.0f), S(30.0f));
		{
			Gdiplus::LinearGradientBrush grad(badge, Mix(color, Color(0xFFFFFFFF), 0.15f), color, Gdiplus::LinearGradientModeForwardDiagonal);
			Gdiplus::GraphicsPath path;
			AddRoundRect(path, badge, S(9.0f));
			g.FillPath(&grad, &path);
			CString letter = name.Left(1);
			letter.MakeUpper();
			DrawLine(g, letter, m_fontItemBold.get(), badge, Color(0xFFFFFFFF), Gdiplus::StringAlignmentCenter);
		}
		const float textX = badge.GetRight() + S(10.0f);
		const float textW = item.GetRight() - textX - S(8.0f);
		DrawLine(g, name, current ? m_fontItemBold.get() : m_fontItem.get(), RectF(textX, item.Y + S(6.0f), textW, S(20.0f)), pal.text);
		DrawLine(g, ParentDir(m_recent[i]), m_fontSmall.get(), RectF(textX, item.Y + S(25.0f), textW, S(18.0f)), pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringTrimmingEllipsisPath);
		AddHit(ToCRect(item), HitKind::Repo, i);
		y += S(54.0f);
	}

	// open another folder
	{
		const RectF item(itemX, y + S(2.0f), itemW, S(42.0f));
		const bool hot = IsHot(HitKind::OpenFolder);
		if (hot)
			FillRound(g, item, S(12.0f), pal.hover);
		const RectF plus(item.X + S(12.0f), item.Y + S(6.0f), S(30.0f), S(30.0f));
		Gdiplus::Pen pen(Alpha(pal.accent, 160), S(1.5f));
		pen.SetDashStyle(Gdiplus::DashStyleDash);
		Gdiplus::GraphicsPath path;
		AddRoundRect(path, plus, S(9.0f));
		g.DrawPath(&pen, &path);
		DrawGlyph(g, 0xE710, plus, pal.accent, S(13.0f));
		DrawLine(g, LoadStr(IDS_WS_OPENFOLDER), m_fontItemBold.get(), RectF(plus.GetRight() + S(10.0f), item.Y, item.Width - S(60.0f), item.Height), pal.accent);
		AddHit(ToCRect(item), HitKind::OpenFolder);
	}

	// bottom links
	struct Link { HitKind kind; wchar_t glyph; UINT text; };
	const Link links[] = {
		{ HitKind::Learn, 0xE7BE, IDS_WS_LEARN },
		{ HitKind::ClassicLog, 0xE81C, IDS_WS_CLASSICLOG },
		{ HitKind::Settings, 0xE713, IDS_WS_SETTINGS },
	};
	{
		Gdiplus::Pen pen(pal.border, S(1.0f));
		g.DrawLine(&pen, itemX + S(8.0f), bottomItems - S(8.0f), itemX + itemW - S(8.0f), bottomItems - S(8.0f));
	}
	float by = bottomItems;
	for (const auto& link : links)
	{
		const RectF item(itemX, by, itemW, S(38.0f));
		if (IsHot(link.kind))
			FillRound(g, item, S(10.0f), pal.hover);
		const Color iconColor = link.kind == HitKind::Learn ? Color(colViolet) : pal.muted;
		DrawGlyph(g, link.glyph, RectF(item.X + S(12.0f), item.Y, S(30.0f), item.Height), iconColor, S(15.0f));
		DrawLine(g, LoadStr(link.text), link.kind == HitKind::Learn ? m_fontItemBold.get() : m_fontItem.get(), RectF(item.X + S(52.0f), item.Y, item.Width - S(60.0f), item.Height), pal.text);
		AddHit(ToCRect(item), link.kind);
		by += S(40.0f);
	}
}

void CWorkspaceDlg::DrawHeader(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF h = ToRectF(m_rcHeader);
	const bool ready = m_state == State::Ready && m_data;

	// statistics tiles on the right
	float right = h.GetRight();
	{
		const float size = S(40.0f);
		const RectF btn(right - size, h.Y + (h.Height - size) / 2.0f, size, size);
		const bool hot = IsHot(HitKind::Refresh);
		FillCircle(g, PointF(btn.X + size / 2, btn.Y + size / 2), size / 2, hot ? pal.hover : pal.card);
		StrokeCircle(g, PointF(btn.X + size / 2, btn.Y + size / 2), size / 2 - S(0.5f), pal.border, S(1.0f));
		const PointF center(btn.X + size / 2, btn.Y + size / 2);
		if (m_bReloading && !m_bReduceMotion)
		{
			const float angle = static_cast<float>(GetTickCount64() % 900) / 900.0f * 360.0f;
			g.TranslateTransform(center.X, center.Y);
			g.RotateTransform(angle);
			g.TranslateTransform(-center.X, -center.Y);
		}
		DrawGlyph(g, 0xE72C, btn, m_bReloading ? pal.accent : pal.muted, S(15.0f));
		g.ResetTransform();
		AddHit(ToCRect(btn), HitKind::Refresh);
		right = btn.X - S(12.0f);
	}

	const float tileTop = h.Y + S(6.0f);
	const float tileH = h.Height - S(12.0f);
	const float minNameWidth = S(280.0f);
	if (ready)
	{
		// activity chart
		const float chartW = S(176.0f);
		if (right - chartW - S(3 * 104.0f) > h.X + minNameWidth)
		{
			const RectF tile(right - chartW, tileTop, chartW, tileH);
			FillRound(g, tile, S(14.0f), pal.card);
			StrokeRound(g, tile, S(14.0f), pal.border, S(1.0f));
			DrawLine(g, LoadStr(IDS_WS_ACTIVITY), m_fontSmall.get(), RectF(tile.X + S(12.0f), tile.Y + S(6.0f), tile.Width - S(24.0f), S(18.0f)), pal.muted);
			int maxCount = 1;
			for (int count : m_data->activity)
				maxCount = (std::max)(maxCount, count);
			const float barsX = tile.X + S(12.0f);
			const float barsW = tile.Width - S(24.0f);
			const float slot = barsW / 12.0f;
			const float barsBottom = tile.GetBottom() - S(10.0f);
			const float barsH = tileH - S(36.0f);
			const float grow = m_bReduceMotion ? 1.0f : Ease((GetTickCount64() - m_loadedAt) / 700.0f);
			const bool anyHot = IsHot(HitKind::ActivityBar);
			for (int i = 0; i < 12; ++i)
			{
				const float value = static_cast<float>(m_data->activity[i]) / maxCount;
				const float bh = (std::max)(S(3.0f), barsH * value * grow);
				const bool hot = IsHot(HitKind::ActivityBar, i);
				const float widen = hot ? slot * 0.08f : 0.0f;
				const RectF bar(barsX + i * slot + slot * 0.18f - widen, barsBottom - bh - (hot ? S(2.0f) : 0.0f), slot * 0.64f + 2 * widen, bh + (hot ? S(2.0f) : 0.0f));
				Color c = i == 11 ? pal.accent : Alpha(pal.accent, 110 + i * 10);
				if (anyHot)
					c = hot ? pal.accent : Alpha(pal.accent, 70);
				FillRound(g, bar, S(2.5f), c);

				const RectF slotRc(barsX + i * slot, tile.Y + S(4.0f), slot, tile.Height - S(8.0f));
				AddHit(ToCRect(slotRc), HitKind::ActivityBar, i);
				if (hot)
				{
					// "12 commits" / "week of 3 Nov"
					const int count = m_data->activity[i];
					const CString title = count == 1 ? LoadStr(IDS_WS_ONECOMMIT) : FormatStr(IDS_WS_NCOMMITS, count);
					const __time64_t weekStart = m_data->statsTime - static_cast<__time64_t>(12 - i) * 7 * 86400;
					SYSTEMTIME utc{};
					SYSTEMTIME st{};
					FILETIME ft{};
					ULARGE_INTEGER uli;
					uli.QuadPart = static_cast<ULONGLONG>(weekStart) * 10000000ULL + 116444736000000000ULL;
					ft.dwLowDateTime = uli.LowPart;
					ft.dwHighDateTime = uli.HighPart;
					FileTimeToSystemTime(&ft, &utc);
					if (!SystemTimeToTzSpecificLocalTime(nullptr, &utc, &st))
						st = utc;
					wchar_t date[80]{};
					GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"d MMM", date, _countof(date), nullptr);
					CString sub;
					sub.Format(LoadStr(IDS_WS_WEEKOF), date);
					SetTooltip(RectF(bar.X, tile.Y, bar.Width, tile.Height), title, sub);
				}
			}
			right = tile.X - S(10.0f);
		}

		struct Stat { int value; UINT label; };
		const Stat stats[] = {
			{ m_data->people, IDS_WS_PEOPLE },
			{ m_data->branchCount, IDS_WS_BRANCHES },
			{ m_data->totalCommits >= 0 ? m_data->totalCommits : static_cast<int>(m_data->commits.size()), IDS_WS_COMMITS },
		};
		for (const auto& stat : stats)
		{
			const float w = S(96.0f);
			if (right - w < h.X + minNameWidth)
				break;
			const RectF tile(right - w, tileTop, w, tileH);
			FillRound(g, tile, S(14.0f), pal.card);
			StrokeRound(g, tile, S(14.0f), pal.border, S(1.0f));
			DrawLine(g, FormatNumber(stat.value), m_fontStat.get(), RectF(tile.X + S(12.0f), tile.Y + S(10.0f), tile.Width - S(20.0f), S(28.0f)), pal.text);
			DrawLine(g, LoadStr(stat.label), m_fontSmall.get(), RectF(tile.X + S(12.0f), tile.Y + S(40.0f), tile.Width - S(20.0f), S(18.0f)), pal.muted);
			right = tile.X - S(10.0f);
		}
	}

	// repository name and status chips
	DrawLine(g, RepoName(m_sRepo), m_fontRepoTitle.get(), RectF(h.X, h.Y, right - h.X, S(38.0f)), pal.text);
	const float cy = h.Y + S(58.0f);
	float x = h.X;
	if (ready)
	{
		x += DrawChip(g, x, cy, m_data->detached ? 0xE81C : 0, m_data->detached ? 0 : 1, m_data->branch, Color(colGreen)) + S(8.0f);
		const int changed = static_cast<int>(m_data->wip.size());
		if (changed > 0)
			x += DrawChip(g, x, cy, 0xE70F, 0, FormatStr(IDS_WS_CHANGED, changed), Color(colAmber)) + S(8.0f);
		else
			x += DrawChip(g, x, cy, 0xE73E, 0, LoadStr(IDS_WS_CLEAN), Color(colGreen)) + S(8.0f);
		if (m_data->ahead > 0 && x < right - S(120.0f))
			x += DrawChip(g, x, cy, 0xE898, 0, FormatStr(IDS_WS_AHEAD, m_data->ahead), Color(colBlue)) + S(8.0f);
		if (m_data->behind > 0 && x < right - S(120.0f))
			x += DrawChip(g, x, cy, 0xE896, 0, FormatStr(IDS_WS_BEHIND, m_data->behind), Color(colViolet)) + S(8.0f);
	}
	else
		DrawLine(g, LoadStr(IDS_WS_LOADING), m_fontItem.get(), RectF(h.X, cy - S(12.0f), right - h.X, S(24.0f)), pal.muted);
}

void CWorkspaceDlg::DrawActions(Gdiplus::Graphics& g, const Palette& pal)
{
	m_helpRects.assign(ACTION_COUNT, CRect());
	const RectF area = ToRectF(m_rcActions);
	const float h = area.Height;
	const float help = S(20.0f);
	const bool ready = m_state == State::Ready && m_data;

	std::vector<CString> labels(ACTION_COUNT);
	for (int i = 0; i < ACTION_COUNT; ++i)
		labels[i] = ActionLabel(i);

	// try roomy, then tight, then tighter, then without icons;
	// only hide the labels when even that does not fit (labels are what people read)
	struct Tier { float gap, padL, icon, gapIcon, gapHelp, padR; bool smallFont; };
	static constexpr Tier tiers[] = {
		{ 6.0f, 12.0f, 18.0f, 7.0f, 8.0f, 7.0f, false },
		{ 5.0f, 10.0f, 18.0f, 5.0f, 6.0f, 6.0f, true },
		{ 4.0f, 8.0f, 16.0f, 4.0f, 5.0f, 5.0f, true },
		{ 4.0f, 10.0f, 0.0f, 0.0f, 5.0f, 5.0f, true },
	};
	float gap = 0.0f, padL = 0.0f, icon = 0.0f, gapIcon = 0.0f, gapHelp = 0.0f, padR = 0.0f;
	const Gdiplus::Font* labelFont = m_fontButton.get();
	std::vector<float> labelWidths(ACTION_COUNT);
	bool compact = true;
	for (const auto& tier : tiers)
	{
		gap = S(tier.gap);
		padL = S(tier.padL);
		icon = S(tier.icon);
		gapIcon = S(tier.gapIcon);
		gapHelp = S(tier.gapHelp);
		padR = S(tier.padR);
		labelFont = tier.smallFont ?m_fontSmallBold.get() : m_fontButton.get();
		float total = gap * (ACTION_COUNT - 1);
		for (int i = 0; i < ACTION_COUNT; ++i)
		{
			labelWidths[i] = MeasureWidth(g, labels[i], labelFont);
			total += padL + icon + gapIcon + labelWidths[i] + gapHelp + help + padR;
		}
		compact = total > area.Width;
		if (!compact)
			break;
	}
	if (compact)
	{
		// icons and "?" only
		gap = S(6.0f);
		padL = S(12.0f);
		icon = S(18.0f);
		gapIcon = S(7.0f);
		padR = S(7.0f);
	}

	float x = area.X;
	for (int i = 0; i < ACTION_COUNT; ++i)
	{
		const auto& info = actions[i];
		const Color color(info.color);
		const float w = padL + icon + gapIcon + (compact ? 0.0f : labelWidths[i] + gapHelp) + help + padR;
		const RectF rc(x, area.Y, w, h);
		const bool hot = ready && IsHot(HitKind::Action, i);
		int badge = 0;
		if (ready)
		{
			if (i == ACTION_COMMIT)
				badge = static_cast<int>(m_data->wip.size());
			else if (i == ACTION_PUSH)
				badge = (std::max)(0, m_data->ahead);
			else if (i == ACTION_PULL)
				badge = (std::max)(0, m_data->behind);
		}

		FillRound(g, rc, h / 2.0f, pal.card);
		if (badge > 0)
			FillRound(g, rc, h / 2.0f, Alpha(color, pal.dark ? 40 : 22));
		if (hot)
			FillRound(g, rc, h / 2.0f, Alpha(color, pal.dark ? 34 : 20));
		StrokeRound(g, rc, h / 2.0f, hot || badge > 0 ? Alpha(color, 200) : pal.border, S(hot ? 1.5f : 1.0f));

		const Color iconColor = ready ? color : Alpha(color, 110);
		if (icon > 0.0f)
			DrawActionIcon(g, i, RectF(rc.X + padL, rc.Y + (h - icon) / 2.0f, icon, icon), iconColor);
		if (!compact)
			DrawLine(g, labels[i], labelFont, RectF(rc.X + padL + icon + gapIcon, rc.Y, labelWidths[i] + 1.0f, h), ready ? pal.text : pal.muted);

		// the "?" bubble
		const PointF hc(rc.GetRight() - padR - help / 2.0f, rc.Y + h / 2.0f);
		const bool helpHot = IsHot(HitKind::Help, i) || m_popAction == i;
		FillCircle(g, hc, help / 2.0f, helpHot ? color : Soft(color));
		DrawLine(g, L"?", m_fontSmallBold.get(), RectF(hc.X - help / 2.0f, hc.Y - help / 2.0f, help, help), helpHot ? Color(0xFFFFFFFF) : Deep(color), Gdiplus::StringAlignmentCenter);
		const CRect helpRc(static_cast<int>(hc.X - help / 2.0f - S(4.0f)), static_cast<int>(rc.Y), static_cast<int>(rc.GetRight()), static_cast<int>(rc.GetBottom()));
		m_helpRects[i] = helpRc;

		if (badge > 0)
		{
			const CString text = badge > 99 ? CString(L"99+") : FormatNumber(badge);
			const float bw = (std::max)(S(20.0f), MeasureWidth(g, text, m_fontPill.get()) + S(10.0f));
			const RectF b(rc.GetRight() - bw + S(4.0f), rc.Y - S(7.0f), bw, S(20.0f));
			FillRound(g, b, S(10.0f), pal.bg);
			FillRound(g, RectF(b.X + S(2.0f), b.Y + S(2.0f), b.Width - S(4.0f), b.Height - S(4.0f)), S(8.0f), color);
			DrawLine(g, text, m_fontPill.get(), b, Color(0xFFFFFFFF), Gdiplus::StringAlignmentCenter);
		}

		if (ready)
		{
			AddHit(CRect(static_cast<int>(rc.X), static_cast<int>(rc.Y), helpRc.left, static_cast<int>(rc.GetBottom())), HitKind::Action, i);
			AddHit(helpRc, HitKind::Help, i);
		}
		else
			AddHit(helpRc, HitKind::Help, i);
		x += w + gap;
	}
}

void CWorkspaceDlg::DrawLoading(Gdiplus::Graphics& g, const Palette& pal)
{
	const float t = static_cast<float>(GetTickCount64() % 1400) / 1400.0f;
	auto skeleton = [&](const RectF& r, int i) {
		const float wave = 0.5f + 0.5f * std::sin((t - i * 0.06f) * 2.0f * PI);
		FillRound(g, r, r.Height / 2.0f, Mix(pal.hover, pal.border, wave * 0.6f));
	};

	const RectF hist = ToRectF(m_rcHistory);
	FillRound(g, hist, S(16.0f), pal.card);
	StrokeRound(g, hist, S(16.0f), pal.border, S(1.0f));
	DrawLine(g, LoadStr(IDS_WS_LOADING), m_fontItemBold.get(), RectF(hist.X + S(20.0f), hist.Y + S(12.0f), hist.Width - S(40.0f), S(26.0f)), pal.muted);
	float y = static_cast<float>(m_rcList.top) + S(8.0f);
	for (int i = 0; y < m_rcList.bottom - S(30.0f); ++i, y += RowHeight())
	{
		const float cy = y + RowHeight() / 2.0f;
		const float lane = static_cast<float>((i * 7 / 3) % 3);
		const float x = static_cast<float>(m_rcList.left) + S(24.0f) + lane * S(18.0f);
		const float wave = 0.5f + 0.5f * std::sin((t - i * 0.06f) * 2.0f * PI);
		FillCircle(g, PointF(x, cy), S(6.0f), Mix(pal.hover, pal.border, wave * 0.6f));
		const float w = (hist.Width - S(200.0f)) * (0.45f + 0.35f * std::fabs(std::sin(i * 1.7f)));
		skeleton(RectF(static_cast<float>(m_rcList.left) + S(90.0f), cy - S(6.0f), w, S(12.0f)), i);
		skeleton(RectF(hist.GetRight() - S(100.0f), cy - S(5.0f), S(70.0f), S(10.0f)), i);
	}

	const RectF det = ToRectF(m_rcDetails);
	FillRound(g, det, S(16.0f), pal.card);
	StrokeRound(g, det, S(16.0f), pal.border, S(1.0f));
	FillCircle(g, PointF(det.X + S(42.0f), det.Y + S(42.0f)), S(22.0f), pal.hover);
	skeleton(RectF(det.X + S(76.0f), det.Y + S(28.0f), det.Width * 0.4f, S(12.0f)), 0);
	skeleton(RectF(det.X + S(76.0f), det.Y + S(48.0f), det.Width * 0.25f, S(10.0f)), 1);
	for (int i = 0; i < 6; ++i)
		skeleton(RectF(det.X + S(20.0f), det.Y + S(96.0f) + i * S(26.0f), (det.Width - S(40.0f)) * (i % 2 ? 0.7f : 0.9f), S(11.0f)), i + 2);
}

void CWorkspaceDlg::DrawWelcome(Gdiplus::Graphics& g, const Palette& pal, const CRect& area)
{
	const RectF a = ToRectF(area);
	const float width = (std::min)(a.Width - S(40.0f), S(560.0f));
	const float cx = a.X + a.Width / 2.0f;
	float y = a.Y + a.Height * 0.2f;

	// a small friendly illustration: a history with a branch
	{
		const float w = S(220.0f);
		const float x0 = cx - w / 2.0f;
		const float yLine = y + S(40.0f);
		Gdiplus::Pen pen(Color(colBlue), S(4.0f));
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		g.DrawLine(&pen, x0, yLine, x0 + w, yLine);
		Gdiplus::Pen branch(Color(colViolet), S(4.0f));
		branch.SetStartCap(Gdiplus::LineCapRound);
		branch.SetEndCap(Gdiplus::LineCapRound);
		g.DrawBezier(&branch, x0 + w * 0.25f, yLine, x0 + w * 0.4f, yLine, x0 + w * 0.35f, yLine - S(34.0f), x0 + w * 0.5f, yLine - S(34.0f));
		g.DrawBezier(&branch, x0 + w * 0.5f, yLine - S(34.0f), x0 + w * 0.65f, yLine - S(34.0f), x0 + w * 0.6f, yLine, x0 + w * 0.78f, yLine);
		const float dots[] = { 0.0f, 0.25f, 0.55f, 0.78f, 1.0f };
		for (float d : dots)
		{
			FillCircle(g, PointF(x0 + w * d, yLine), S(9.0f), pal.bg);
			FillCircle(g, PointF(x0 + w * d, yLine), S(7.0f), Color(colBlue));
		}
		FillCircle(g, PointF(x0 + w * 0.5f, yLine - S(34.0f)), S(9.0f), pal.bg);
		FillCircle(g, PointF(x0 + w * 0.5f, yLine - S(34.0f)), S(7.0f), Color(colViolet));
		y += S(84.0f);
	}

	UINT titleId = IDS_WS_WELCOME_TITLE;
	CString text = LoadStr(IDS_WS_WELCOME_TEXT);
	if (m_state == State::NotRepo)
	{
		titleId = IDS_WS_NOTAREPO;
		text = LoadStr(IDS_WS_NOTAREPO_TEXT) + L"\n\n" + m_sRepo;
	}
	else if (m_state == State::Error)
	{
		titleId = IDS_WS_ERROR;
		text = m_sErrorText;
	}
	const float titleH = DrawWrapped(g, LoadStr(titleId), m_fontWelcome.get(), cx - width / 2.0f, y, width, pal.text, Gdiplus::StringAlignmentCenter);
	y += titleH + S(10.0f);
	y += DrawWrapped(g, text, m_fontBody.get(), cx - width / 2.0f, y, width, pal.muted, Gdiplus::StringAlignmentCenter) + S(26.0f);

	struct Btn { UINT text; HitKind kind; bool primary; };
	std::vector<Btn> buttons;
	if (m_state == State::NotRepo)
	{
		buttons.push_back({ IDS_WS_CREATEREPO, HitKind::CreateRepo, true });
		buttons.push_back({ IDS_WS_OPENFOLDER, HitKind::OpenFolder, false });
	}
	else if (m_state == State::Error)
	{
		buttons.push_back({ IDS_WS_REFRESH, HitKind::Refresh, true });
		buttons.push_back({ IDS_WS_OPENFOLDER, HitKind::OpenFolder, false });
	}
	else
	{
		buttons.push_back({ IDS_WS_OPENFOLDER, HitKind::OpenFolder, true });
		buttons.push_back({ IDS_WS_CLONE, HitKind::Clone, false });
	}
	std::vector<float> widths;
	float total = 0.0f;
	for (const auto& b : buttons)
	{
		widths.push_back(MeasureWidth(g, LoadStr(b.text), m_fontButton.get()) + S(48.0f));
		total += widths.back();
	}
	total += S(12.0f) * (buttons.size() - 1);
	float x = cx - total / 2.0f;
	for (size_t i = 0; i < buttons.size(); ++i)
	{
		const CRect rc(static_cast<int>(x), static_cast<int>(y), static_cast<int>(x + widths[i]), static_cast<int>(y + S(44.0f)));
		DrawButton(g, pal, rc, LoadStr(buttons[i].text), buttons[i].primary, IsHot(buttons[i].kind));
		AddHit(rc, buttons[i].kind);
		x += widths[i] + S(12.0f);
	}
}

void CWorkspaceDlg::DrawHistory(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF card = ToRectF(m_rcHistory);
	FillRound(g, card, S(16.0f), pal.card);
	StrokeRound(g, card, S(16.0f), pal.border, S(1.0f));

	const auto& commits = m_data->commits;
	const int n = static_cast<int>(commits.size());
	int realCommits = n;
	if (n > 0 && commits[0].wip)
		--realCommits;

	DrawGlyph(g, 0xE81C, RectF(card.X + S(16.0f), card.Y + S(12.0f), S(22.0f), S(26.0f)), pal.accent, S(15.0f));
	DrawLine(g, LoadStr(IDS_WS_HISTORY), m_fontDetailTitle.get(), RectF(card.X + S(44.0f), card.Y + S(12.0f), S(200.0f), S(26.0f)), pal.text);
	const CString info = m_data->truncated ? FormatStr(IDS_WS_SHOWING, realCommits) : FormatNumber(realCommits) + L" " + LoadStr(IDS_WS_COMMITS);
	DrawLine(g, info, m_fontSmall.get(), RectF(card.X + S(200.0f), card.Y + S(12.0f), card.Width - S(220.0f), S(26.0f)), pal.muted, Gdiplus::StringAlignmentFar);
	{
		Gdiplus::Pen pen(pal.border, S(1.0f));
		g.DrawLine(&pen, card.X + S(1.0f), m_rcList.top - S(4.0f), card.GetRight() - S(1.0f), m_rcList.top - S(4.0f));
	}

	if (n == 0)
	{
		DrawWrapped(g, LoadStr(IDS_WS_EMPTYREPO), m_fontBody.get(), card.X + S(30.0f), card.Y + card.Height / 2.0f - S(20.0f), card.Width - S(60.0f), pal.muted, Gdiplus::StringAlignmentCenter);
		return;
	}

	// graph geometry
	const float rh = RowHeight();
	const int lanes = (std::max)(1, m_data->maxLanes);
	const float maxGraph = (std::max)(S(60.0f), m_rcList.Width() * 0.32f);
	m_laneW = std::clamp((maxGraph - S(24.0f)) / lanes, S(7.0f), S(18.0f));
	m_graphLeft = static_cast<float>(m_rcList.left) + S(20.0f);
	m_graphW = m_laneW * (lanes - 1) + S(26.0f);

	const RectF list = ToRectF(m_rcList);
	g.SetClip(list);
	const float top = list.Y - m_scroll;
	const int first = (std::max)(0, static_cast<int>(m_scroll / rh));
	const int last = (std::min)(n - 1, static_cast<int>((m_scroll + list.Height) / rh) + 1);
	const float rowW = list.Width - S(16.0f);

	// row backgrounds
	for (int r = first; r <= last; ++r)
	{
		const RectF row(list.X + S(4.0f), top + r * rh + S(1.0f), rowW, rh - S(2.0f));
		if (r == m_sel)
		{
			FillRound(g, row, S(10.0f), pal.accentSoft);
			FillRound(g, RectF(row.X, row.Y + S(8.0f), S(3.0f), row.Height - S(16.0f)), S(1.5f), pal.accent);
		}
		else if (IsHot(HitKind::Row, r))
			FillRound(g, row, S(10.0f), pal.hover);
	}

	const ULONGLONG since = GetTickCount64() - m_loadedAt;
	{
		// the graph "grows" downwards together with the rows on the first load
		const float revealMs = (last - first) * 22.0f + 420.0f;
		const float reveal = m_bReduceMotion ? 1.0f : Ease(since / revealMs);
		if (reveal < 1.0f)
			g.SetClip(RectF(list.X, list.Y, list.Width, list.Height * reveal));
		DrawGraph(g, pal, first, last, top);
		g.SetClip(list);
	}

	for (int r = first; r <= last; ++r)
	{
		float appear = 1.0f;
		if (!m_bReduceMotion && since < 1400)
			appear = Ease((static_cast<float>(since) - (r - first) * 22.0f) / 320.0f);
		const RectF row(list.X + S(4.0f), top + r * rh, rowW, rh);
		DrawRow(g, pal, r, row, appear);
		CRect hit = ToCRect(row);
		hit.IntersectRect(hit, m_rcList);
		AddHit(hit, HitKind::Row, r);
	}
	g.ResetClip();

	// scrollbar
	if (MaxScroll() > 0)
	{
		const float thumbH = ThumbHeight();
		const float thumbY = m_rcScrollbar.top + (m_rcScrollbar.Height() - thumbH) * (m_scroll / MaxScroll());
		const bool hot = m_bDraggingThumb || IsHot(HitKind::ScrollThumb) || IsHot(HitKind::ScrollTrack);
		const RectF thumb(static_cast<float>(m_rcScrollbar.left) + S(2.0f), thumbY, m_rcScrollbar.Width() - S(4.0f), thumbH);
		FillRound(g, thumb, thumb.Width / 2.0f, Alpha(pal.muted, hot ? 150 : 70));
		AddHit(m_rcScrollbar, HitKind::ScrollTrack);
		AddHit(ToCRect(thumb), HitKind::ScrollThumb);
	}
}

void CWorkspaceDlg::DrawGraph(Gdiplus::Graphics& g, const Palette& pal, int first, int last, float top)
{
	const auto& commits = m_data->commits;
	const int n = static_cast<int>(commits.size());
	const float rh = RowHeight();
	auto laneX = [this](int lane) { return m_graphLeft + lane * m_laneW; };
	auto rowY = [top, rh](int row) { return top + row * rh + rh / 2.0f; };

	const ULONGLONG now = GetTickCount64();
	const float t = m_bReduceMotion ? 1.0f : Ease((now - m_hlAt) / 240.0f);
	const bool focus = !m_hlNew.empty() || !m_hlOld.empty();
	int hotRow = -1;
	if (m_hot.kind == HitKind::Row)
		hotRow = m_hot.index;
	const int hotSeg = hotRow >= 0 && hotRow < n ? commits[hotRow].seg : -1;

	auto drawEdge = [&](int r, const Edge& e, float width, const Color& color) {
		const float x0 = laneX(e.from);
		const float y0 = rowY(r);
		const float x1 = laneX(e.to);
		const float y1 = e.tail ? rowY(r) + rh : rowY(r + 1);
		Gdiplus::Pen pen(color, width);
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		pen.SetLineJoin(Gdiplus::LineJoinRound);
		if (e.dashed)
			pen.SetDashStyle(Gdiplus::DashStyleDash);
		if (std::fabs(x0 - x1) < 0.5f)
			g.DrawLine(&pen, x0, y0, x1, y1);
		else
		{
			const float ym = (y0 + y1) / 2.0f;
			g.DrawBezier(&pen, x0, y0, x0, ym, x1, ym, x1, y1);
		}
	};
	auto edgeColor = [](const Edge& e) { return e.dashed ? Color(colAmber) : Color(laneColors[e.color % 8]); };

	// pass 1: the dimmed lines, pass 2: the bright path of the selected commit with a soft glow
	for (int pass = 0; pass < 2; ++pass)
	{
		for (int r = (std::max)(0, first - 1); r <= last && r < n; ++r)
		{
			for (const auto& e : commits[r].edges)
			{
				const int alpha = focus ? HighlightAlpha(e.seg, t) : 255;
				const bool bright = alpha > 160;
				if ((pass == 1) != bright)
					continue;
				const Color color = edgeColor(e);
				const bool hot = e.seg == hotSeg;
				if (pass == 1 && focus && !e.dashed)
					drawEdge(r, e, S(7.0f), Alpha(color, static_cast<int>((pal.dark ? 46 : 34) * (alpha / 255.0f))));
				drawEdge(r, e, S(hot ? 3.1f : 2.3f), Alpha(color, alpha));
			}
		}
	}

	const ULONGLONG sinceLoad = now - m_loadedAt;
	for (int r = first; r <= last && r < n; ++r)
	{
		const auto& c = commits[r];
		const PointF p(laneX(c.col), rowY(r));
		const int alpha = focus ? HighlightAlpha(c.seg, t) : 255;
		const Color color = Alpha(Color(laneColors[c.color % 8]), alpha);
		const Color ring = r == m_sel ? Mix(pal.card, pal.accent, pal.dark ? 0.2f : 0.12f) : pal.card;
		const float grow = r == hotRow || r == m_sel ? 1.25f : 1.0f;
		if (c.wip)
		{
			FillCircle(g, p, S(7.0f) * grow, ring);
			StrokeCircle(g, p, S(6.0f) * grow, Alpha(Color(colAmber), alpha), S(2.2f), true);
			FillCircle(g, p, S(2.5f) * grow, Alpha(Color(colAmber), alpha));
		}
		else if (c.head)
		{
			// "you are here": a few calm pulses after loading
			if (!m_bReduceMotion && sinceLoad < 4800)
			{
				const float phase = static_cast<float>(sinceLoad % 1600) / 1600.0f;
				FillCircle(g, p, S(9.0f + 12.0f * phase), Alpha(color, static_cast<int>(90 * (1.0f - phase))));
			}
			FillCircle(g, p, S(11.0f) * grow, Alpha(color, 50 * alpha / 255));
			FillCircle(g, p, S(8.0f) * grow, ring);
			FillCircle(g, p, S(6.5f) * grow, color);
			FillCircle(g, p, S(2.5f) * grow, Color(0xFFFFFFFF));
		}
		else if (c.parents.size() > 1)
		{
			FillCircle(g, p, S(7.0f) * grow, ring);
			FillCircle(g, p, S(5.5f) * grow, color);
			FillCircle(g, p, S(3.0f) * grow, ring);
		}
		else
		{
			FillCircle(g, p, S(7.0f) * grow, ring);
			FillCircle(g, p, S(5.0f) * grow, color);
		}
		if (r == m_sel && !c.wip)
			StrokeCircle(g, p, S(9.5f), Alpha(pal.accent, 200), S(1.6f), false);
	}
}

void CWorkspaceDlg::DrawRow(Gdiplus::Graphics& g, const Palette& pal, int r, const RectF& rc, float appear)
{
	const Commit& c = m_data->commits[r];
	auto fade = [appear](const Color& col) { return Alpha(col, static_cast<int>(col.GetA() * Clamp01(appear))); };
	const float offset = S(16.0f) * (1.0f - Clamp01(appear));
	const float cy = rc.Y + rc.Height / 2.0f;
	float x = m_graphLeft + m_graphW + offset;
	const float right = rc.GetRight() - S(10.0f);
	const float dateW = S(92.0f);
	const float authorW = rc.Width > S(620.0f) ? S(170.0f) : 0.0f;
	const float authorX = right - dateW - authorW;

	if (c.wip)
	{
		const CString label = LoadStr(IDS_WS_WIP);
		const float w = (std::min)(MeasureWidth(g, label, m_fontItemBold.get()), authorX - x - S(100.0f));
		DrawLine(g, label, m_fontItemBold.get(), RectF(x, rc.Y, w, rc.Height), fade(Deep(Color(colAmber))));
		x += w + S(10.0f);
		const CString files = FormatStr(IDS_WS_FILESCOUNT, static_cast<int>(m_data->wip.size()));
		const float pw = MeasureWidth(g, files, m_fontPill.get()) + S(16.0f);
		const RectF pill(x, cy - S(10.0f), pw, S(20.0f));
		FillRound(g, pill, S(10.0f), Soft(Color(colAmber)));
		DrawLine(g, files, m_fontPill.get(), pill, Deep(Color(colAmber)), Gdiplus::StringAlignmentCenter);
		return;
	}

	// refs
	int shown = 0;
	for (const auto& ref : c.refs)
	{
		if (shown >= 3 || x > authorX - S(160.0f))
			break;
		x += DrawRefPill(g, pal, ref, x, cy, S(170.0f)) + S(6.0f);
		++shown;
	}
	if (shown < static_cast<int>(c.refs.size()))
	{
		CString more;
		more.Format(L"+%d", static_cast<int>(c.refs.size()) - shown);
		const float pw = MeasureWidth(g, more, m_fontPill.get()) + S(12.0f);
		const RectF pill(x, cy - S(10.0f), pw, S(20.0f));
		FillRound(g, pill, S(10.0f), pal.hover);
		DrawLine(g, more, m_fontPill.get(), pill, pal.muted, Gdiplus::StringAlignmentCenter);
		x += pw + S(6.0f);
	}

	DrawLine(g, c.subject, c.head ? m_fontItemBold.get() : m_fontItem.get(), RectF(x + S(2.0f), rc.Y, authorX - x - S(14.0f), rc.Height), fade(pal.text));

	if (authorW > 0.0f)
	{
		DrawAvatar(g, c.author, c.email, PointF(authorX + S(11.0f), cy), S(10.5f));
		DrawLine(g, c.author, m_fontSmall.get(), RectF(authorX + S(28.0f), rc.Y, authorW - S(34.0f), rc.Height), fade(pal.muted));
	}
	DrawLine(g, RelativeTime(c.time), m_fontSmall.get(), RectF(right - dateW, rc.Y, dateW, rc.Height), fade(pal.muted), Gdiplus::StringAlignmentFar);
}

void CWorkspaceDlg::DrawDetails(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF card = ToRectF(m_rcDetails);
	FillRound(g, card, S(16.0f), pal.card);
	StrokeRound(g, card, S(16.0f), pal.border, S(1.0f));

	const Commit* c = SelectedCommit();
	if (!c)
	{
		DrawWrapped(g, LoadStr(IDS_WS_SELECTHINT), m_fontBody.get(), card.X + S(30.0f), card.Y + card.Height / 2.0f - S(20.0f), card.Width - S(60.0f), pal.muted, Gdiplus::StringAlignmentCenter);
		return;
	}

	const RectF view(card.X + S(1.0f), card.Y + S(1.0f), card.Width - S(2.0f), card.Height - S(2.0f));
	g.SetClip(view);
	const float x = card.X + S(22.0f);
	const float w = card.Width - S(44.0f);
	const float y0 = card.Y + S(20.0f) - m_detailScroll;
	float y = y0;
	const std::vector<FileChange>* files = nullptr;
	bool loading = false;

	if (c->wip)
	{
		const Color amber(colAmber);
		FillCircle(g, PointF(x + S(22.0f), y + S(22.0f)), S(22.0f), amber);
		DrawGlyph(g, 0xE70F, RectF(x, y, S(44.0f), S(44.0f)), Color(0xFFFFFFFF), S(18.0f));
		DrawLine(g, LoadStr(IDS_WS_WIP), m_fontDetailTitle.get(), RectF(x + S(56.0f), y + S(1.0f), w - S(56.0f), S(24.0f)), pal.text);
		DrawLine(g, FormatStr(IDS_WS_FILESCOUNT, static_cast<int>(m_data->wip.size())), m_fontSmall.get(), RectF(x + S(56.0f), y + S(24.0f), w - S(56.0f), S(18.0f)), pal.muted);
		y += S(60.0f);
		y += DrawWrapped(g, LoadStr(IDS_WS_WIP_TEXT), m_fontBody.get(), x, y, w, pal.muted) + S(16.0f);

		const CString commitText = ActionLabel(ACTION_COMMIT);
		const float bw = MeasureWidth(g, commitText, m_fontButton.get()) + S(72.0f);
		const CRect btn(static_cast<int>(x), static_cast<int>(y), static_cast<int>(x + bw), static_cast<int>(y + S(42.0f)));
		const Color green(colGreen);
		DrawButton(g, pal, btn, CString(), true, IsHot(HitKind::Action, ACTION_COMMIT), &green);
		DrawActionIcon(g, ACTION_COMMIT, RectF(x + S(20.0f), y + S(11.0f), S(20.0f), S(20.0f)), Color(0xFFFFFFFF));
		DrawLine(g, commitText, m_fontButton.get(), RectF(x + S(48.0f), y, bw - S(56.0f), S(42.0f)), Color(0xFFFFFFFF));
		CRect hit = btn;
		hit.IntersectRect(hit, m_rcDetails);
		AddHit(hit, HitKind::Action, ACTION_COMMIT);
		{
			// throw away changes: opens the usual revert dialog with a checkbox per file
			const CString undo = LoadStr(IDS_WS_ACT_UNDOALL);
			const float uw = S(38.0f) + MeasureWidth(g, undo, m_fontSmallBold.get()) + S(6.0f);
			float ux = x + bw + S(10.0f);
			float uy = y + S(6.0f);
			if (ux + uw > x + w)
			{
				ux = x;
				uy = y + S(52.0f);
				y += S(42.0f);
			}
			DrawSmallButton(g, pal, ux, uy, 0xE7A7, undo, Color(colRed), IsHot(HitKind::CommitAction, CB_UNDOALL), CB_UNDOALL);
		}
		y += S(62.0f);
		files = &m_data->wip;
	}
	else
	{
		DrawAvatar(g, c->author, c->email, PointF(x + S(22.0f), y + S(22.0f)), S(22.0f));
		DrawLine(g, c->author, m_fontItemBold.get(), RectF(x + S(56.0f), y + S(2.0f), w - S(56.0f), S(22.0f)), pal.text);
		DrawLine(g, c->email, m_fontSmall.get(), RectF(x + S(56.0f), y + S(23.0f), w - S(56.0f), S(18.0f)), pal.muted);
		y += S(56.0f);

		DrawGlyph(g, 0xE823, RectF(x, y, S(16.0f), S(20.0f)), pal.muted, S(12.0f));
		DrawLine(g, RelativeTime(c->time) + L"  ·  " + AbsoluteTime(c->time), m_fontSmall.get(), RectF(x + S(22.0f), y, w - S(22.0f), S(20.0f)), pal.muted);
		y += S(28.0f);

		// commit id chip (click to copy)
		{
			const CString shortHash = c->hash.Left(10);
			const float tw = MeasureWidth(g, shortHash, m_fontMono.get());
			const RectF chip(x, y, tw + S(46.0f), S(28.0f));
			const bool hot = IsHot(HitKind::CopyHash);
			FillRound(g, chip, S(8.0f), hot ? Mix(pal.hover, pal.border, 0.5f) : pal.hover);
			DrawLine(g, shortHash, m_fontMono.get(), RectF(chip.X + S(10.0f), chip.Y, tw + 1.0f, chip.Height), pal.text);
			DrawGlyph(g, 0xE8C8, RectF(chip.GetRight() - S(28.0f), chip.Y, S(22.0f), chip.Height), pal.muted, S(12.0f));
			CRect hit = ToCRect(chip);
			hit.IntersectRect(hit, m_rcDetails);
			AddHit(hit, HitKind::CopyHash);
			if (m_copiedAt && GetTickCount64() - m_copiedAt < 1600)
				DrawLine(g, LoadStr(IDS_WS_COPIED), m_fontSmallBold.get(), RectF(chip.GetRight() + S(10.0f), chip.Y, S(120.0f), chip.Height), Deep(Color(colGreen)));
			y += S(40.0f);
		}

		// what you can do with this commit
		{
			struct Btn { int id; wchar_t glyph; UINT text; Gdiplus::ARGB color; };
			std::vector<Btn> buttons;
			if (!c->parents.empty())
				buttons.push_back({ CB_VIEW, 0xE890, IDS_WS_ACT_VIEW, colBlue });
			if (m_data->hasHead)
			{
				buttons.push_back({ CB_REVERT, 0xE7A7, IDS_WS_ACT_REVERTCOMMIT, colRed });
				buttons.push_back({ CB_RESET, 0xE777, IDS_WS_ACT_RESET, colAmber });
			}
			buttons.push_back({ CB_MORE, 0xE712, 0, colGray });
			float bx = x;
			for (const auto& b : buttons)
			{
				const CString text = b.text ? LoadStr(b.text) : CString();
				const float bw = S(38.0f) + (text.IsEmpty() ? 0.0f : MeasureWidth(g, text, m_fontSmallBold.get()) + S(6.0f));
				if (bx > x && bx + bw > x + w)
				{
					bx = x;
					y += S(38.0f);
				}
				bx += DrawSmallButton(g, pal, bx, y, b.glyph, text, Color(b.color), IsHot(HitKind::CommitAction, b.id), b.id) + S(8.0f);
			}
			y += S(46.0f);
		}

		// refs
		float px = x;
		bool anyRef = false;
		for (const auto& ref : c->refs)
		{
			const float pw = MeasureWidth(g, ref.kind == Ref::Here ? LoadStr(IDS_WS_HERE) : ref.name, m_fontPill.get()) + S(30.0f);
			if (px > x && px + pw > x + w)
			{
				px = x;
				y += S(26.0f);
			}
			px += DrawRefPill(g, pal, ref, px, y + S(10.0f), w) + S(6.0f);
			anyRef = true;
		}
		if (anyRef)
			y += S(34.0f);

		y += DrawWrapped(g, c->subject, m_fontDetailTitle.get(), x, y, w, pal.text) + S(8.0f);
		auto it = m_detailCache.find(c->hash);
		const DetailResult* det = it != m_detailCache.end() ? it->second.get() : nullptr;
		if (det && !det->body.IsEmpty())
			y += DrawWrapped(g, det->body, m_fontBody.get(), x, y, w, pal.muted) + S(10.0f);

		if (c->parents.size() > 1)
		{
			y += S(4.0f);
			const RectF note(x, y, w, S(36.0f));
			FillRound(g, note, S(10.0f), Soft(Color(colViolet)));
			DrawMiniGraph(g, RectF(note.X + S(12.0f), note.Y + S(9.0f), S(17.0f), S(18.0f)), Deep(Color(colViolet)), 2);
			DrawLine(g, LoadStr(IDS_WS_MERGECOMMIT), m_fontSmallBold.get(), RectF(note.X + S(38.0f), note.Y, note.Width - S(46.0f), note.Height), Deep(Color(colViolet)));
			y += S(46.0f);
		}
		if (det)
			files = &det->files;
		else
			loading = true;
	}

	// files
	y += S(6.0f);
	{
		Gdiplus::Pen pen(pal.border, S(1.0f));
		g.DrawLine(&pen, x, y, x + w, y);
	}
	y += S(16.0f);
	int added = 0;
	int deleted = 0;
	if (files)
	{
		for (const auto& f : *files)
		{
			added += (std::max)(0, f.added);
			deleted += (std::max)(0, f.deleted);
		}
	}
	DrawLine(g, LoadStr(IDS_WS_FILES), m_fontItemBold.get(), RectF(x, y, w * 0.6f, S(22.0f)), pal.text);
	if (files)
	{
		const CString count = FormatNumber(static_cast<int>(files->size()));
		const float labelW = MeasureWidth(g, LoadStr(IDS_WS_FILES), m_fontItemBold.get());
		const float cw = MeasureWidth(g, count, m_fontPill.get()) + S(14.0f);
		const RectF pill(x + labelW + S(6.0f), y + S(1.0f), cw, S(20.0f));
		FillRound(g, pill, S(10.0f), pal.hover);
		DrawLine(g, count, m_fontPill.get(), pill, pal.muted, Gdiplus::StringAlignmentCenter);
		if (added + deleted > 0)
		{
			CString plus;
			plus.Format(L"+%s", static_cast<LPCWSTR>(FormatNumber(added)));
			CString minus;
			minus.Format(L"−%s", static_cast<LPCWSTR>(FormatNumber(deleted)));
			const float mw = MeasureWidth(g, minus, m_fontSmallBold.get());
			DrawLine(g, minus, m_fontSmallBold.get(), RectF(x + w - mw, y, mw, S(22.0f)), Deep(Color(colRed)));
			const float pw2 = MeasureWidth(g, plus, m_fontSmallBold.get());
			DrawLine(g, plus, m_fontSmallBold.get(), RectF(x + w - mw - S(8.0f) - pw2, y, pw2, S(22.0f)), Deep(Color(colGreen)));
		}
	}
	y += S(30.0f);
	if (files && added + deleted > 0)
	{
		const RectF bar(x, y, w, S(7.0f));
		FillRound(g, bar, S(3.5f), pal.hover);
		const float greenW = w * added / static_cast<float>(added + deleted);
		if (greenW > 1.0f)
			FillRound(g, RectF(x, y, greenW, S(7.0f)), S(3.5f), Color(colGreen));
		if (w - greenW > 1.0f)
			FillRound(g, RectF(x + greenW + (greenW > 1.0f ? S(2.0f) : 0.0f), y, w - greenW - (greenW > 1.0f ? S(2.0f) : 0.0f), S(7.0f)), S(3.5f), Color(colRed));
		y += S(18.0f);
	}

	if (loading)
	{
		const float t = static_cast<float>(GetTickCount64() % 1400) / 1400.0f;
		for (int i = 0; i < 4; ++i)
		{
			const float wave = 0.5f + 0.5f * std::sin((t - i * 0.08f) * 2.0f * PI);
			FillRound(g, RectF(x, y + S(8.0f), S(22.0f), S(22.0f)), S(6.0f), Mix(pal.hover, pal.border, wave * 0.6f));
			FillRound(g, RectF(x + S(32.0f), y + S(14.0f), w * (i % 2 ? 0.5f : 0.7f), S(10.0f)), S(5.0f), Mix(pal.hover, pal.border, wave * 0.6f));
			y += S(36.0f);
		}
	}
	else if (files)
	{
		const float viewTop = view.Y;
		const float viewBottom = view.GetBottom();
		for (int i = 0; i < static_cast<int>(files->size()); ++i)
		{
			const FileChange& f = (*files)[i];
			const float rowH = S(38.0f);
			if (y + rowH >= viewTop && y <= viewBottom)
			{
				const RectF row(x - S(8.0f), y, w + S(16.0f), rowH);
				const bool rowHot = HotFile() == i;
				if (rowHot)
					FillRound(g, row, S(10.0f), pal.hover);

				Color color(colAmber);
				CString letter(f.status);
				switch (f.status)
				{
				case L'A': color = Color(colGreen); break;
				case L'D': color = Color(colRed); break;
				case L'R':
				case L'C': color = Color(colViolet); break;
				case L'U': color = Color(colRed); letter = L"!"; break;
				case L'?': color = Color(colCyan); letter = L"N"; break;
				default: break;
				}
				const RectF badge(x, y + (rowH - S(22.0f)) / 2.0f, S(22.0f), S(22.0f));
				FillRound(g, badge, S(7.0f), Soft(color));
				DrawLine(g, letter, m_fontPill.get(), badge, Deep(color), Gdiplus::StringAlignmentCenter);

				CString path = f.path;
				path.Replace(L'\\', L'/');
				const int slash = path.ReverseFind(L'/');
				const CString name = slash >= 0 ? path.Mid(slash + 1) : path;
				const CString dir = slash >= 0 ? path.Left(slash) : CString();

				// while the mouse is over a file: quick buttons instead of the numbers
				struct Quick { HitKind kind; wchar_t glyph; Color color; CString tip; RectF rc; };
				std::vector<Quick> quick;
				if (rowHot)
				{
					const bool gone = f.status == L'D';
					if (!(c->wip && (f.status == L'?' || gone)))
						quick.push_back({ HitKind::FileDiff, 0xE890, Color(colBlue), LoadStr(IDS_WS_F_DIFF), {} });
					if (c->wip)
					{
						if (f.status == L'?')
							quick.push_back({ HitKind::FileUndo, 0xE710, Color(colGreen), LoadStr(IDS_WS_F_ADD), {} });
						else if (f.status == L'U')
							quick.push_back({ HitKind::FileUndo, 0xE7BA, Color(colRed), LoadStr(IDS_WS_F_RESOLVE), {} });
						else
							quick.push_back({ HitKind::FileUndo, 0xE7A7, Color(colRed), LoadStr(IDS_WS_F_UNDO), {} });
					}
					else if (m_data->hasHead)
						quick.push_back({ HitKind::FileUndo, 0xE777, Color(colAmber), LoadStr(gone ? IDS_WS_F_RESTOREBEFORE : IDS_WS_F_RESTORE), {} });
					quick.push_back({ HitKind::FileMore, 0xE712, pal.muted, LoadStr(IDS_WS_ACT_MORE), {} });
				}
				float statW = 0.0f;
				if (!quick.empty())
				{
					const float qs = S(28.0f);
					float qx = x + w - quick.size() * (qs + S(4.0f)) + S(4.0f);
					statW = (x + w) - qx + S(8.0f);
					for (auto& q : quick)
					{
						q.rc = RectF(qx, y + (rowH - qs) / 2.0f, qs, qs);
						const bool qHot = IsHot(q.kind, i);
						FillRound(g, q.rc, S(8.0f), qHot ? Soft(q.color) : pal.card);
						StrokeRound(g, q.rc, S(8.0f), qHot ? Alpha(q.color, 200) : pal.border, S(1.0f));
						DrawGlyph(g, q.glyph, q.rc, qHot ? Deep(q.color) : q.color, S(12.5f));
						if (qHot)
							SetTooltip(q.rc, q.tip);
						qx += qs + S(4.0f);
					}
				}
				else if (f.added >= 0)
				{
					// GitHub like five blocks
					const int total = f.added + f.deleted;
					const int greenBlocks = total > 0 ? static_cast<int>(std::lround(5.0 * f.added / total)) : 0;
					const float block = S(7.0f);
					const float bx = x + w - 5 * (block + S(2.0f));
					for (int k = 0; k < 5; ++k)
					{
						const Color bc = total == 0 ? pal.hover : (k < greenBlocks ? Color(colGreen) : Color(colRed));
						FillRound(g, RectF(bx + k * (block + S(2.0f)), y + (rowH - block) / 2.0f, block, block), S(2.0f), bc);
					}
					CString nums;
					nums.Format(L"+%d −%d", f.added, f.deleted);
					const float nw = MeasureWidth(g, nums, m_fontSmall.get());
					DrawLine(g, nums, m_fontSmall.get(), RectF(bx - S(8.0f) - nw, y, nw, rowH), pal.muted);
					statW = (x + w) - (bx - S(8.0f) - nw) + S(8.0f);
				}

				const float textX = badge.GetRight() + S(10.0f);
				const float textW = w - (textX - x) - statW;
				const float nameW = (std::min)(MeasureWidth(g, name, m_fontSmallBold.get()), textW);
				DrawLine(g, name, m_fontSmallBold.get(), RectF(textX, y + S(2.0f), nameW, rowH * 0.5f), pal.text);
				if (!dir.IsEmpty())
					DrawLine(g, dir, m_fontSmall.get(), RectF(textX, y + rowH * 0.48f, textW, rowH * 0.45f), pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringTrimmingEllipsisPath);
				else if (!f.oldPath.IsEmpty())
					DrawLine(g, f.oldPath, m_fontSmall.get(), RectF(textX, y + rowH * 0.48f, textW, rowH * 0.45f), pal.muted);

				CRect hit = ToCRect(row);
				hit.IntersectRect(hit, m_rcDetails);
				AddHit(hit, HitKind::File, i);
				for (const auto& q : quick)
				{
					CRect qHit = ToCRect(q.rc);
					qHit.IntersectRect(qHit, m_rcDetails);
					AddHit(qHit, q.kind, i);
				}
			}
			y += rowH;
		}
		if (!files->empty())
		{
			y += S(8.0f);
			DrawGlyph(g, 0xE946, RectF(x, y, S(16.0f), S(20.0f)), pal.muted, S(12.0f));
			DrawLine(g, LoadStr(IDS_WS_FILESHINT), m_fontSmall.get(), RectF(x + S(22.0f), y, w - S(22.0f), S(20.0f)), pal.muted);
			y += S(28.0f);
		}
	}
	m_detailContentHeight = y - y0 + S(10.0f);
	g.ResetClip();

	// scroll indicator
	const float visible = card.Height - S(36.0f);
	if (m_detailContentHeight > visible)
	{
		const float track = card.Height - S(24.0f);
		const float thumbH = (std::max)(S(30.0f), track * visible / m_detailContentHeight);
		const float maxScroll = m_detailContentHeight - visible;
		const float thumbY = card.Y + S(12.0f) + (track - thumbH) * Clamp01(m_detailScroll / maxScroll);
		FillRound(g, RectF(card.GetRight() - S(8.0f), thumbY, S(4.0f), thumbH), S(2.0f), Alpha(pal.muted, 70));
	}
}

void CWorkspaceDlg::DrawPopover(Gdiplus::Graphics& g, const Palette& pal, const CRect& client)
{
	if (m_popAction < 0 || m_popAction >= static_cast<int>(m_helpRects.size()) || m_helpRects[m_popAction].IsRectEmpty())
	{
		m_rcPopover.SetRectEmpty();
		return;
	}
	const auto& info = actions[m_popAction];
	const Color color(info.color);
	const CRect anchorRc = m_helpRects[m_popAction];
	const PointF anchor(anchorRc.left + S(4.0f) + S(10.0f), static_cast<float>(anchorRc.bottom));

	const float width = S(370.0f);
	const float pad = S(22.0f);
	const float innerW = width - 2 * pad;
	const CString title = LoadStr(TopicString(info.topic, 0));
	const CString tagline = LoadStr(TopicString(info.topic, 1));
	const CString kid = LoadStr(TopicString(info.topic, 2));
	const CString when = LoadStr(TopicString(info.topic, 3));
	const float kidH = MeasureWrapped(g, kid, m_fontBody.get(), innerW);
	const float whenH = MeasureWrapped(g, when, m_fontSmall.get(), innerW);
	const float height = pad + S(48.0f) + S(14.0f) + kidH + S(16.0f) + S(20.0f) + whenH + S(20.0f) + S(40.0f) + pad;

	float x = anchor.X - S(44.0f);
	x = std::clamp(x, static_cast<float>(m_rcMain.left), client.right - width - S(12.0f));
	const float y = anchor.Y + S(12.0f);
	const RectF box(x, y, width, height);
	m_rcPopover = ToCRect(box);

	// pop-in animation
	const float t = m_bReduceMotion ? 1.0f : Clamp01((GetTickCount64() - m_popStart) / 260.0f);
	const float scale = Lerp(0.88f, 1.0f, EaseOutBack(t));
	g.TranslateTransform(anchor.X, anchor.Y);
	g.ScaleTransform(scale, scale);
	g.TranslateTransform(-anchor.X, -anchor.Y);

	for (int k = 4; k >= 1; --k)
	{
		const float spread = S(3.0f) * k;
		FillRound(g, RectF(box.X - spread, box.Y - spread + S(6.0f), box.Width + 2 * spread, box.Height + 2 * spread), S(18.0f) + spread, Color(static_cast<BYTE>(pal.dark ? 28 : 12), 0, 0, 0));
	}
	FillRound(g, box, S(18.0f), pal.card);
	StrokeRound(g, box, S(18.0f), pal.border, S(1.0f));
	// arrow towards the "?"
	{
		const PointF pts[] = { PointF(anchor.X - S(9.0f), y + S(1.0f)), PointF(anchor.X, y - S(9.0f)), PointF(anchor.X + S(9.0f), y + S(1.0f)) };
		Gdiplus::SolidBrush brush(pal.card);
		g.FillPolygon(&brush, pts, 3);
		Gdiplus::Pen pen(pal.border, S(1.0f));
		g.DrawLine(&pen, pts[0], pts[1]);
		g.DrawLine(&pen, pts[1], pts[2]);
	}
	// accent strip
	FillRound(g, RectF(box.X + pad, box.Y + S(1.0f), S(48.0f), S(4.0f)), S(2.0f), color);

	float cy = box.Y + pad;
	const PointF iconCenter(box.X + pad + S(24.0f), cy + S(24.0f));
	{
		const RectF iconRc(iconCenter.X - S(24.0f), iconCenter.Y - S(24.0f), S(48.0f), S(48.0f));
		Gdiplus::LinearGradientBrush grad(iconRc, Mix(color, Color(0xFFFFFFFF), 0.2f), color, Gdiplus::LinearGradientModeForwardDiagonal);
		g.FillEllipse(&grad, iconRc);
		DrawActionIcon(g, m_popAction, RectF(iconCenter.X - S(12.0f), iconCenter.Y - S(12.0f), S(24.0f), S(24.0f)), Color(0xFFFFFFFF));
	}
	DrawLine(g, title, m_fontDetailTitle.get(), RectF(box.X + pad + S(62.0f), cy + S(2.0f), innerW - S(90.0f), S(24.0f)), pal.text);
	DrawLine(g, tagline, m_fontSmall.get(), RectF(box.X + pad + S(62.0f), cy + S(26.0f), innerW - S(70.0f), S(18.0f)), Deep(color));

	const RectF closeRc(box.GetRight() - S(40.0f), box.Y + S(12.0f), S(28.0f), S(28.0f));
	if (IsHot(HitKind::PopClose))
		FillCircle(g, PointF(closeRc.X + S(14.0f), closeRc.Y + S(14.0f)), S(14.0f), pal.hover);
	DrawGlyph(g, 0xE711, closeRc, pal.muted, S(11.0f));
	cy += S(48.0f) + S(14.0f);

	DrawWrapped(g, kid, m_fontBody.get(), box.X + pad, cy, innerW, pal.text);
	cy += kidH + S(16.0f);
	DrawLine(g, LoadStr(IDS_LEARNGIT_WHEN), m_fontSmallBold.get(), RectF(box.X + pad, cy, innerW, S(18.0f)), Deep(color));
	cy += S(20.0f);
	DrawWrapped(g, when, m_fontSmall.get(), box.X + pad, cy, innerW, pal.muted);
	cy += whenH + S(20.0f);

	const float bw = (innerW - S(10.0f)) / 2.0f;
	const CRect watch(static_cast<int>(box.X + pad), static_cast<int>(cy), static_cast<int>(box.X + pad + bw), static_cast<int>(cy + S(40.0f)));
	const CRect doIt(static_cast<int>(box.X + pad + bw + S(10.0f)), static_cast<int>(cy), static_cast<int>(box.X + pad + innerW), static_cast<int>(cy + S(40.0f)));
	DrawButton(g, pal, watch, LoadStr(IDS_WS_HELP_WATCH), false, IsHot(HitKind::PopWatch));
	DrawButton(g, pal, doIt, LoadStr(IDS_WS_HELP_DO), true, IsHot(HitKind::PopDo), &color);
	g.ResetTransform();

	AddHit(m_rcPopover, HitKind::Popover);
	AddHit(ToCRect(closeRc), HitKind::PopClose);
	AddHit(watch, HitKind::PopWatch);
	AddHit(doIt, HitKind::PopDo);
}

// ---- Save page: choose the files, see what changed, tell what you did ----

void CWorkspaceDlg::OpenSavePage()
{
	if (m_state != State::Ready || !m_data)
		return;
	if (m_data->wip.empty())
	{
		ShowToast(LoadStr(IDS_WS_SAVE_NOTHING));
		return;
	}
	m_popAction = -1;
	if (m_bSyncOpen)
	{
		if (m_syncPhase == SyncPhase::Running)
			return;
		CloseSyncPage();
	}
	if (!m_bSaveOpen)
	{
		m_bSaveOpen = true;
		m_saveOpenedAt = GetTickCount64();
		m_saveFiles.clear();
		m_saveSel = -1;
		m_saveListScroll = 0.0f;
		m_diffScroll = 0.0f;
		m_diff.reset();
	}
	CString out;
	m_bMerging = g_Git.Run(L"git.exe rev-parse -q --verify MERGE_HEAD", &out, CP_UTF8) == 0 && !out.Trim().IsEmpty();
	m_sUserName = g_Git.GetUserName();
	m_sUserEmail = g_Git.GetUserEmail();
	m_hot = Hit();
	SyncSaveFiles();
	LayoutSavePage();
	UpdateSaveEdits();
	StartAnimation();
	Invalidate(FALSE);
}

void CWorkspaceDlg::CloseSavePage()
{
	if (!m_bSaveOpen)
		return;
	m_bSaveOpen = false;
	++m_diffGeneration;
	m_bDiffLoading = false;
	UpdateSaveEdits();
	SetFocus();
	m_hot = Hit();
	Invalidate(FALSE);
}

void CWorkspaceDlg::SyncSaveFiles()
{
	std::map<CString, bool> checked;
	for (const auto& s : m_saveFiles)
		checked[s.change.path] = s.checked;
	const CString selPath = m_saveSel >= 0 && m_saveSel < static_cast<int>(m_saveFiles.size()) ? m_saveFiles[m_saveSel].change.path : CString();

	m_saveFiles.clear();
	if (m_data)
	{
		for (const auto& f : m_data->wip)
		{
			SaveFile s;
			s.change = f;
			if (auto it = checked.find(f.path); it != checked.end())
				s.checked = it->second;
			if (m_bMerging)
				s.checked = true;
			m_saveFiles.push_back(s);
		}
	}
	m_saveSel = -1;
	for (int i = 0; i < static_cast<int>(m_saveFiles.size()); ++i)
	{
		if (m_saveFiles[i].change.path == selPath)
		{
			m_saveSel = i;
			break;
		}
	}
	if (m_saveSel < 0 && !m_saveFiles.empty())
	{
		m_saveSel = 0;
		m_diffScroll = 0.0f;
	}
	RequestDiff();
}

void CWorkspaceDlg::SelectSaveFile(int index, bool ensureVisible)
{
	if (m_saveFiles.empty())
		return;
	index = std::clamp(index, 0, static_cast<int>(m_saveFiles.size()) - 1);
	if (index != m_saveSel)
	{
		m_saveSel = index;
		m_diffScroll = 0.0f;
		m_diff.reset();
		RequestDiff();
	}
	if (ensureVisible)
	{
		const float rh = S(44.0f);
		const float top = index * rh;
		const float height = static_cast<float>(m_rcSaveRows.Height());
		if (top < m_saveListScroll)
			m_saveListScroll = top;
		else if (top + rh > m_saveListScroll + height)
			m_saveListScroll = top + rh - height;
	}
	Invalidate(FALSE);
}

void CWorkspaceDlg::ToggleSaveFile(int index)
{
	if (m_bMerging || index < 0 || index >= static_cast<int>(m_saveFiles.size()))
		return;
	m_saveFiles[index].checked = !m_saveFiles[index].checked;
	Invalidate(FALSE);
}

void CWorkspaceDlg::ToggleAllSaveFiles()
{
	if (m_bMerging || m_saveFiles.empty())
		return;
	const bool all = CheckedSaveFiles() == static_cast<int>(m_saveFiles.size());
	for (auto& s : m_saveFiles)
		s.checked = !all;
	Invalidate(FALSE);
}

int CWorkspaceDlg::CheckedSaveFiles() const
{
	return static_cast<int>(std::count_if(m_saveFiles.cbegin(), m_saveFiles.cend(), [](const SaveFile& s) { return s.checked; }));
}

bool CWorkspaceDlg::SaveHasConflicts() const
{
	return std::any_of(m_saveFiles.cbegin(), m_saveFiles.cend(), [](const SaveFile& s) { return s.change.status == L'U'; });
}

CString CWorkspaceDlg::SaveSubject() const
{
	CString subject;
	if (m_editSubject.GetSafeHwnd())
		m_editSubject.GetWindowText(subject);
	subject.Replace(L"\r", L"");
	subject.Replace(L"\n", L" ");
	return subject.Trim();
}

void CWorkspaceDlg::RequestDiff()
{
	if (m_saveSel < 0 || m_saveSel >= static_cast<int>(m_saveFiles.size()))
	{
		++m_diffGeneration;
		m_diff.reset();
		m_bDiffLoading = false;
		Invalidate(FALSE);
		return;
	}
	const FileChange f = m_saveFiles[m_saveSel].change;
	if (m_diff && m_diff->path != f.path)
	{
		m_diff.reset();
		m_diffScroll = 0.0f;
	}
	m_bDiffLoading = true;
	const int generation = ++m_diffGeneration;
	auto git = std::make_unique<CGit>();
	git->m_IsUseGitDLL = false;
	git->m_CurrentDir = m_sRepo;
	const bool hasHead = m_data && m_data->hasHead;
	const HWND hWnd = GetSafeHwnd();
	std::thread([hWnd, generation, f, hasHead](std::unique_ptr<CGit> pGit) {
		std::unique_ptr<DiffResult> res;
		try
		{
			res = LoadWorkingDiff(*pGit, generation, f, hasHead);
		}
		catch (...)
		{
			res = std::make_unique<DiffResult>();
			res->generation = generation;
			res->path = f.path;
		}
		if (::PostMessage(hWnd, WM_WS_DIFF, 0, reinterpret_cast<LPARAM>(res.get())))
			res.release();
	}, std::move(git)).detach();
	StartAnimation();
	Invalidate(FALSE);
}

LRESULT CWorkspaceDlg::OnDiffLoaded(WPARAM /*wParam*/, LPARAM lParam)
{
	std::unique_ptr<DiffResult> res(reinterpret_cast<DiffResult*>(lParam));
	if (!res || res->generation != m_diffGeneration)
		return 0;
	m_bDiffLoading = false;
	m_diff = std::move(res);
	Invalidate(FALSE);
	return 0;
}

void CWorkspaceDlg::SaveChanges(bool push)
{
	if (m_bSaving || !m_bSaveOpen)
		return;
	if (SaveHasConflicts())
	{
		ShowToast(LoadStr(IDS_WS_SAVE_CONFLICTS), true);
		return;
	}
	const int count = CheckedSaveFiles();
	if (count == 0)
	{
		ShowToast(LoadStr(IDS_WS_SAVE_NEEDFILE), true);
		return;
	}
	const CString subject = SaveSubject();
	if (subject.IsEmpty())
	{
		ShowToast(LoadStr(IDS_WS_SAVE_NEEDMSG), true);
		m_editSubject.SetFocus();
		return;
	}
	CString body;
	m_editBody.GetWindowText(body);
	body.Replace(L"\r\n", L"\n");
	body.Trim();
	CString message = subject;
	if (!body.IsEmpty())
		message += L"\n\n" + body;
	message += L"\n";

	std::vector<CString> paths;
	std::vector<CString> untracked;
	for (const auto& s : m_saveFiles)
	{
		if (!s.checked)
			continue;
		paths.push_back(s.change.path);
		if (!s.change.oldPath.IsEmpty())
			paths.push_back(s.change.oldPath);
		if (s.change.status == L'?')
			untracked.push_back(s.change.path);
	}

	m_bSaving = true;
	auto git = std::make_unique<CGit>();
	git->m_IsUseGitDLL = false;
	git->m_CurrentDir = m_sRepo;
	const HWND hWnd = GetSafeHwnd();
	const bool merging = m_bMerging;
	std::thread([hWnd, message, paths, untracked, merging, push, count](std::unique_ptr<CGit> pGit) {
		std::unique_ptr<SaveResult> res;
		try
		{
			res = RunSave(*pGit, message, paths, untracked, merging, push, count);
		}
		catch (...)
		{
			res = std::make_unique<SaveResult>();
			res->output = L"Unexpected error while saving.";
		}
		if (::PostMessage(hWnd, WM_WS_SAVED, 0, reinterpret_cast<LPARAM>(res.get())))
			res.release();
	}, std::move(git)).detach();
	StartAnimation();
	Invalidate(FALSE);
}

LRESULT CWorkspaceDlg::OnSaved(WPARAM /*wParam*/, LPARAM lParam)
{
	std::unique_ptr<SaveResult> res(reinterpret_cast<SaveResult*>(lParam));
	m_bSaving = false;
	if (!res)
		return 0;
	if (!res->ok)
	{
		Invalidate(FALSE);
		CMessageBox::Show(GetSafeHwnd(), LoadStr(IDS_WS_SAVE_FAIL) + L"\n\n" + res->output, L"TortoiseGit", MB_OK | MB_ICONERROR);
		Reload(true);
		return 0;
	}
	m_editSubject.SetWindowText(L"");
	m_editBody.SetWindowText(L"");
	CloseSavePage();
	ShowToast(res->files == 1 ? LoadStr(IDS_WS_SAVE_DONE1) : FormatStr(IDS_WS_SAVE_DONE, res->files));
	Reload(true);
	if (!res->hash.IsEmpty())
		m_sPendingSelection = res->hash; // show the new commit
	if (res->push)
		OpenSyncPage(true);
	return 0;
}

void CWorkspaceDlg::SaveFileAction(int index, bool undo)
{
	if (index < 0 || index >= static_cast<int>(m_saveFiles.size()))
		return;
	const FileChange f = m_saveFiles[index].change;
	CString full = FullPath(f);
	if (undo)
	{
		if (f.status != L'?' && f.status != L'U')
			RunProc(L"revert", full);
		return;
	}
	if (f.status == L'?')
	{
		full.TrimRight(L'\\');
		ShellExecute(GetSafeHwnd(), L"open", full, nullptr, nullptr, SW_SHOWNORMAL);
		return;
	}
	if (f.status == L'U')
	{
		RunProc(L"conflicteditor", full);
		return;
	}
	RunProc(L"diff", full, CString(), false);
}

void CWorkspaceDlg::ShowSaveFileMenu(int index, CPoint screen)
{
	if (index < 0 || index >= static_cast<int>(m_saveFiles.size()))
		return;
	const FileChange f = m_saveFiles[index].change;
	CString full = FullPath(f);
	full.TrimRight(L'\\');
	enum { ID_DIFF = 1, ID_OPEN, ID_EXPLORER, ID_UNDO, ID_IGNORE, ID_RESOLVE, ID_COPY };
	CMenu menu;
	if (!menu.CreatePopupMenu())
		return;
	if (f.status != L'?')
		menu.AppendMenu(MF_STRING, ID_DIFF, LoadStr(IDS_WS_SAVE_OPENDIFF));
	if (f.status != L'D')
		menu.AppendMenu(MF_STRING, ID_OPEN, LoadStr(IDS_WS_F_OPEN));
	menu.AppendMenu(MF_STRING, ID_EXPLORER, LoadStr(IDS_WS_F_EXPLORER));
	menu.AppendMenu(MF_SEPARATOR);
	if (f.status == L'U')
		menu.AppendMenu(MF_STRING, ID_RESOLVE, LoadStr(IDS_WS_F_RESOLVE));
	else if (f.status == L'?')
		menu.AppendMenu(MF_STRING, ID_IGNORE, LoadStr(IDS_WS_F_IGNORE));
	else
		menu.AppendMenu(MF_STRING, ID_UNDO, LoadStr(IDS_WS_F_UNDO));
	menu.AppendMenu(MF_STRING, ID_COPY, LoadStr(IDS_WS_F_COPYPATH));
	switch (menu.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_RIGHTBUTTON, screen.x, screen.y, this))
	{
	case ID_DIFF:
		RunProc(L"diff", full, CString(), false);
		break;
	case ID_OPEN:
		ShellExecute(GetSafeHwnd(), L"open", full, nullptr, nullptr, SW_SHOWNORMAL);
		break;
	case ID_EXPLORER:
		ShellExecute(GetSafeHwnd(), L"open", L"explorer.exe", L"/select," + QuoteArg(full), nullptr, SW_SHOWNORMAL);
		break;
	case ID_UNDO:
		RunProc(L"revert", full);
		break;
	case ID_IGNORE:
		RunProc(L"ignore", full);
		break;
	case ID_RESOLVE:
		RunProc(L"conflicteditor", full);
		break;
	case ID_COPY:
		CStringUtils::WriteAsciiStringToClipboard(full, GetSafeHwnd());
		ShowToast(LoadStr(IDS_WS_COPIED));
		break;
	default:
		break;
	}
}

void CWorkspaceDlg::LayoutSavePage()
{
	m_rcSaveTop = m_rcMain;
	m_rcSaveTop.bottom = m_rcSaveTop.top + SI(58);

	CRect body = m_rcMain;
	body.top = m_rcSaveTop.bottom + SI(14);
	const int listW = std::clamp(body.Width() * 36 / 100, SI(290), SI(430));
	m_rcSaveList = body;
	m_rcSaveList.right = body.left + listW;
	m_rcSaveRows = m_rcSaveList;
	m_rcSaveRows.DeflateRect(SI(8), SI(86), SI(8), SI(10));

	CRect right = body;
	right.left = m_rcSaveList.right + SI(16);
	m_rcSaveMsg = right;
	m_rcSaveMsg.top = right.bottom - SI(262);
	m_rcSaveDiff = right;
	m_rcSaveDiff.bottom = m_rcSaveMsg.top - SI(16);
	m_rcSaveLines = m_rcSaveDiff;
	m_rcSaveLines.DeflateRect(SI(1), SI(92), SI(1), SI(12));

	const int fx = m_rcSaveMsg.left + SI(22);
	const int fr = m_rcSaveMsg.right - SI(22);
	m_rcSubjectFrame = CRect(fx, m_rcSaveMsg.top + SI(52), fr, m_rcSaveMsg.top + SI(96));
	m_rcBodyFrame = CRect(fx, m_rcSaveMsg.top + SI(126), fr, m_rcSaveMsg.top + SI(188));
}

void CWorkspaceDlg::UpdateEditFont()
{
	if (!m_editSubject.GetSafeHwnd())
		return;
	CFont font;
	font.CreateFont(-SI(14.5f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
	m_editSubject.SetFont(&font);
	m_editBody.SetFont(&font);
	m_editFont.DeleteObject();
	m_editFont.Attach(font.Detach());
	m_editSubject.SetMargins(0, 0);
	m_editBody.SetMargins(0, 0);
}

void CWorkspaceDlg::UpdateSaveEdits()
{
	if (!m_editSubject.GetSafeHwnd() || !m_editBody.GetSafeHwnd())
		return;
	const bool show = m_bSaveOpen && m_state == State::Ready && (m_bReduceMotion || GetTickCount64() - m_saveOpenedAt >= 260);
	if (!show)
	{
		if (m_editSubject.GetStyle() & WS_VISIBLE)
			m_editSubject.ShowWindow(SW_HIDE);
		if (m_editBody.GetStyle() & WS_VISIBLE)
			m_editBody.ShowWindow(SW_HIDE);
		return;
	}
	const int lineH = SI(21.0f);
	CRect subject = m_rcSubjectFrame;
	subject.DeflateRect(SI(14), 0);
	subject.top = m_rcSubjectFrame.top + (m_rcSubjectFrame.Height() - lineH) / 2;
	subject.bottom = subject.top + lineH;
	CRect body = m_rcBodyFrame;
	body.DeflateRect(SI(14), SI(9));

	const bool wasHidden = (m_editSubject.GetStyle() & WS_VISIBLE) == 0;
	auto place = [this](CEdit& edit, const CRect& rc) {
		CRect cur;
		edit.GetWindowRect(&cur);
		ScreenToClient(&cur);
		if (cur != rc || !(edit.GetStyle() & WS_VISIBLE))
			edit.SetWindowPos(nullptr, rc.left, rc.top, rc.Width(), rc.Height(), SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	};
	place(m_editSubject, subject);
	place(m_editBody, body);
	if (wasHidden && ::GetFocus() != m_editBody.GetSafeHwnd())
		m_editSubject.SetFocus();
}

HBRUSH CWorkspaceDlg::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
	if (pWnd && (pWnd->GetSafeHwnd() == m_editSubject.GetSafeHwnd() || pWnd->GetSafeHwnd() == m_editBody.GetSafeHwnd()))
	{
		const Palette pal = GetPalette();
		const Color field = FieldColor(pal);
		const COLORREF back = RGB(field.GetR(), field.GetG(), field.GetB());
		if (back != m_editBrushColor || !m_editBrush.GetSafeHandle())
		{
			m_editBrush.DeleteObject();
			m_editBrush.CreateSolidBrush(back);
			m_editBrushColor = back;
		}
		pDC->SetTextColor(RGB(pal.text.GetR(), pal.text.GetG(), pal.text.GetB()));
		pDC->SetBkColor(back);
		return static_cast<HBRUSH>(m_editBrush.GetSafeHandle());
	}
	return CResizableStandAloneDialog::OnCtlColor(pDC, pWnd, nCtlColor);
}

void CWorkspaceDlg::OnEditChange()
{
	InvalidateRect(m_rcSaveMsg, FALSE);
}

void CWorkspaceDlg::OnEditFocus()
{
	InvalidateRect(m_rcSaveMsg, FALSE);
}

void CWorkspaceDlg::DrawStepTitle(Gdiplus::Graphics& g, const Palette& pal, float x, float y, int step, const CString& text, const Color& color)
{
	FillCircle(g, PointF(x + S(13.0f), y + S(13.0f)), S(13.0f), color);
	CString number;
	number.Format(L"%d", step);
	DrawLine(g, number, m_fontSmallBold.get(), RectF(x, y, S(26.0f), S(26.0f)), Color(0xFFFFFFFF), Gdiplus::StringAlignmentCenter);
	DrawLine(g, text, m_fontDetailTitle.get(), RectF(x + S(36.0f), y, MeasureWidth(g, text, m_fontDetailTitle.get()) + 1.0f, S(26.0f)), pal.text);
}

void CWorkspaceDlg::DrawCheckbox(Gdiplus::Graphics& g, const Palette& pal, const RectF& rc, bool checked, bool hot, bool disabled)
{
	const Color green(colGreen);
	if (checked)
	{
		FillRound(g, rc, S(6.0f), disabled ? Alpha(green, 120) : (hot ? Mix(green, Color(0xFFFFFFFF), 0.15f) : green));
		DrawGlyph(g, 0xE73E, rc, Color(0xFFFFFFFF), rc.Height * 0.6f);
	}
	else
	{
		FillRound(g, rc, S(6.0f), hot ? Soft(green) : pal.card);
		StrokeRound(g, rc, S(6.0f), hot ? Alpha(green, 220) : Mix(pal.border, pal.muted, 0.45f), S(1.6f));
	}
}

void CWorkspaceDlg::DrawStatusBadge(Gdiplus::Graphics& g, const RectF& rc, wchar_t status)
{
	Color color(colAmber);
	CString letter(status);
	switch (status)
	{
	case L'A': color = Color(colGreen); break;
	case L'D': color = Color(colRed); break;
	case L'R':
	case L'C': color = Color(colViolet); break;
	case L'U': color = Color(colRed); letter = L"!"; break;
	case L'?': color = Color(colCyan); letter = L"N"; break;
	default: break;
	}
	FillRound(g, rc, S(7.0f), Soft(color));
	DrawLine(g, letter, m_fontPill.get(), rc, Deep(color), Gdiplus::StringAlignmentCenter);
}

void CWorkspaceDlg::DrawSavePage(Gdiplus::Graphics& g, const Palette& pal)
{
	if (!m_data)
		return;
	const ULONGLONG age = GetTickCount64() - m_saveOpenedAt;
	const float t = m_bReduceMotion ? 1.0f : Ease(age / 280.0f);
	const Gdiplus::GraphicsState state = g.Save();
	CRect clip = m_rcMain;
	clip.InflateRect(SI(20), SI(18), SI(20), SI(20));
	g.SetClip(ToRectF(clip));
	g.TranslateTransform((1.0f - t) * S(40.0f), 0.0f);

	// top: back button, title and the way to the classic window
	const RectF top = ToRectF(m_rcSaveTop);
	{
		const PointF c(top.X + S(21.0f), top.Y + S(27.0f));
		const bool hot = IsHot(HitKind::SvBack);
		FillCircle(g, c, S(21.0f), hot ? pal.hover : pal.card);
		StrokeCircle(g, c, S(21.0f), hot ? Alpha(pal.text, 90) : pal.border, S(1.0f));
		const RectF back(c.X - S(21.0f), c.Y - S(21.0f), S(42.0f), S(42.0f));
		DrawGlyph(g, 0xE72B, back, pal.text, S(15.0f));
		if (hot)
			SetTooltip(back, LoadStr(IDS_WS_SAVE_BACK));
		AddHit(ToCRect(back), HitKind::SvBack);
	}
	const CString adv = LoadStr(IDS_WS_SAVE_ADVANCED);
	const float advW = S(44.0f) + MeasureWidth(g, adv, m_fontSmallBold.get());
	const float textX = top.X + S(58.0f);
	const float textW = top.GetRight() - advW - S(16.0f) - textX;
	DrawLine(g, LoadStr(IDS_WS_SAVE_TITLE), m_fontRepoTitle.get(), RectF(textX, top.Y + S(1.0f), textW, S(32.0f)), pal.text);
	CString sub;
	sub.Format(LoadStr(IDS_WS_SAVE_SUB), static_cast<LPCWSTR>(m_data->branch), static_cast<int>(m_saveFiles.size()));
	DrawLine(g, sub, m_fontSmall.get(), RectF(textX, top.Y + S(34.0f), textW, S(20.0f)), pal.muted);
	const bool advHot = IsHot(HitKind::SvAdvanced);
	const RectF advRc(top.GetRight() - advW, top.Y + S(12.0f), advW, S(30.0f));
	DrawSmallButton(g, pal, advRc.X, advRc.Y, 0xE713, adv, Color(colGray), advHot, 0, HitKind::SvAdvanced, &m_rcSaveTop);
	if (advHot)
		SetTooltip(advRc, LoadStr(IDS_WS_SAVE_ADVANCED_TIP));

	DrawSaveList(g, pal);
	DrawSaveDiff(g, pal);
	DrawSaveMessage(g, pal);
	g.Restore(state);
}

void CWorkspaceDlg::DrawSaveList(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF card = ToRectF(m_rcSaveList);
	FillRound(g, card, S(16.0f), pal.card);
	StrokeRound(g, card, S(16.0f), pal.border, S(1.0f));
	const float x = card.X + S(18.0f);
	const float w = card.Width - S(36.0f);
	DrawStepTitle(g, pal, x, card.Y + S(16.0f), 1, LoadStr(IDS_WS_SAVE_STEP1), Color(colGreen));

	const int total = static_cast<int>(m_saveFiles.size());
	const int chosen = CheckedSaveFiles();
	const float infoY = card.Y + S(50.0f);
	float infoRight = x + w;
	if (total > 0)
	{
		// "All" checkbox on the right
		const CString all = LoadStr(IDS_WS_SAVE_ALL);
		const float allW = MeasureWidth(g, all, m_fontSmallBold.get());
		const bool hot = IsHot(HitKind::SvCheckAll);
		const RectF box(x + w - allW - S(26.0f), infoY + S(1.0f), S(18.0f), S(18.0f));
		DrawCheckbox(g, pal, box, chosen == total, hot, m_bMerging);
		if (chosen > 0 && chosen < total)
			FillRound(g, RectF(box.X + S(4.5f), box.Y + box.Height / 2.0f - S(1.5f), box.Width - S(9.0f), S(3.0f)), S(1.5f), Color(colGreen));
		DrawLine(g, all, m_fontSmallBold.get(), RectF(box.GetRight() + S(8.0f), infoY, allW + 1.0f, S(20.0f)), pal.text);
		infoRight = box.X - S(10.0f);
		if (!m_bMerging)
			AddHit(ToCRect(RectF(box.X - S(6.0f), infoY - S(4.0f), x + w - box.X + S(6.0f), S(28.0f))), HitKind::SvCheckAll);
	}
	CString info;
	info.Format(LoadStr(IDS_WS_SAVE_PICKED), chosen, total);
	DrawLine(g, info, m_fontSmall.get(), RectF(x + S(36.0f), infoY, (std::max)(0.0f, infoRight - x - S(36.0f)), S(20.0f)), pal.muted);
	{
		Gdiplus::Pen pen(pal.border, S(1.0f));
		g.DrawLine(&pen, card.X + S(1.0f), card.Y + S(80.0f), card.GetRight() - S(1.0f), card.Y + S(80.0f));
	}

	const RectF rows = ToRectF(m_rcSaveRows);
	const float rh = S(44.0f);
	m_saveListContent = total * rh;
	m_saveListScroll = std::clamp(m_saveListScroll, 0.0f, (std::max)(0.0f, m_saveListContent - rows.Height));
	if (total == 0)
	{
		DrawWrapped(g, LoadStr(IDS_WS_SAVE_NOTHING), m_fontBody.get(), rows.X + S(16.0f), rows.Y + S(30.0f), rows.Width - S(32.0f), pal.muted, Gdiplus::StringAlignmentCenter);
		return;
	}

	const Gdiplus::GraphicsState state = g.Save();
	g.IntersectClip(rows);
	const int first = (std::max)(0, static_cast<int>(m_saveListScroll / rh));
	const int last = (std::min)(total - 1, static_cast<int>((m_saveListScroll + rows.Height) / rh) + 1);
	int hotRow = -1;
	switch (m_hot.kind)
	{
	case HitKind::SvFile:
	case HitKind::SvCheck:
	case HitKind::SvUndo:
	case HitKind::SvOpenDiff:
		hotRow = m_hot.index;
		break;
	default:
		break;
	}
	for (int i = first; i <= last; ++i)
	{
		const SaveFile& s = m_saveFiles[i];
		const FileChange& f = s.change;
		const RectF row(rows.X, rows.Y + i * rh - m_saveListScroll, rows.Width - S(8.0f), rh - S(2.0f));
		const bool hot = hotRow == i;
		if (i == m_saveSel)
		{
			FillRound(g, row, S(10.0f), pal.accentSoft);
			FillRound(g, RectF(row.X, row.Y + S(10.0f), S(3.0f), row.Height - S(20.0f)), S(1.5f), pal.accent);
		}
		else if (hot)
			FillRound(g, row, S(10.0f), pal.hover);

		DrawCheckbox(g, pal, RectF(row.X + S(12.0f), row.Y + (row.Height - S(20.0f)) / 2.0f, S(20.0f), S(20.0f)), s.checked, IsHot(HitKind::SvCheck, i), m_bMerging);
		DrawStatusBadge(g, RectF(row.X + S(42.0f), row.Y + (row.Height - S(22.0f)) / 2.0f, S(22.0f), S(22.0f)), f.status);

		// quick buttons while the mouse is over the row
		struct Quick { HitKind kind; wchar_t glyph; Gdiplus::ARGB color; UINT tip; RectF rc; };
		std::vector<Quick> quick;
		if (hot)
		{
			const bool isNew = f.status == L'?';
			quick.push_back({ HitKind::SvOpenDiff, static_cast<wchar_t>(isNew ? 0xE8E5 : 0xE8A7), colBlue, static_cast<UINT>(isNew ? IDS_WS_F_OPEN : IDS_WS_SAVE_OPENDIFF), {} });
			if (!isNew && f.status != L'U')
				quick.push_back({ HitKind::SvUndo, static_cast<wchar_t>(0xE7A7), colRed, static_cast<UINT>(IDS_WS_F_UNDO), {} });
		}
		float right = row.GetRight() - S(8.0f);
		for (auto it = quick.rbegin(); it != quick.rend(); ++it)
		{
			const float qs = S(28.0f);
			it->rc = RectF(right - qs, row.Y + (row.Height - qs) / 2.0f, qs, qs);
			right -= qs + S(4.0f);
			const bool qHot = IsHot(it->kind, i);
			const Color qc(it->color);
			FillRound(g, it->rc, S(8.0f), qHot ? Soft(qc) : pal.card);
			StrokeRound(g, it->rc, S(8.0f), qHot ? Alpha(qc, 200) : pal.border, S(1.0f));
			DrawGlyph(g, it->glyph, it->rc, qHot ? Deep(qc) : qc, S(12.5f));
			if (qHot)
				SetTooltip(it->rc, LoadStr(it->tip));
		}

		CString path = f.path;
		path.Replace(L'\\', L'/');
		const bool folder = path.Right(1) == L"/";
		path.TrimRight(L'/');
		const int slash = path.ReverseFind(L'/');
		CString name = slash >= 0 ? path.Mid(slash + 1) : path;
		if (folder)
			name += L"/";
		CString dir = slash >= 0 ? path.Left(slash) : CString();
		if (!f.oldPath.IsEmpty())
			dir = L"← " + f.oldPath;
		const float tx = row.X + S(74.0f);
		const float tw = (std::max)(0.0f, right - tx - S(4.0f));
		const Color nameColor = s.checked ? pal.text : pal.muted;
		if (dir.IsEmpty())
			DrawLine(g, name, m_fontSmallBold.get(), RectF(tx, row.Y, tw, row.Height), nameColor);
		else
		{
			DrawLine(g, name, m_fontSmallBold.get(), RectF(tx, row.Y + S(3.0f), tw, S(20.0f)), nameColor);
			DrawLine(g, dir, m_fontSmall.get(), RectF(tx, row.Y + S(21.0f), tw, S(18.0f)), pal.muted, Gdiplus::StringAlignmentNear, Gdiplus::StringTrimmingEllipsisPath);
		}

		CRect hit = ToCRect(row);
		hit.IntersectRect(hit, m_rcSaveRows);
		AddHit(hit, HitKind::SvFile, i);
		if (!m_bMerging)
		{
			CRect boxHit = ToCRect(RectF(row.X, row.Y, S(38.0f), row.Height));
			boxHit.IntersectRect(boxHit, m_rcSaveRows);
			AddHit(boxHit, HitKind::SvCheck, i);
		}
		for (const auto& q : quick)
		{
			CRect qHit = ToCRect(q.rc);
			qHit.IntersectRect(qHit, m_rcSaveRows);
			AddHit(qHit, q.kind, i);
		}
	}
	g.Restore(state);

	if (m_saveListContent > rows.Height)
	{
		const float thumbH = (std::max)(S(30.0f), rows.Height * rows.Height / m_saveListContent);
		const float maxScroll = m_saveListContent - rows.Height;
		const float thumbY = rows.Y + (rows.Height - thumbH) * Clamp01(m_saveListScroll / maxScroll);
		FillRound(g, RectF(card.GetRight() - S(7.0f), thumbY, S(4.0f), thumbH), S(2.0f), Alpha(pal.muted, 70));
	}
}

void CWorkspaceDlg::DrawSaveDiff(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF card = ToRectF(m_rcSaveDiff);
	FillRound(g, card, S(16.0f), pal.card);
	StrokeRound(g, card, S(16.0f), pal.border, S(1.0f));
	const float x = card.X + S(20.0f);
	const float w = card.Width - S(40.0f);
	DrawStepTitle(g, pal, x, card.Y + S(16.0f), 2, LoadStr(IDS_WS_SAVE_STEP2), Color(colBlue));
	const RectF area = ToRectF(m_rcSaveLines);
	const bool hasFile = m_saveSel >= 0 && m_saveSel < static_cast<int>(m_saveFiles.size());

	if (hasFile)
	{
		const FileChange& f = m_saveFiles[m_saveSel].change;
		const bool isNew = f.status == L'?';
		const CString open = LoadStr(isNew ? IDS_WS_F_OPEN : IDS_WS_SAVE_OPENDIFF);
		const float bw = S(44.0f) + MeasureWidth(g, open, m_fontSmallBold.get());
		const bool hot = m_hot.kind == HitKind::SvOpenDiff && m_hot.index == -1;
		DrawSmallButton(g, pal, x + w - bw, card.Y + S(14.0f), static_cast<wchar_t>(isNew ? 0xE8E5 : 0xE8A7), open, Color(colBlue), hot, -1, HitKind::SvOpenDiff, &m_rcSaveDiff);

		const float fy = card.Y + S(52.0f);
		DrawStatusBadge(g, RectF(x, fy + S(1.0f), S(22.0f), S(22.0f)), f.status);
		float countsW = 0.0f;
		if (m_diff && !m_diff->binary && !m_diff->folder && m_diff->added + m_diff->deleted > 0)
		{
			CString plus;
			plus.Format(L"+%s", static_cast<LPCWSTR>(FormatNumber(m_diff->added)));
			CString minus;
			minus.Format(L"−%s", static_cast<LPCWSTR>(FormatNumber(m_diff->deleted)));
			const float mw = MeasureWidth(g, minus, m_fontSmallBold.get());
			const float pw = MeasureWidth(g, plus, m_fontSmallBold.get());
			DrawLine(g, minus, m_fontSmallBold.get(), RectF(x + w - mw, fy, mw, S(24.0f)), Deep(Color(colRed)));
			DrawLine(g, plus, m_fontSmallBold.get(), RectF(x + w - mw - S(8.0f) - pw, fy, pw, S(24.0f)), Deep(Color(colGreen)));
			countsW = mw + pw + S(20.0f);
		}
		CString path = f.path;
		path.Replace(L'\\', L'/');
		if (!f.oldPath.IsEmpty())
			path = f.oldPath + L"  →  " + path;
		DrawLine(g, path, m_fontItemBold.get(), RectF(x + S(32.0f), fy, (std::max)(0.0f, w - S(32.0f) - countsW), S(24.0f)), pal.text, Gdiplus::StringAlignmentNear, Gdiplus::StringTrimmingEllipsisPath);
	}
	{
		Gdiplus::Pen pen(pal.border, S(1.0f));
		g.DrawLine(&pen, card.X + S(1.0f), area.Y - S(6.0f), card.GetRight() - S(1.0f), area.Y - S(6.0f));
	}

	auto centered = [&](wchar_t glyph, const CString& text) {
		const float boxW = (std::min)(area.Width - S(60.0f), S(420.0f));
		const float textH = MeasureWrapped(g, text, m_fontBody.get(), boxW);
		float y = area.Y + (area.Height - textH - S(54.0f)) / 2.0f;
		FillCircle(g, PointF(area.X + area.Width / 2.0f, y + S(20.0f)), S(20.0f), pal.hover);
		DrawGlyph(g, glyph, RectF(area.X + area.Width / 2.0f - S(20.0f), y, S(40.0f), S(40.0f)), pal.muted, S(16.0f));
		y += S(54.0f);
		DrawWrapped(g, text, m_fontBody.get(), area.X + (area.Width - boxW) / 2.0f, y, boxW, pal.muted, Gdiplus::StringAlignmentCenter);
	};
	if (!hasFile)
	{
		centered(0xE8A5, LoadStr(IDS_WS_SAVE_PICKFILE));
		return;
	}
	if (!m_diff)
	{
		// still reading: soft moving bars
		const float t = static_cast<float>(GetTickCount64() % 1400) / 1400.0f;
		for (int i = 0; i < 6; ++i)
		{
			const float wave = 0.5f + 0.5f * std::sin((t - i * 0.08f) * 2.0f * PI);
			FillRound(g, RectF(area.X + S(20.0f), area.Y + S(14.0f) + i * S(26.0f), (area.Width - S(40.0f)) * (i % 3 == 1 ? 0.45f : (i % 3 == 2 ? 0.7f : 0.85f)), S(11.0f)), S(5.5f), Mix(pal.hover, pal.border, wave * 0.6f));
		}
		return;
	}
	if (m_diff->binary)
	{
		centered(0xE91B, LoadStr(IDS_WS_SAVE_BINARY));
		return;
	}
	if (m_diff->lines.empty())
	{
		centered(0xE946, LoadStr(IDS_WS_SAVE_NODIFF));
		return;
	}

	const auto& lines = m_diff->lines;
	const int n = static_cast<int>(lines.size());
	const float lh = S(20.0f);
	const float headH = m_diff->folder ? S(30.0f) : 0.0f;
	m_diffContent = headH + n * lh + (m_diff->truncated ? S(40.0f) : 0.0f) + S(12.0f);
	m_diffScroll = std::clamp(m_diffScroll, 0.0f, (std::max)(0.0f, m_diffContent - area.Height));

	const Gdiplus::GraphicsState state = g.Save();
	g.IntersectClip(area);
	float top = area.Y + S(6.0f) - m_diffScroll;
	if (m_diff->folder)
	{
		DrawLine(g, LoadStr(IDS_WS_SAVE_FOLDER), m_fontSmallBold.get(), RectF(x, top, w, S(24.0f)), pal.muted);
		top += headH;
	}

	int maxNo = 99;
	for (const auto& d : lines)
		maxNo = (std::max)(maxNo, (std::max)(d.oldNo, d.newNo));
	CString digits;
	digits.Format(L"%d", maxNo);
	const float numW = m_diff->folder ? 0.0f : MeasureWidth(g, CString(L'0', digits.GetLength()), m_fontMono.get()) + S(14.0f);
	const float gutter = numW * 2.0f;
	const float markX = area.X + gutter + S(6.0f);
	const float codeX = markX + S(16.0f);
	const Color green(colGreen);
	const Color red(colRed);
	auto fillRect = [&g](const RectF& r, const Color& c) {
		Gdiplus::SolidBrush brush(c);
		g.FillRectangle(&brush, r);
	};
	const int first = (std::max)(0, static_cast<int>((area.Y - top) / lh));
	const int last = (std::min)(n - 1, static_cast<int>((area.GetBottom() - top) / lh) + 1);
	for (int i = first; i <= last; ++i)
	{
		const DiffLine& d = lines[i];
		const float y = top + i * lh;
		const RectF row(area.X, y, area.Width, lh);
		CString mark;
		Color markColor = pal.muted;
		switch (d.kind)
		{
		case DiffLine::Added:
		case DiffLine::Note:
			fillRect(row, Alpha(green, pal.dark ? 38 : 26));
			if (gutter > 0.0f)
				fillRect(RectF(area.X, y, gutter, lh), Alpha(green, pal.dark ? 60 : 44));
			mark = L"+";
			markColor = Deep(green);
			break;
		case DiffLine::Removed:
			fillRect(row, Alpha(red, pal.dark ? 38 : 24));
			if (gutter > 0.0f)
				fillRect(RectF(area.X, y, gutter, lh), Alpha(red, pal.dark ? 60 : 42));
			mark = L"−";
			markColor = Deep(red);
			break;
		case DiffLine::Hunk:
		{
			fillRect(row, pal.hover);
			CString text;
			if (d.newNo > 0)
			{
				text.Format(LoadStr(IDS_WS_SAVE_LINE), d.newNo);
				if (!d.text.IsEmpty())
					text += L"  ·  " + d.text;
			}
			else
				text = d.text;
			DrawGlyph(g, 0xE712, RectF(area.X + S(10.0f), y, S(16.0f), lh), pal.muted, S(11.0f));
			DrawLine(g, text, m_fontSmall.get(), RectF(area.X + S(32.0f), y, area.Width - S(44.0f), lh), pal.muted);
			continue;
		}
		default:
			break;
		}
		const Color numColor = Alpha(pal.muted, 190);
		CString num;
		if (gutter > 0.0f)
		{
			if (d.oldNo > 0 && d.kind != DiffLine::Added)
			{
				num.Format(L"%d", d.oldNo);
				DrawLine(g, num, m_fontMono.get(), RectF(area.X, y, numW - S(6.0f), lh), numColor, Gdiplus::StringAlignmentFar);
			}
			if (d.newNo > 0 && d.kind != DiffLine::Removed)
			{
				num.Format(L"%d", d.newNo);
				DrawLine(g, num, m_fontMono.get(), RectF(area.X + numW, y, numW - S(6.0f), lh), numColor, Gdiplus::StringAlignmentFar);
			}
		}
		if (!mark.IsEmpty())
			DrawLine(g, mark, m_fontMono.get(), RectF(markX, y, S(14.0f), lh), markColor);
		DrawLine(g, d.text, m_fontMono.get(), RectF(codeX, y, (std::max)(0.0f, area.GetRight() - codeX - S(12.0f)), lh), pal.text);
	}
	if (m_diff->truncated)
	{
		const float y = top + n * lh + S(10.0f);
		DrawGlyph(g, 0xE946, RectF(x, y, S(18.0f), S(24.0f)), Deep(Color(colAmber)), S(12.0f));
		DrawLine(g, LoadStr(IDS_WS_SAVE_TRUNCATED), m_fontSmallBold.get(), RectF(x + S(24.0f), y, w - S(24.0f), S(24.0f)), Deep(Color(colAmber)));
	}
	g.Restore(state);

	if (m_diffContent > area.Height)
	{
		const float thumbH = (std::max)(S(30.0f), area.Height * area.Height / m_diffContent);
		const float maxScroll = m_diffContent - area.Height;
		const float thumbY = area.Y + (area.Height - thumbH) * Clamp01(m_diffScroll / maxScroll);
		FillRound(g, RectF(card.GetRight() - S(7.0f), thumbY, S(4.0f), thumbH), S(2.0f), Alpha(pal.muted, 90));
	}
}

void CWorkspaceDlg::DrawSaveMessage(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF card = ToRectF(m_rcSaveMsg);
	FillRound(g, card, S(16.0f), pal.card);
	StrokeRound(g, card, S(16.0f), pal.border, S(1.0f));
	const float x = card.X + S(22.0f);
	const float w = card.Width - S(44.0f);
	DrawStepTitle(g, pal, x, card.Y + S(16.0f), 3, LoadStr(IDS_WS_SAVE_STEP3), Color(colViolet));

	const CString subject = SaveSubject();
	const int len = subject.GetLength();
	if (len > 0)
	{
		CString count;
		count.Format(L"%d/%d", len, SUBJECT_LIMIT);
		const bool tooLong = len > SUBJECT_LIMIT;
		const float cw = MeasureWidth(g, count, m_fontSmallBold.get());
		const RectF rc(x + w - cw, card.Y + S(19.0f), cw, S(20.0f));
		DrawLine(g, count, m_fontSmallBold.get(), rc, tooLong ? Deep(Color(colAmber)) : pal.muted);
		if (tooLong)
		{
			AddHit(ToCRect(rc), HitKind::SvCounter);
			if (IsHot(HitKind::SvCounter))
				SetTooltip(rc, LoadStr(IDS_WS_SAVE_LONG));
		}
	}

	// frames around the two text boxes (the boxes themselves are real edit controls)
	const HWND focus = ::GetFocus();
	auto frame = [&](const CRect& rc, bool focused) {
		const RectF r = ToRectF(rc);
		if (focused)
			StrokeRound(g, RectF(r.X - S(3.0f), r.Y - S(3.0f), r.Width + S(6.0f), r.Height + S(6.0f)), S(13.0f), Alpha(pal.accent, 60), S(3.0f));
		FillRound(g, r, S(10.0f), FieldColor(pal));
		StrokeRound(g, r, S(10.0f), focused ? pal.accent : pal.border, focused ? S(1.6f) : S(1.0f));
	};
	frame(m_rcSubjectFrame, focus == m_editSubject.GetSafeHwnd());
	DrawLine(g, LoadStr(IDS_WS_SAVE_DETAILS), m_fontSmallBold.get(), RectF(x, card.Y + S(102.0f), w, S(20.0f)), pal.muted);
	frame(m_rcBodyFrame, focus == m_editBody.GetSafeHwnd());

	// bottom: who saves (or what is missing) and the buttons
	const float by = card.Y + S(204.0f);
	const float bh = S(42.0f);
	const int chosen = CheckedSaveFiles();
	const bool conflicts = SaveHasConflicts();
	const bool ready = !m_bSaving && chosen > 0 && len > 0 && !conflicts;

	const CString saveText = m_bSaving ? LoadStr(IDS_WS_SAVING) : (chosen == 1 ? LoadStr(IDS_WS_SAVE_BTN1) : FormatStr(IDS_WS_SAVE_BTN, chosen));
	const float sw = MeasureWidth(g, saveText, m_fontButton.get()) + S(70.0f);
	const RectF sr(x + w - sw, by, sw, bh);
	const Color green(colGreen);
	const Color fill = ready || m_bSaving ? green : Mix(green, pal.card, 0.55f);
	DrawButton(g, pal, ToCRect(sr), CString(), true, ready && IsHot(HitKind::SvSave), &fill);
	if (m_bSaving)
	{
		const float t = static_cast<float>(GetTickCount64() % 900) / 900.0f;
		Gdiplus::Pen pen(Color(0xFFFFFFFF), S(2.2f));
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		g.DrawArc(&pen, sr.X + S(19.0f), sr.Y + bh / 2.0f - S(8.0f), S(16.0f), S(16.0f), t * 360.0f, 270.0f);
	}
	else
		DrawGlyph(g, 0xE74E, RectF(sr.X + S(16.0f), sr.Y, S(22.0f), bh), Color(0xFFFFFFFF), S(15.0f));
	DrawLine(g, saveText, m_fontButton.get(), RectF(sr.X + S(46.0f), sr.Y, sr.Width - S(54.0f), bh), Color(0xFFFFFFFF));
	AddHit(ToCRect(sr), HitKind::SvSave);

	const CString pushText = LoadStr(IDS_WS_SAVE_PUSH);
	const float pw = MeasureWidth(g, pushText, m_fontButton.get()) + S(62.0f);
	const RectF pr(sr.X - S(10.0f) - pw, by, pw, bh);
	DrawButton(g, pal, ToCRect(pr), CString(), false, ready && IsHot(HitKind::SvSavePush));
	const Color violet(colViolet);
	DrawGlyph(g, 0xE898, RectF(pr.X + S(14.0f), pr.Y, S(22.0f), bh), ready ? violet : Alpha(violet, 110), S(14.0f));
	DrawLine(g, pushText, m_fontButton.get(), RectF(pr.X + S(42.0f), pr.Y, pr.Width - S(50.0f), bh), ready ? pal.text : pal.muted);
	AddHit(ToCRect(pr), HitKind::SvSavePush);
	if (IsHot(HitKind::SvSavePush))
		SetTooltip(pr, LoadStr(IDS_WS_SAVE_PUSH_TIP));

	const float leftW = pr.X - S(16.0f) - x;
	if (leftW < S(90.0f))
		return;
	auto notice = [&](wchar_t glyph, const CString& text, const Color& color) {
		DrawGlyph(g, glyph, RectF(x, by, S(20.0f), bh), color, S(14.0f));
		const float th = MeasureWrapped(g, text, m_fontSmallBold.get(), leftW - S(28.0f));
		DrawWrapped(g, text, m_fontSmallBold.get(), x + S(28.0f), by + (std::max)(0.0f, (bh - th) / 2.0f), leftW - S(28.0f), color);
	};
	if (conflicts)
		notice(0xE7BA, LoadStr(IDS_WS_SAVE_CONFLICTS), Deep(Color(colRed)));
	else if (m_bMerging)
		notice(0xE946, LoadStr(IDS_WS_SAVE_MERGING), Deep(Color(colAmber)));
	else if (m_sUserName.IsEmpty())
		notice(0xE7BA, LoadStr(IDS_WS_SAVE_NONAME), Deep(Color(colAmber)));
	else
	{
		DrawAvatar(g, m_sUserName, m_sUserEmail, PointF(x + S(16.0f), by + bh / 2.0f), S(16.0f));
		const float tx = x + S(42.0f);
		DrawLine(g, m_sUserName, m_fontSmallBold.get(), RectF(tx, by + S(2.0f), leftW - S(42.0f), S(20.0f)), pal.text);
		DrawLine(g, LoadStr(IDS_WS_SAVE_HINT), m_fontSmall.get(), RectF(tx, by + S(21.0f), leftW - S(42.0f), S(18.0f)), pal.muted);
	}
}

// ---- Send (push) / Receive (pull) page ----

void CWorkspaceDlg::OpenSyncPage(bool push)
{
	if (m_state != State::Ready || !m_data)
		return;
	m_popAction = -1;
	if (m_bSaveOpen)
		CloseSavePage();
	if (m_syncPhase == SyncPhase::Running)
	{
		// a send/receive is still going: just show it again
		m_bSyncOpen = true;
		m_hot = Hit();
		StartAnimation();
		Invalidate(FALSE);
		return;
	}
	if (!m_bSyncOpen || m_bSyncPush != push)
		m_syncOpenedAt = GetTickCount64();
	m_bSyncOpen = true;
	m_bSyncPush = push;
	m_hot = Hit();
	SetFocus();
	CheckSync();
}

void CWorkspaceDlg::CloseSyncPage()
{
	if (!m_bSyncOpen)
		return;
	m_bSyncOpen = false;
	if (m_syncPhase != SyncPhase::Running)
	{
		++m_syncGeneration; // a check that still arrives is ignored
		m_syncPhase = SyncPhase::Ready;
	}
	m_hot = Hit();
	Invalidate(FALSE);
}

void CWorkspaceDlg::CheckSync()
{
	if (!m_bSyncOpen || m_syncPhase == SyncPhase::Running)
		return;
	m_syncPhase = SyncPhase::Checking;
	m_syncPhaseAt = GetTickCount64();
	m_syncOutput.Empty();
	m_sync.reset();
	m_syncScroll = 0.0f;
	const int generation = ++m_syncGeneration;
	auto git = std::make_unique<CGit>();
	git->m_IsUseGitDLL = false;
	git->m_CurrentDir = m_sRepo;
	git->m_Environment = g_Git.m_Environment; // same ssh client and password window as the rest of TortoiseGit
	const bool push = m_bSyncPush;
	const HWND hWnd = GetSafeHwnd();
	std::thread([hWnd, generation, push](std::unique_ptr<CGit> pGit) {
		std::unique_ptr<SyncInfo> res;
		try
		{
			res = LoadSyncInfo(*pGit, generation, push);
		}
		catch (...)
		{
			res = std::make_unique<SyncInfo>();
			res->generation = generation;
			res->push = push;
			res->reached = false;
			res->output = L"Unexpected error while talking to the server.";
		}
		if (::PostMessage(hWnd, WM_WS_SYNCINFO, 0, reinterpret_cast<LPARAM>(res.get())))
			res.release();
	}, std::move(git)).detach();
	StartAnimation();
	Invalidate(FALSE);
}

LRESULT CWorkspaceDlg::OnSyncInfo(WPARAM /*wParam*/, LPARAM lParam)
{
	std::unique_ptr<SyncInfo> res(reinterpret_cast<SyncInfo*>(lParam));
	if (!res || res->generation != m_syncGeneration || m_syncPhase != SyncPhase::Checking)
		return 0;
	m_sync = std::move(res);
	m_syncPhaseAt = GetTickCount64();
	if (!m_sync->reached)
	{
		m_syncPhase = SyncPhase::Failed;
		m_syncOutput = m_sync->output;
	}
	else
		m_syncPhase = SyncPhase::Ready;
	StartAnimation();
	Invalidate(FALSE);
	return 0;
}

void CWorkspaceDlg::SyncPrimaryAction()
{
	if (!m_bSyncOpen)
		return;
	if (m_syncPhase == SyncPhase::Failed)
	{
		CheckSync();
		return;
	}
	if (m_syncPhase != SyncPhase::Ready || !m_sync)
		return;
	switch (GetSyncMode(*m_sync))
	{
	case SyncMode::NoRemote:
		CloseSyncPage();
		RunProc(L"settings", m_sRepo, L"/page:gitremote");
		break;
	case SyncMode::Behind:
		OpenSyncPage(false);
		break;
	case SyncMode::Go:
		RunSyncAction();
		break;
	default:
		break;
	}
}

void CWorkspaceDlg::RunSyncAction()
{
	if (!m_sync || m_syncPhase != SyncPhase::Ready)
		return;
	m_syncPhase = SyncPhase::Running;
	m_syncPhaseAt = GetTickCount64();
	m_syncDoneCount = m_sync->total;
	const int generation = ++m_syncGeneration;
	auto git = std::make_unique<CGit>();
	git->m_IsUseGitDLL = false;
	git->m_CurrentDir = m_sRepo;
	git->m_Environment = g_Git.m_Environment;
	const bool push = m_sync->push;
	const CString remote = m_sync->remote;
	const CString branch = m_sync->branch;
	const bool hasUpstream = m_sync->hasUpstream;
	const HWND hWnd = GetSafeHwnd();
	std::thread([hWnd, generation, push, remote, branch, hasUpstream](std::unique_ptr<CGit> pGit) {
		std::unique_ptr<SyncResult> res;
		try
		{
			res = RunSync(*pGit, generation, push, remote, branch, hasUpstream);
		}
		catch (...)
		{
			res = std::make_unique<SyncResult>();
			res->generation = generation;
			res->output = L"Unexpected error while talking to the server.";
		}
		if (::PostMessage(hWnd, WM_WS_SYNCDONE, 0, reinterpret_cast<LPARAM>(res.get())))
			res.release();
	}, std::move(git)).detach();
	StartAnimation();
	Invalidate(FALSE);
}

LRESULT CWorkspaceDlg::OnSyncDone(WPARAM /*wParam*/, LPARAM lParam)
{
	std::unique_ptr<SyncResult> res(reinterpret_cast<SyncResult*>(lParam));
	if (!res || res->generation != m_syncGeneration)
		return 0;
	const bool push = m_bSyncPush;
	m_syncPhaseAt = GetTickCount64();
	if (res->ok)
	{
		m_syncPhase = SyncPhase::Ready;
		const int n = m_syncDoneCount;
		CloseSyncPage();
		if (push)
			ShowToast(n == 1 ? LoadStr(IDS_WS_SYNC_SENT1) : FormatStr(IDS_WS_SYNC_SENT, n));
		else
			ShowToast(n == 1 ? LoadStr(IDS_WS_SYNC_RECEIVED1) : FormatStr(IDS_WS_SYNC_RECEIVED, n));
	}
	else
	{
		m_syncPhase = SyncPhase::Failed;
		m_syncOutput = res->output;
		m_syncScroll = 0.0f;
		if (!m_bSyncOpen && m_state == State::Ready)
		{
			m_bSyncOpen = true; // show what went wrong
			m_syncOpenedAt = GetTickCount64();
		}
	}
	Reload(true);
	if (res->ok)
		m_sPendingSelection.Empty(); // show the newest commit after sending/receiving
	StartAnimation();
	Invalidate(FALSE);
	return 0;
}

UINT CWorkspaceDlg::SyncErrorText() const
{
	CString o = m_syncOutput;
	o.MakeLower();
	auto has = [&o](LPCWSTR s) { return o.Find(s) >= 0; };
	if (has(L"conflict"))
		return IDS_WS_SYNC_CONFLICT;
	if (has(L"would be overwritten") || has(L"commit your changes or stash") || has(L"unstaged changes") || has(L"uncommitted changes"))
		return IDS_WS_SYNC_LOCALCHANGES;
	if (has(L"[rejected]") || has(L"non-fast-forward") || has(L"fetch first") || has(L"failed to push some refs"))
		return IDS_WS_SYNC_REJECTED;
	if (has(L"does not appear to be a git repository") || has(L"could not resolve host") || has(L"timed out") || has(L"connection refused") || has(L"network is unreachable") || has(L"failed to connect"))
		return IDS_WS_SYNC_NETWORK;
	if (has(L"authentication failed") || has(L"permission denied") || has(L"could not read username") || has(L"could not read password") || has(L"returned error: 403") || has(L"returned error: 401") || has(L"access denied") || has(L"host key verification failed"))
		return IDS_WS_SYNC_AUTH;
	if (has(L"unable to access") || has(L"could not read from remote repository"))
		return IDS_WS_SYNC_NETWORK;
	return IDS_WS_SYNC_GENERIC;
}

void CWorkspaceDlg::LayoutSyncPage()
{
	CRect body = m_rcMain;
	body.top = m_rcMain.top + SI(58) + SI(14);
	m_rcSyncHero = body;
	m_rcSyncHero.bottom = m_rcSyncHero.top + SI(252);
	m_rcSyncList = body;
	m_rcSyncList.top = m_rcSyncHero.bottom + SI(16);
	m_rcSyncRows = m_rcSyncList;
	m_rcSyncRows.DeflateRect(SI(8), SI(60), SI(8), SI(10));
}

void CWorkspaceDlg::DrawPageTop(Gdiplus::Graphics& g, const Palette& pal, const CString& title, const CString& sub, HitKind back, HitKind advanced, const CString& advancedTip)
{
	CRect topRc = m_rcMain;
	topRc.bottom = topRc.top + SI(58);
	const RectF top = ToRectF(topRc);
	{
		const PointF c(top.X + S(21.0f), top.Y + S(27.0f));
		const bool hot = IsHot(back);
		FillCircle(g, c, S(21.0f), hot ? pal.hover : pal.card);
		StrokeCircle(g, c, S(21.0f), hot ? Alpha(pal.text, 90) : pal.border, S(1.0f));
		const RectF rc(c.X - S(21.0f), c.Y - S(21.0f), S(42.0f), S(42.0f));
		DrawGlyph(g, 0xE72B, rc, pal.text, S(15.0f));
		if (hot)
			SetTooltip(rc, LoadStr(IDS_WS_SAVE_BACK));
		AddHit(ToCRect(rc), back);
	}
	const CString adv = LoadStr(IDS_WS_SAVE_ADVANCED);
	const float advW = S(44.0f) + MeasureWidth(g, adv, m_fontSmallBold.get());
	const float textX = top.X + S(58.0f);
	const float textW = top.GetRight() - advW - S(16.0f) - textX;
	DrawLine(g, title, m_fontRepoTitle.get(), RectF(textX, top.Y + S(1.0f), textW, S(32.0f)), pal.text);
	DrawLine(g, sub, m_fontSmall.get(), RectF(textX, top.Y + S(34.0f), textW, S(20.0f)), pal.muted);
	const bool advHot = IsHot(advanced);
	const RectF advRc(top.GetRight() - advW, top.Y + S(12.0f), advW, S(30.0f));
	DrawSmallButton(g, pal, advRc.X, advRc.Y, 0xE713, adv, Color(colGray), advHot, 0, advanced, &topRc);
	if (advHot)
		SetTooltip(advRc, advancedTip);
}

void CWorkspaceDlg::DrawPrimaryButton(Gdiplus::Graphics& g, const Palette& pal, const RectF& rc, wchar_t glyph, const CString& text, const Color& color, bool enabled, bool busy, HitKind kind)
{
	const Color fill = enabled || busy ? color : Mix(color, pal.card, 0.6f);
	DrawButton(g, pal, ToCRect(rc), CString(), true, enabled && IsHot(kind), &fill);
	if (busy)
	{
		const float t = static_cast<float>(GetTickCount64() % 900) / 900.0f;
		Gdiplus::Pen pen(Color(0xFFFFFFFF), S(2.2f));
		pen.SetStartCap(Gdiplus::LineCapRound);
		pen.SetEndCap(Gdiplus::LineCapRound);
		g.DrawArc(&pen, rc.X + S(19.0f), rc.Y + rc.Height / 2.0f - S(8.0f), S(16.0f), S(16.0f), t * 360.0f, 270.0f);
	}
	else
		DrawGlyph(g, glyph, RectF(rc.X + S(16.0f), rc.Y, S(22.0f), rc.Height), Color(enabled ? 0xFFFFFFFF : 0xD0FFFFFF), S(15.0f));
	DrawLine(g, text, m_fontButton.get(), RectF(rc.X + S(46.0f), rc.Y, rc.Width - S(54.0f), rc.Height), Color(enabled || busy ? 0xFFFFFFFF : 0xD0FFFFFF));
	if (enabled)
		AddHit(ToCRect(rc), kind);
}

void CWorkspaceDlg::DrawSyncPage(Gdiplus::Graphics& g, const Palette& pal)
{
	if (!m_data)
		return;
	const ULONGLONG age = GetTickCount64() - m_syncOpenedAt;
	const float t = m_bReduceMotion ? 1.0f : Ease(age / 280.0f);
	const Gdiplus::GraphicsState state = g.Save();
	CRect clip = m_rcMain;
	clip.InflateRect(SI(20), SI(18), SI(20), SI(20));
	g.SetClip(ToRectF(clip));
	g.TranslateTransform((1.0f - t) * S(40.0f), 0.0f);

	CString server = L"…";
	if (m_sync && !m_sync->target.IsEmpty())
		server = m_sync->target;
	else if (m_sync && !m_sync->remote.IsEmpty())
		server = m_sync->remote;
	CString sub;
	sub.Format(LoadStr(IDS_WS_SYNC_SUB), static_cast<LPCWSTR>(m_data->branch), static_cast<LPCWSTR>(server));
	DrawPageTop(g, pal, LoadStr(m_bSyncPush ? IDS_WS_SYNC_PUSH_TITLE : IDS_WS_SYNC_PULL_TITLE), sub, HitKind::SyBack, HitKind::SyAdvanced, LoadStr(IDS_WS_SYNC_ADV_TIP));

	DrawSyncHero(g, pal);
	DrawSyncList(g, pal);
	g.Restore(state);
}

void CWorkspaceDlg::DrawSyncHero(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF card = ToRectF(m_rcSyncHero);
	FillRound(g, card, S(18.0f), pal.card);
	StrokeRound(g, card, S(18.0f), pal.border, S(1.0f));

	const bool push = m_bSyncPush;
	const Color color(push ? colViolet : colBlue);
	const ULONGLONG now = GetTickCount64();
	const bool busy = m_syncPhase == SyncPhase::Checking || m_syncPhase == SyncPhase::Running;
	const SyncMode mode = m_sync && m_syncPhase != SyncPhase::Failed ? GetSyncMode(*m_sync) : SyncMode::Go;

	// the two places: your computer on the left, the server on the right
	const float radius = S(34.0f);
	const float cy = card.Y + S(74.0f);
	const PointF me(card.X + S(110.0f), cy);
	const PointF server(card.GetRight() - S(110.0f), cy);
	auto node = [&](const PointF& c, wchar_t glyph, const CString& name, const CString& detail, const Color& tint) {
		FillCircle(g, c, radius + S(8.0f), Alpha(tint, pal.dark ? 26 : 20));
		FillCircle(g, c, radius, Soft(tint));
		StrokeCircle(g, c, radius, Alpha(tint, 150), S(1.5f));
		DrawGlyph(g, glyph, RectF(c.X - radius, c.Y - radius, radius * 2.0f, radius * 2.0f), Deep(tint), S(24.0f));
		const float w = S(200.0f);
		DrawLine(g, name, m_fontItemBold.get(), RectF(c.X - w / 2.0f, c.Y + radius + S(12.0f), w, S(22.0f)), pal.text, Gdiplus::StringAlignmentCenter);
		DrawLine(g, detail, m_fontSmall.get(), RectF(c.X - w / 2.0f, c.Y + radius + S(34.0f), w, S(18.0f)), pal.muted, Gdiplus::StringAlignmentCenter);
	};
	CString serverName = m_sync && !m_sync->target.IsEmpty() ? m_sync->target : (m_sync ? m_sync->remote : CString());
	if (m_sync && m_sync->push && m_sync->target.IsEmpty() && !m_sync->remote.IsEmpty())
		serverName = m_sync->remote + L"/" + m_sync->branch + L"  (" + LoadStr(IDS_WS_SYNC_NEWONSERVER) + L")";
	node(me, 0xE7F4, LoadStr(IDS_WS_SYNC_COMPUTER), m_data->branch, Color(push ? colViolet : colGreen));
	node(server, 0xE753, LoadStr(IDS_WS_SYNC_SERVER), serverName.IsEmpty() ? CString(L"…") : serverName, Color(push ? colGreen : colBlue));

	// the road between them
	const float x0 = me.X + radius + S(18.0f);
	const float x1 = server.X - radius - S(18.0f);
	{
		Gdiplus::Pen road(Alpha(color, busy ? 70 : 110), S(3.0f));
		road.SetStartCap(Gdiplus::LineCapRound);
		road.SetEndCap(Gdiplus::LineCapRound);
		if (mode == SyncMode::Nothing || mode == SyncMode::Detached || mode == SyncMode::NoRemote || mode == SyncMode::NotOnServer || m_syncPhase == SyncPhase::Failed)
			road.SetDashStyle(Gdiplus::DashStyleDot);
		g.DrawLine(&road, x0, cy, x1, cy);
		// arrow at the destination
		const float ax = push ? x1 : x0;
		const float dir = push ? 1.0f : -1.0f;
		Gdiplus::Pen arrow(Alpha(color, 170), S(3.0f));
		arrow.SetStartCap(Gdiplus::LineCapRound);
		arrow.SetEndCap(Gdiplus::LineCapRound);
		g.DrawLine(&arrow, ax, cy, ax - dir * S(9.0f), cy - S(8.0f));
		g.DrawLine(&arrow, ax, cy, ax - dir * S(9.0f), cy + S(8.0f));
	}
	if (busy && !m_bReduceMotion)
	{
		// little packages travelling along the road
		const float period = m_syncPhase == SyncPhase::Running ? 1100.0f : 1600.0f;
		const float tt = static_cast<float>(now % static_cast<ULONGLONG>(period)) / period;
		for (int i = 0; i < 4; ++i)
		{
			const float p = std::fmod(tt + i / 4.0f, 1.0f);
			const float x = push ? x0 + p * (x1 - x0) : x1 - p * (x1 - x0);
			const int a = static_cast<int>(std::sin(p * PI) * 255.0f);
			FillCircle(g, PointF(x, cy), S(6.0f), Alpha(color, a));
		}
	}

	// the badge in the middle: how many, all good, or a warning
	const PointF mid((x0 + x1) / 2.0f, cy);
	const float badgeR = S(24.0f);
	if (m_syncPhase == SyncPhase::Failed)
	{
		FillCircle(g, mid, badgeR, Color(colRed));
		DrawGlyph(g, 0xE711, RectF(mid.X - badgeR, mid.Y - badgeR, badgeR * 2.0f, badgeR * 2.0f), Color(0xFFFFFFFF), S(15.0f));
	}
	else if (m_syncPhase == SyncPhase::Ready && m_sync)
	{
		const float pop = m_bReduceMotion ? 1.0f : EaseOutBack((std::min)(1.0f, (now - m_syncPhaseAt) / 420.0f));
		const float r = badgeR * pop;
		if (mode == SyncMode::Nothing)
		{
			FillCircle(g, mid, r, Color(colGreen));
			DrawGlyph(g, 0xE73E, RectF(mid.X - r, mid.Y - r, r * 2.0f, r * 2.0f), Color(0xFFFFFFFF), S(18.0f) * pop);
		}
		else if (mode == SyncMode::Behind || mode == SyncMode::Detached || mode == SyncMode::NoRemote || mode == SyncMode::NotOnServer)
		{
			FillCircle(g, mid, r, Color(colAmber));
			DrawGlyph(g, 0xE7BA, RectF(mid.X - r, mid.Y - r, r * 2.0f, r * 2.0f), Color(0xFFFFFFFF), S(16.0f) * pop);
		}
		else
		{
			FillCircle(g, mid, r + S(5.0f), Alpha(color, 50));
			FillCircle(g, mid, r, color);
			CString n;
			n.Format(L"%d", m_sync->total);
			Gdiplus::Font font(m_family.get(), (m_sync->total > 99 ? S(14.0f) : S(18.0f)) * pop, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
			DrawLine(g, n, &font, RectF(mid.X - r, mid.Y - r, r * 2.0f, r * 2.0f), Color(0xFFFFFFFF), Gdiplus::StringAlignmentCenter);
		}
	}

	// bottom: what this means, and the big button
	const float x = card.X + S(24.0f);
	const float w = card.Width - S(48.0f);
	const float by = card.GetBottom() - S(64.0f);
	const float bh = S(44.0f);
	{
		Gdiplus::Pen sep(pal.border, S(1.0f));
		g.DrawLine(&sep, card.X + S(1.0f), by - S(14.0f), card.GetRight() - S(1.0f), by - S(14.0f));
	}

	CString btnText;
	wchar_t btnGlyph = push ? 0xE898 : 0xE896;
	bool btnEnabled = false;
	Color btnColor = color;
	HitKind btnKind = HitKind::SyGo;
	wchar_t noteGlyph = 0;
	CString note;
	Color noteColor = pal.muted;

	if (m_syncPhase == SyncPhase::Checking)
	{
		btnText = LoadStr(IDS_WS_SYNC_CHECKING);
		note = LoadStr(IDS_WS_SYNC_CHECKING);
		noteGlyph = 0xE895;
	}
	else if (m_syncPhase == SyncPhase::Running)
	{
		btnText = LoadStr(push ? IDS_WS_SYNC_SENDING : IDS_WS_SYNC_RECEIVING);
	}
	else if (m_syncPhase == SyncPhase::Failed)
	{
		btnText = LoadStr(IDS_WS_SYNC_RETRY);
		btnGlyph = 0xE72C;
		btnEnabled = true;
		btnColor = Color(colRed);
		btnKind = HitKind::SyRetry;
		note = LoadStr(SyncErrorText());
		noteGlyph = 0xE7BA;
		noteColor = Deep(Color(colRed));
	}
	else if (m_sync)
	{
		const int total = m_sync->total;
		switch (mode)
		{
		case SyncMode::Detached:
			btnText = LoadStr(push ? IDS_WS_SYNC_SEND_BTN1 : IDS_WS_SYNC_RECV_BTN1);
			note = LoadStr(IDS_WS_SYNC_DETACHED);
			noteGlyph = 0xE7BA;
			noteColor = Deep(Color(colAmber));
			break;
		case SyncMode::NoRemote:
			btnText = LoadStr(IDS_WS_SYNC_SETTINGS);
			btnGlyph = 0xE713;
			btnEnabled = true;
			btnKind = HitKind::SySettings;
			note = LoadStr(IDS_WS_SYNC_NOREMOTE);
			noteGlyph = 0xE7BA;
			noteColor = Deep(Color(colAmber));
			break;
		case SyncMode::Behind:
		{
			btnText = LoadStr(IDS_WS_SYNC_GOTORECEIVE);
			btnGlyph = 0xE896;
			btnEnabled = true;
			btnColor = Color(colBlue);
			btnKind = HitKind::SySwitch;
			note = m_sync->behind == 1 ? LoadStr(IDS_WS_SYNC_BEHIND1) : FormatStr(IDS_WS_SYNC_BEHIND, m_sync->behind);
			noteGlyph = 0xE7BA;
			noteColor = Deep(Color(colAmber));
			break;
		}
		case SyncMode::NotOnServer:
			btnText = LoadStr(IDS_WS_SYNC_RECV_BTN1);
			note = LoadStr(IDS_WS_SYNC_NOTONSERVER);
			noteGlyph = 0xE946;
			break;
		case SyncMode::Nothing:
			btnText = push ? FormatStr(IDS_WS_SYNC_SEND_BTN, 0) : FormatStr(IDS_WS_SYNC_RECV_BTN, 0);
			note = LoadStr(push ? IDS_WS_SYNC_NOTHING_SEND : IDS_WS_SYNC_NOTHING_RECV);
			noteGlyph = 0xE73E;
			noteColor = Deep(Color(colGreen));
			break;
		case SyncMode::Go:
			btnEnabled = true;
			if (push)
				btnText = total == 1 ? LoadStr(IDS_WS_SYNC_SEND_BTN1) : FormatStr(IDS_WS_SYNC_SEND_BTN, total);
			else
				btnText = total == 1 ? LoadStr(IDS_WS_SYNC_RECV_BTN1) : FormatStr(IDS_WS_SYNC_RECV_BTN, total);
			if (push && m_sync->target.IsEmpty())
			{
				note = LoadStr(IDS_WS_SYNC_NEWBRANCH);
				noteGlyph = 0xE946;
			}
			else if (!push && m_sync->ahead > 0)
			{
				note = m_sync->ahead == 1 ? LoadStr(IDS_WS_SYNC_DIVERGED1) : FormatStr(IDS_WS_SYNC_DIVERGED, m_sync->ahead);
				noteGlyph = 0xE946;
				noteColor = Deep(Color(colAmber));
			}
			else if (!push && !m_data->wip.empty())
			{
				note = LoadStr(IDS_WS_SYNC_DIRTY);
				noteGlyph = 0xE946;
			}
			break;
		}
	}

	const float bw = (std::max)(S(170.0f), MeasureWidth(g, btnText, m_fontButton.get()) + S(72.0f));
	const RectF br(x + w - bw, by, bw, bh);
	DrawPrimaryButton(g, pal, br, btnGlyph, btnText, btnColor, btnEnabled && !busy, m_syncPhase == SyncPhase::Running || m_syncPhase == SyncPhase::Checking, btnKind);

	const float leftW = br.X - S(20.0f) - x;
	if (!note.IsEmpty() && leftW > S(100.0f))
	{
		if (noteGlyph)
			DrawGlyph(g, noteGlyph, RectF(x, by, S(20.0f), bh), noteColor, S(15.0f));
		const float tx = x + (noteGlyph ? S(30.0f) : 0.0f);
		const float tw = leftW - (tx - x);
		const float th = MeasureWrapped(g, note, m_fontSmallBold.get(), tw);
		DrawWrapped(g, note, m_fontSmallBold.get(), tx, by + (std::max)(-S(6.0f), (bh - th) / 2.0f), tw, noteColor);
	}
}

void CWorkspaceDlg::DrawSyncList(Gdiplus::Graphics& g, const Palette& pal)
{
	const RectF card = ToRectF(m_rcSyncList);
	if (card.Height < S(80.0f))
		return;
	FillRound(g, card, S(16.0f), pal.card);
	StrokeRound(g, card, S(16.0f), pal.border, S(1.0f));
	const float x = card.X + S(20.0f);
	const float w = card.Width - S(40.0f);
	const bool push = m_bSyncPush;
	const Color color(push ? colViolet : colBlue);
	const RectF rows = ToRectF(m_rcSyncRows);

	// the failure: show exactly what git said
	if (m_syncPhase == SyncPhase::Failed)
	{
		DrawGlyph(g, 0xE756, RectF(x, card.Y + S(18.0f), S(22.0f), S(24.0f)), Deep(Color(colRed)), S(15.0f));
		DrawLine(g, LoadStr(IDS_WS_SYNC_DETAILS), m_fontDetailTitle.get(), RectF(x + S(32.0f), card.Y + S(17.0f), w - S(32.0f), S(26.0f)), pal.text);
		const Gdiplus::GraphicsState st = g.Save();
		g.IntersectClip(rows);
		CString text = m_syncOutput.IsEmpty() ? CString(L"(git did not say anything)") : m_syncOutput;
		text.Replace(L"\r\n", L"\n");
		const float th = MeasureWrapped(g, text, m_fontMono.get(), rows.Width - S(28.0f));
		m_syncContent = th + S(24.0f);
		const RectF box(rows.X + S(4.0f), rows.Y - m_syncScroll, rows.Width - S(8.0f), (std::max)(rows.Height, th + S(24.0f)));
		FillRound(g, box, S(10.0f), pal.dark ? Color(0xFF181818) : Mix(pal.bg, pal.card, 0.4f));
		DrawWrapped(g, text, m_fontMono.get(), box.X + S(14.0f), box.Y + S(12.0f), box.Width - S(28.0f), pal.text);
		g.Restore(st);
		return;
	}

	DrawGlyph(g, push ? 0xE898 : 0xE896, RectF(x, card.Y + S(18.0f), S(22.0f), S(24.0f)), Deep(color), S(15.0f));
	const CString title = LoadStr(push ? IDS_WS_SYNC_TOSEND : IDS_WS_SYNC_TORECEIVE);
	DrawLine(g, title, m_fontDetailTitle.get(), RectF(x + S(32.0f), card.Y + S(17.0f), w - S(32.0f), S(26.0f)), pal.text);
	if (m_sync && m_syncPhase != SyncPhase::Checking && m_sync->total > 0)
	{
		const float tw = MeasureWidth(g, title, m_fontDetailTitle.get());
		CString n;
		n.Format(L"%d", m_sync->total);
		const float cw = MeasureWidth(g, n, m_fontPill.get()) + S(16.0f);
		const RectF chip(x + S(42.0f) + tw, card.Y + S(19.0f), cw, S(22.0f));
		FillRound(g, chip, S(11.0f), Soft(color));
		DrawLine(g, n, m_fontPill.get(), chip, Deep(color), Gdiplus::StringAlignmentCenter);
	}
	{
		Gdiplus::Pen sep(pal.border, S(1.0f));
		g.DrawLine(&sep, card.X + S(1.0f), rows.Y - S(6.0f), card.GetRight() - S(1.0f), rows.Y - S(6.0f));
	}

	const Gdiplus::GraphicsState st = g.Save();
	g.IntersectClip(rows);
	const float rh = S(56.0f);
	const ULONGLONG now = GetTickCount64();

	if (m_syncPhase == SyncPhase::Checking || !m_sync)
	{
		// soft placeholder rows while the server answers
		const float pulse = m_bReduceMotion ? 0.5f : 0.5f + 0.5f * std::sin(static_cast<float>(now % 1400) / 1400.0f * 2.0f * PI);
		const Color shade = Mix(pal.border, pal.hover, pulse);
		for (int i = 0; i < 3; ++i)
		{
			const float y = rows.Y + i * rh;
			FillCircle(g, PointF(rows.X + S(28.0f), y + rh / 2.0f), S(15.0f), shade);
			FillRound(g, RectF(rows.X + S(56.0f), y + S(14.0f), rows.Width * (0.55f - i * 0.08f), S(12.0f)), S(6.0f), shade);
			FillRound(g, RectF(rows.X + S(56.0f), y + S(33.0f), rows.Width * 0.25f, S(10.0f)), S(5.0f), shade);
		}
		m_syncContent = 0.0f;
		g.Restore(st);
		return;
	}

	if (m_sync->commits.empty())
	{
		// nothing in the list: a calm empty state
		m_syncContent = 0.0f;
		const SyncMode mode = GetSyncMode(*m_sync);
		const bool good = mode == SyncMode::Nothing;
		const Color tint = good ? Color(colGreen) : pal.muted;
		const PointF c(rows.X + rows.Width / 2.0f, rows.Y + (std::min)(rows.Height / 2.0f - S(20.0f), S(70.0f)));
		FillCircle(g, c, S(30.0f), good ? Soft(tint) : pal.hover);
		DrawGlyph(g, good ? 0xE73E : (push ? 0xE898 : 0xE896), RectF(c.X - S(30.0f), c.Y - S(30.0f), S(60.0f), S(60.0f)), good ? Deep(tint) : pal.muted, S(22.0f));
		const CString main = good ? LoadStr(push ? IDS_WS_SYNC_NOTHING_SEND : IDS_WS_SYNC_NOTHING_RECV) : CString();
		if (!main.IsEmpty())
			DrawLine(g, main, m_fontItemBold.get(), RectF(rows.X, c.Y + S(42.0f), rows.Width, S(22.0f)), pal.text, Gdiplus::StringAlignmentCenter);
		DrawLine(g, LoadStr(IDS_WS_SYNC_NOTHING_SUB), m_fontSmall.get(), RectF(rows.X, c.Y + S(66.0f), rows.Width, S(20.0f)), pal.muted, Gdiplus::StringAlignmentCenter);
		g.Restore(st);
		return;
	}

	const int count = static_cast<int>(m_sync->commits.size());
	const bool more = m_sync->total > count;
	m_syncContent = (count + (more ? 1 : 0)) * rh;
	const float maxScroll = (std::max)(0.0f, m_syncContent - rows.Height);
	m_syncScroll = std::clamp(m_syncScroll, 0.0f, maxScroll);
	const float since = static_cast<float>(now - m_syncPhaseAt);
	for (int i = 0; i < count; ++i)
	{
		const float y = rows.Y + i * rh - m_syncScroll;
		if (y + rh < rows.Y || y > rows.GetBottom())
			continue;
		const float appear = m_bReduceMotion ? 1.0f : Ease(std::clamp((since - i * 40.0f) / 260.0f, 0.0f, 1.0f));
		const float dx = (1.0f - appear) * S(16.0f);
		const auto& c = m_sync->commits[i];
		const RectF row(rows.X + dx, y, rows.Width, rh);
		if (i + 1 < count || more)
		{
			Gdiplus::Pen line(Alpha(pal.border, 160), S(1.0f));
			g.DrawLine(&line, row.X + S(56.0f), row.GetBottom() - S(0.5f), row.GetRight() - S(12.0f), row.GetBottom() - S(0.5f));
		}
		DrawAvatar(g, c.author, c.email, PointF(row.X + S(28.0f), y + rh / 2.0f), S(15.0f));
		const CString hash = c.hash.Left(8);
		const float hw = MeasureWidth(g, hash, m_fontMono.get()) + S(8.0f);
		const float textW = row.Width - S(56.0f) - hw - S(20.0f);
		DrawLine(g, c.subject, m_fontItemBold.get(), RectF(row.X + S(56.0f), y + S(9.0f), textW, S(21.0f)), Alpha(pal.text, static_cast<int>(255 * appear)));
		DrawLine(g, c.author + L"  ·  " + RelativeTime(c.time), m_fontSmall.get(), RectF(row.X + S(56.0f), y + S(30.0f), textW, S(18.0f)), pal.muted);
		DrawLine(g, hash, m_fontMono.get(), RectF(row.GetRight() - hw - S(12.0f), y, hw, rh), pal.muted, Gdiplus::StringAlignmentFar);
	}
	if (more)
	{
		const float y = rows.Y + count * rh - m_syncScroll;
		CString s;
		s.Format(LoadStr(IDS_WS_SYNC_MORE), m_sync->total - count);
		DrawLine(g, s, m_fontSmallBold.get(), RectF(rows.X + S(56.0f), y, rows.Width - S(70.0f), rh), pal.muted);
	}
	g.Restore(st);

	// a thin scrollbar when the list is longer than the card
	if (maxScroll > 0.0f)
	{
		const float trackH = rows.Height;
		const float thumbH = (std::max)(S(30.0f), trackH * rows.Height / m_syncContent);
		const float thumbY = rows.Y + (trackH - thumbH) * (m_syncScroll / maxScroll);
		FillRound(g, RectF(rows.GetRight() - S(6.0f), thumbY, S(4.0f), thumbH), S(2.0f), Alpha(pal.muted, 110));
	}
}
