		class SlowPrismaTickProbe final
		{
		public:
			explicit SlowPrismaTickProbe(std::chrono::steady_clock::time_point a_started) noexcept :
				_started(a_started)
			{}

			~SlowPrismaTickProbe()
			{
				const auto finished = std::chrono::steady_clock::now();
				const auto elapsed = finished - _started;
				if (elapsed < kSlowTickThreshold) {
					return;
				}

				PrismaTelemetryController::RecordSlowTick();
				if (g_nextSlowTickLogAt.time_since_epoch().count() != 0 &&
					finished < g_nextSlowTickLogAt) {
					return;
				}
				g_nextSlowTickLogAt = finished + kSlowTickLogInterval;

				const auto elapsedMs = std::chrono::duration<double, std::milli>(elapsed).count();
				SKSE::log::warn(
					"CalamityAffixes: slow Prisma tick ({:.2f}ms, panelOpen={}, dynamicDirty={}, recipeDirty={}, panelRefreshes={}, recipeRefreshes={}, coalesced={}).",
					elapsedMs,
					g_controlPanelOpen.load(std::memory_order_relaxed),
					g_runewordPanelDynamicDirty,
					g_runewordRecipeListDirty,
					g_prismaTelemetry.panelRefreshes.load(std::memory_order_relaxed),
					g_prismaTelemetry.recipeRefreshes.load(std::memory_order_relaxed),
					g_prismaTelemetry.coalescedTicks.load(std::memory_order_relaxed));
			}

		private:
			std::chrono::steady_clock::time_point _started;
		};

		[[nodiscard]] bool TickShouldWaitForReadyView(std::chrono::steady_clock::time_point now)
		{
			if (IsViewReady()) {
				return false;
			}

			MaybeLogPrismaTelemetry(now, g_controlPanelOpen.load() || g_relevantMenusOpen.load() > 0);
			return true;
		}

		void PushTickUiSettingsAndLayouts()
		{
			PushPanelHotkeyToJs();
			PushUiLanguageToJs();

			if (g_panelLayoutState.needsPush) {
				PushPanelLayoutToJs();
				g_panelLayoutState.needsPush = false;
			}
			if (g_tooltipLayoutState.needsPush) {
				PushTooltipLayoutToJs();
				g_tooltipLayoutState.needsPush = false;
			}
		}

		[[nodiscard]] bool HandleTickWhileGameplayUnavailable(std::chrono::steady_clock::time_point now)
		{
			if (IsGameplayReady()) {
				return false;
			}

			g_lastPanelStateKnown = false;
			ClearTooltipViewState(true);
			SetControlPanelJsState(false);
			if (g_api->HasFocus(g_view)) {
				g_api->Unfocus(g_view);
			}
			SetVisible(false);
			MaybeLogPrismaTelemetry(now, true);
			return true;
		}

		void SyncTickControlPanelState(bool a_panelRequested)
		{
			if (!g_lastPanelStateKnown || g_lastPanelState != a_panelRequested) {
				ApplyControlPanelState(a_panelRequested);
				g_lastPanelState = a_panelRequested;
				g_lastPanelStateKnown = true;
			}
		}

		[[nodiscard]] bool HandleTickWhenNoRelevantMenusRemain(
			bool a_panelRequested,
			std::chrono::steady_clock::time_point now)
		{
			// Failsafe: heal stale menu-open counters from actual UI state.
			// Some close paths can race event delivery and leave cursor/focus behind.
			const int observedRelevantMenus = CountRelevantMenusOpenFromUi();
			if (observedRelevantMenus < 0) {
				return false;
			}

			g_relevantMenusOpen.store(observedRelevantMenus);
			if (a_panelRequested || observedRelevantMenus != 0) {
				return false;
			}

			ClearTooltipViewState(false);
			if (g_api->HasFocus(g_view)) {
				g_api->Unfocus(g_view);
			}
			SetVisible(false);
			MaybeLogPrismaTelemetry(now, false);
			return true;
		}

		void RefreshTickRunewordPanelBindings(
			bool a_panelRequested,
			std::chrono::steady_clock::time_point a_now)
		{
			if (!a_panelRequested) {
				return;
			}

			const bool safetyRefreshDue =
				g_nextPanelSafetyRefreshAt.time_since_epoch().count() == 0 ||
				a_now >= g_nextPanelSafetyRefreshAt;
			if (!g_runewordPanelDynamicDirty && !g_runewordRecipeListDirty && !safetyRefreshDue) {
				return;
			}

			if (auto* bridge = CalamityAffixes::EventBridge::GetSingleton()) {
				RefreshRunewordPanelBindings(*bridge, g_runewordRecipeListDirty);
			}
		}

		// Phase 5: the orb strip above the inventory stats bar. Counts are read
		// at most twice a second; the view is only called when they change.
		void SyncInventoryCurrencyBar(bool a_show, std::chrono::steady_clock::time_point a_now, bool a_force /*= false*/)
		{
			if (!IsViewReady()) {
				return;
			}
			std::string next = R"({"visible":false})";
			if (a_show) {
				const bool shown = g_lastInventoryCurrencyJson.starts_with(R"({"visible":true)");
				if (!a_force && shown && a_now < g_nextInventoryCurrencyReadAt) {
					return;
				}
				g_nextInventoryCurrencyReadAt = a_now + std::chrono::milliseconds(500);
				auto* player = RE::PlayerCharacter::GetSingleton();
				if (!player) {
					return;
				}
				std::string orbs;
				for (std::uint8_t orb = 0u; orb < CalamityAffixes::kCurrencyOrbCount; ++orb) {
					auto* item = CalamityAffixes::PluginEditorIds::Lookup<RE::TESObjectMISC>(
						CalamityAffixes::CurrencyOrbEditorId(static_cast<CalamityAffixes::CurrencyOrb>(orb)));
					const auto count = item ? std::max(0, player->GetItemCount(item)) : -1;
					if (!orbs.empty()) {
						orbs.push_back(',');
					}
					orbs.append(std::to_string(count));
				}
				next = R"({"visible":true,"orbs":[)" + orbs + "]}";
			}
			if (next == g_lastInventoryCurrencyJson) {
				return;
			}
			g_lastInventoryCurrencyJson = std::move(next);
			g_api->InteropCall(g_view, kInteropSetInventoryCurrency, g_lastInventoryCurrencyJson.c_str());
		}

		[[nodiscard]] bool IsInventoryMenuOpenForCurrencyBar()
		{
			auto* ui = RE::UI::GetSingleton();
			return ui && ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME);
		}

		void FinalizeTickTooltipPresentation(
			bool a_panelRequested,
			std::chrono::steady_clock::time_point now)
		{
			SyncInventoryCurrencyBar(!a_panelRequested && IsInventoryMenuOpenForCurrencyBar(), now);
			const bool hasTooltip = PushSelectedTooltipSnapshot(false);
			if (!hasTooltip) {
				if (!a_panelRequested && g_api->HasFocus(g_view)) {
					g_api->Unfocus(g_view);
				}

				if (!a_panelRequested) {
					// Keep the view visible in inventory so the quick-launch button can open the control panel
					// even when the selected item has no affix tooltip.
					const bool inventoryOpen = g_gatePollingOnMenus.load() && g_relevantMenusOpen.load() > 0;
					SetVisible(inventoryOpen);
				}
				MaybeLogPrismaTelemetry(now, a_panelRequested || g_relevantMenusOpen.load() > 0);
				return;
			}

			SetVisible(true);
			if (!a_panelRequested && g_api->HasFocus(g_view)) {
				// Stability mode: tooltip-only state should never own cursor/focus.
				// This disables drag-to-move, but prevents lingering cursor state after menu close.
				g_api->Unfocus(g_view);
			}
			MaybeLogPrismaTelemetry(now, true);
		}

		void Tick()
		{
			const auto now = std::chrono::steady_clock::now();
			const SlowPrismaTickProbe slowTickProbe{ now };
			PrismaTelemetryController::RecordTickRun();
			RefreshControlPanelHotkeyFromMcm(false);
			const auto previousUiLanguageMode = g_uiLanguageMode.load(std::memory_order_relaxed);
			RefreshUiLanguageFromMcm(false);
			// The first read after start-up only loads the saved setting; the test
			// plan event is for the player changing it afterwards.
			static bool s_uiLanguageReadOnce = false;
			const bool languageChanged = g_uiLanguageMode.load(std::memory_order_relaxed) != previousUiLanguageMode;
			const bool changedByPlayer = languageChanged && s_uiLanguageReadOnce;
			s_uiLanguageReadOnce = true;
			if (languageChanged) {
				RequestRunewordPanelRefresh(true);
			}
			if (changedByPlayer) {
				if (auto* bridge = CalamityAffixes::EventBridge::GetSingleton()) {
					bridge->NoteDebugTestEventLocked("mcm:language");
				}
			}
			(void)EnsurePrisma(false);

			if (TickShouldWaitForReadyView(now)) {
				return;
			}

			PushTickUiSettingsAndLayouts();

			if (HandleTickWhileGameplayUnavailable(now)) {
				return;
			}

			const bool panelRequested = g_controlPanelOpen.load();
			SyncTickControlPanelState(panelRequested);
			if (HandleTickWhenNoRelevantMenusRemain(panelRequested, now)) {
				SyncInventoryCurrencyBar(false, now);
				return;
			}

			RefreshTickRunewordPanelBindings(panelRequested, now);
			FinalizeTickTooltipPresentation(panelRequested, now);
		}
