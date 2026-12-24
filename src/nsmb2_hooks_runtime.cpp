#include "nsmb2_hooks_entry.h"

namespace StarboardTitle {

void OnNsmb2SettingChanged(std::string_view /*key*/, int /*valueIndex*/) noexcept {}

StarboardCtr::TitleSettingsProvider MakeNsmb2SettingsProvider() noexcept {
    StarboardCtr::TitleSettingsProvider provider{};
    provider.OnSettingChanged = &OnNsmb2SettingChanged;
    return provider;
}

} // namespace StarboardTitle
