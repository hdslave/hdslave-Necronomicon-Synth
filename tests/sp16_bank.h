// The SP-16 bank follows the six original keys. Keep discovery, rhythm tests and audio references in sync.
#pragma once

struct BankPatch
{
    const char* name;
    const char* key;
    int first, second;
    unsigned row1, row2; // Bits 0..3 select the wheels feeding each sequencer.
    bool exclusive;
    int third = 5, fourth = 7;
};

inline constexpr BankPatch sp16Bank[] = {
    { "Undertow", "undertow", 2, 4, 3, 3, true },
    { "Dub Chapel", "dub-chapel", 6, 8, 3, 3, false },
    { "Bell Foundry", "bell-foundry", 8, 3, 1, 2, false },
    { "Cross Current", "cross-current", 3, 2, 5, 10, true, 8, 4 },
    { "5 Underpass", "5-underpass", 1, 5, 3, 3, true },
    { "5 Switchback", "5-switchback", 1, 5, 3, 3, true },
    { "5 Low Toms", "5-low-toms", 1, 5, 3, 3, true },
    { "5 Eclipse", "5-eclipse", 1, 5, 3, 12, true, 2, 10 },
    { "3x4 Kiln", "3x4-kiln", 3, 4, 1, 2, false },
    { "3x5 Vault", "3x5-vault", 3, 5, 1, 2, false },
    { "7x2 Relay", "7x2-relay", 7, 2, 1, 2, false },
    { "4x9 Wake", "4x9-wake", 4, 9, 1, 2, false },
};
