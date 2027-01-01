/**
 * StudioRibbon.h
 *
 * Which ribbon backend this Studio build uses. Decision and
 * rationale: docs/linux-ribbon.md (2027-01-01). Linux Studio has
 * two switchable backends, chosen at configure time by
 * RBX_STUDIO_RIBBON in RobloxStudio/CMakeLists.txt:
 *
 *   native (default) -- plain Qt toolbars/menus, QTitanRibbon
 *                       sources excluded, nothing Qtitan linked.
 *   qtitan (opt-in)  -- the existing QTitanRibbon main window,
 *                       linked against a builder-supplied archive.
 *
 * The CMake target defines exactly one of RBX_STUDIO_RIBBON_NATIVE
 * / RBX_STUDIO_RIBBON_QTITAN. Code that needs to know asks here
 * instead of open-coding the defines, so the spelling lives in one
 * place. This header deliberately includes no Qt and no Qtitan
 * header: it must stay includable from the native build, where
 * QTitanRibbon/include is not even on the include path, and from
 * translation units that cannot take Qt headers.
 *
 * Windows/macOS are unaffected: their IDE projects
 * (RobloxStudio.vcxproj / .xcodeproj) do not list this header and
 * keep building the QTitanRibbon main window as before. The
 * _WIN32/__APPLE__ default below only keeps the answer truthful if
 * the header is ever included there without the CMake defines; it
 * changes nothing in those builds.
 */

#pragma once

namespace StudioRibbon
{

enum Backend
{
	BackendNative,
	BackendQtitan
};

inline Backend backend()
{
#if defined(RBX_STUDIO_RIBBON_QTITAN)
	return BackendQtitan;
#elif defined(RBX_STUDIO_RIBBON_NATIVE)
	return BackendNative;
#elif defined(_WIN32) || defined(__APPLE__)
	// IDE builds: QTitanRibbon main window, as always.
	return BackendQtitan;
#else
	// Linux without the CMake define (e.g. a stray standalone
	// compile): the documented default is the native toolbar.
	return BackendNative;
#endif
}

inline bool usesQtitanRibbon()
{
	return backend() == BackendQtitan;
}

inline const char* backendName()
{
	return usesQtitanRibbon() ? "qtitan" : "native";
}

} // namespace StudioRibbon
