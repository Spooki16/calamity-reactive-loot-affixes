// Compile-time checks for DropPolicy.h (itemization phase 4).
#include "CalamityAffixes/DropPolicy.h"

using namespace CalamityAffixes;

static_assert(kDropRarePct == 15u);
static_assert(DropRarityForRoll(0u) == ItemRarity::kNormal);
static_assert(DropRarityForRoll(49u) == ItemRarity::kNormal);
static_assert(DropRarityForRoll(50u) == ItemRarity::kMagic);
static_assert(DropRarityForRoll(84u) == ItemRarity::kMagic);
static_assert(DropRarityForRoll(85u) == ItemRarity::kRare);
static_assert(DropRarityForRoll(99u) == ItemRarity::kRare);

static_assert(!DropsUnidentified(ItemRarity::kNormal));
static_assert(DropsUnidentified(ItemRarity::kMagic) && DropsUnidentified(ItemRarity::kRare));

static_assert(VendorIdentifyCost(ItemRarity::kNormal) == 0);
static_assert(VendorIdentifyCost(ItemRarity::kMagic) == 0, "vendor identification is free");
static_assert(VendorIdentifyCost(ItemRarity::kRare) == 0);

// First open: everything rolls. Reopen: nothing new. Respawn or deposit: only the new copies.
static_assert(ResolveContainerPlainRoll(3, 0).toRoll == 3);
static_assert(ResolveContainerPlainRoll(3, 3).toRoll == 0);
static_assert(ResolveContainerPlainRoll(5, 3).toRoll == 2);
// The player took two plain copies: the ledger follows the count down.
static_assert(ResolveContainerPlainRoll(1, 3).toRoll == 0 && ResolveContainerPlainRoll(1, 3).ledgerAfterTake == 1);
static_assert(ResolveContainerPlainRoll(-1, 2).toRoll == 0);
