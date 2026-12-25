#pragma once

#include "starboard_title_hooks.h"

#include <string_view>

namespace StarboardTitle {

void OnNsmb2SettingChanged(std::string_view key, int valueIndex) noexcept;
[[nodiscard]] bool IsNsmb2GameplayHapticsSuppressed() noexcept;
[[nodiscard]] StarboardCtr::TitleSettingsProvider MakeNsmb2SettingsProvider() noexcept;
[[nodiscard]] StarboardCtr::TitleCheatsProvider MakeNsmb2CheatsProvider() noexcept;
[[nodiscard]] StarboardCtr::TitleNativeOverlayProvider MakeNsmb2NativeOverlayProvider() noexcept;
[[nodiscard]] StarboardCtr::CutsceneSkipProvider MakeNsmb2CutsceneSkipProvider() noexcept;

} // namespace StarboardTitle
