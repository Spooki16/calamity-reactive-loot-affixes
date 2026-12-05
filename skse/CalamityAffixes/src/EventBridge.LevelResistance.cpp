#include "CalamityAffixes/EventBridge.h"
#include "CalamityAffixes/ModPolicy.h"

#include <array>
#include <cmath>

// Itemization phase 5: fire, frost and shock resistance fall 1% per player
// level, with no floor. Like the bow draw speed, the runtime adds it to the
// actor values on its tick, takes it off before every save and forgets it on
// load, so a save never carries it and uninstalling leaves nothing behind.

namespace CalamityAffixes
{
	namespace
	{
		constexpr std::array<RE::ActorValue, 3> kPenalisedResistances{
			RE::ActorValue::kResistFire,
			RE::ActorValue::kResistFrost,
			RE::ActorValue::kResistShock,
		};

		void AddToResistances(RE::PlayerCharacter* a_player, float a_delta)
		{
			auto* avOwner = a_player ? a_player->AsActorValueOwner() : nullptr;
			if (!avOwner || a_delta == 0.0f) {
				return;
			}
			for (const auto av : kPenalisedResistances) {
				avOwner->ModActorValue(av, a_delta);
			}
		}
	}

	void EventBridge::SyncLevelResistancePenalty()
	{
		if (!_levelResistReady.load(std::memory_order_relaxed)) {
			return;
		}
		const std::scoped_lock lock(_stateMutex);
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) {
			return;
		}
		const bool enabled = _configLoaded && _runtimeSettings.enabled.load(std::memory_order_relaxed);
		const float desired = enabled ? LevelResistancePenalty(player->GetLevel()) : 0.0f;
		if (std::abs(desired - _levelResistApplied) < 0.01f) {
			return;
		}
		AddToResistances(player, desired - _levelResistApplied);
		SKSE::log::info(
			"CalamityAffixes: level resistance penalty {:.0f}% -> {:.0f}% (level {}).",
			_levelResistApplied,
			desired,
			player->GetLevel());
		_levelResistApplied = desired;
	}

	void EventBridge::RemoveLevelResistancePenalty()
	{
		const std::scoped_lock lock(_stateMutex);
		if (_levelResistApplied != 0.0f) {
			AddToResistances(RE::PlayerCharacter::GetSingleton(), -_levelResistApplied);
		}
		_levelResistApplied = 0.0f;
	}

	void EventBridge::ForgetLevelResistancePenalty() noexcept
	{
		// A load replaces the player with the saved one, which never carries it.
		_levelResistApplied = 0.0f;
	}
}
