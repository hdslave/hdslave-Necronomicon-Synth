// The SP-16 bank follows the six original keys. Keep discovery, rhythm tests and audio references in sync.
#pragma once

struct BankPatch
{
    const char* name;
    const char* key;
    int first, second;
};

inline constexpr BankPatch sp16Bank[] = {
    { "Felt Keys", "felt-keys", 8, 8 },
    { "Low Lantern", "low-lantern", 4, 4 },
    { "Dusk Chords", "dusk-chords", 16, 8 },
    { "Still Air", "still-air", 16, 12 },
    { "5 Underpass", "5-underpass", 1, 5 },
    { "5 Cold Dub", "5-cold-dub", 1, 5 },
    { "5 Piston", "5-piston", 1, 5 },
    { "5 Night Shift", "5-night-shift", 1, 5 },
    { "3x4 Kiln", "3x4-kiln", 3, 4 },
    { "3x5 Vault", "3x5-vault", 3, 5 },
    { "4x7 Tunnel", "4x7-tunnel", 4, 7 },
    { "5x8 Silo", "5x8-silo", 5, 8 },
};
