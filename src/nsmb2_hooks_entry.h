#pragma once

// Thin non-template entry point for New Super Mario Bros. 2 runtime hooks so
// edits to title runtime behaviour recompile only nsmb2_hooks_runtime.o
// instead of the shared runtime translation unit.

#include "starboard_title_hooks.h"

#include <string_view>

namespace StarboardTitle {

void OnNsmb2SettingChanged(std::string_view key, int valueIndex) noexcept;
[[nodiscard]] StarboardCtr::TitleSettingsProvider MakeNsmb2SettingsProvider() noexcept;
[[nodiscard]] StarboardCtr::TitleCheatsProvider MakeNsmb2CheatsProvider() noexcept;
[[nodiscard]] StarboardCtr::TitleNativeOverlayProvider MakeNsmb2NativeOverlayProvider() noexcept;

} // namespace StarboardTitle
