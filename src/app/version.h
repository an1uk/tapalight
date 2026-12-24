// The version, for the program, its file's properties and the installer (build.ps1 reads the three numbers here),
// and the two links in the About box.
#pragma once

#define TL_MAJOR 0
#define TL_MINOR 7
#define TL_PATCH 1

#define TL_AS_TEXT(x) #x
#define TL_TEXT(x) TL_AS_TEXT(x)
#define TL_VERSION TL_TEXT(TL_MAJOR.TL_MINOR.TL_PATCH)

#define TL_SOURCE_LINK "https://github.com/an1uk/tapalight"
#define TL_SUPPORT_LINK "https://ko-fi.com/an1uk"
