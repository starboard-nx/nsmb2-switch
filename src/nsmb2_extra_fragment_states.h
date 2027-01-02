#pragma once

// Captured New Super Mario Bros. 2 PICA fragment register states for offline/
// on-console v9 shader precompilation (shadercache/extra_fragment_states.txt).
//
// NSMB2's 2D layout renderer (Title, File Select, World Map, and Course Entry)
// configures 5 multi-stage TEV combiner states with combiner_buffer blending
// and 2x alpha scaling, and 3D world rendering uses 1 additional color_format=3
// multi-stage combiner state (captured from a 2+ hour real Switch session) that
// static .bcmdl/.cgfx material scanning does not discover on its own. Seeding
// these 6 captured states with priority weight=50000 before
// RunSwitchShaderPrecompileIfNeeded() lets shader precompilation cover them
// ahead of time without invalidating existing compatible Switch shader packs.

#include <string_view>

namespace StarboardTitle {

inline constexpr std::string_view kNsmb2ExtraFragmentStatesManagedPrefix =
    "# nsmb2-extra-fragment-states v";
inline constexpr std::string_view kNsmb2ExtraFragmentStatesBanner =
    "# nsmb2-extra-fragment-states v2";

inline constexpr std::string_view kNsmb2ExtraFragmentStatesText =
    "# nsmb2-extra-fragment-states v2\n"
    "nsmb2_ui_00 080=11003 0d8=3034e 0d9=22 0da=8 0f0=fde0fde 0f2=40004 0f8=f000f0 0fa=10001 weight=50000\n"
    "nsmb2_ui_01 080=11003 0d8=303e4 0d9=22 0da=8 0f0=fde0fde 0f2=40004 0f8=f000f0 0fa=10001 weight=50000\n"
    "nsmb2_ui_02 080=11003 0d8=430004 0da=10000 0f0=fde0fde 0f2=40004 0f8=f000f0 0fa=10001 weight=50000\n"
    "nsmb2_ui_03 080=11003 0d0=340034 0d1=2 0d2=10001 0d8=f4e0f4e 0d9=1003 0da=80008 0f0=fde0fde 0f2=40004 0f8=f000f0 0fa=10001 weight=50000\n"
    "nsmb2_ui_04 080=11003 0c0=0 0f0=340fff 0f2=10000 0f4=10000 0f8=ffe0004 0f9=2000 0fa=40000 weight=50000\n"
    "nsmb2_world_05 080=3 0e0=400 104=10 0c0=e3001e2 0c1=3 0c2=10008 0c8=e1f0ff3 0ca=1 0d0=e1f0eef 0d2=3 0d8=e1f0f24 0da=8 0f0=e1f0fe0 0f2=9 0f8=e1f0fff 0fa=8 0fc=1 color_format=3 weight=50000\n";

} // namespace StarboardTitle
