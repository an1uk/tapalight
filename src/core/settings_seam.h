// For settings.cpp and its tests only: a test acts between the last check and the replacing of a settings
// file, or stands in for a replace that fails halfway.
#pragma once

namespace tl::seam {

// ReplaceFileW: `replacement` takes the place of `target`, and what was there is renamed `backup`. False,
// with the Windows error set, on failure.
extern bool (*replaceFile)(const wchar_t *target, const wchar_t *replacement, const wchar_t *backup);

}  // namespace tl::seam
