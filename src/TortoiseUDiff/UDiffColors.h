// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2014, 2020 - TortoiseSVN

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

// Modern, GitHub-like palette (same as TortoiseGitMerge, cf. src/TortoiseMerge/DiffColors.h).
// These are only defaults: colors configured by the user in the registry take precedence.
#define UDIFF_COLORTEXT         RGB(0x1F, 0x23, 0x28)
#define UDIFF_COLORLINENUMBER   RGB(0x6E, 0x77, 0x81)

#define UDIFF_COLORFORECOMMAND  UDIFF_COLORTEXT
#define UDIFF_COLORFOREPOSITION RGB(0x09, 0x69, 0xDA)
#define UDIFF_COLORFOREHEADER   UDIFF_COLORTEXT
#define UDIFF_COLORFORECOMMENT  RGB(0x65, 0x6D, 0x76)
#define UDIFF_COLORFOREADDED    UDIFF_COLORTEXT
#define UDIFF_COLORFOREREMOVED  UDIFF_COLORTEXT

#define UDIFF_COLORBACKCOMMAND  RGB(0xF6, 0xF8, 0xFA)
#define UDIFF_COLORBACKPOSITION RGB(0xDD, 0xF4, 0xFF)
#define UDIFF_COLORBACKHEADER   RGB(0xF6, 0xF8, 0xFA)
#define UDIFF_COLORBACKCOMMENT  ::GetSysColor(COLOR_WINDOW)
#define UDIFF_COLORBACKADDED    RGB(0xE6, 0xFF, 0xEC)
#define UDIFF_COLORBACKREMOVED  RGB(0xFF, 0xEB, 0xE9)

const COLORREF UDiffTextColorDark = RGB(0xE6, 0xED, 0xF3);
const COLORREF UDiffBackColorDark = 0x202020; // cf. Theme.h
const COLORREF UDiffLineNumberColorDark = RGB(0x8B, 0x94, 0x9E);

#define UDIFF_COLORFORECOMMAND_DARK UDiffTextColorDark
#define UDIFF_COLORFOREPOSITION_DARK RGB(0x79, 0xC0, 0xFF)
#define UDIFF_COLORFOREHEADER_DARK UDiffTextColorDark
#define UDIFF_COLORFORECOMMENT_DARK RGB(0x8B, 0x94, 0x9E)
#define UDIFF_COLORFOREADDED_DARK UDiffTextColorDark
#define UDIFF_COLORFOREREMOVED_DARK UDiffTextColorDark

#define UDIFF_COLORBACKCOMMAND_DARK RGB(0x16, 0x1B, 0x22)
#define UDIFF_COLORBACKPOSITION_DARK RGB(0x1C, 0x2B, 0x40)
#define UDIFF_COLORBACKHEADER_DARK RGB(0x16, 0x1B, 0x22)
#define UDIFF_COLORBACKCOMMENT_DARK UDiffBackColorDark
#define UDIFF_COLORBACKADDED_DARK RGB(0x1E, 0x36, 0x26)
#define UDIFF_COLORBACKREMOVED_DARK RGB(0x3D, 0x24, 0x26)
