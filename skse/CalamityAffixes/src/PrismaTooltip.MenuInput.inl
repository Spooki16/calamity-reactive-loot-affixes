	[[nodiscard]] std::uint32_t NormalizeButtonKeyCode(const RE::ButtonEvent* a_event) noexcept
	{
		if (!a_event) {
			return 0;
		}

		auto keyCode = a_event->GetIDCode();
		if (keyCode == 0) {
			return 0;
		}

		switch (a_event->device.get()) {
		case RE::INPUT_DEVICES::kKeyboard:
			return keyCode;
		case RE::INPUT_DEVICES::kMouse:
			return kMouseButtonOffset + keyCode;
		default:
			return 0;
		}
	}

	[[nodiscard]] std::uint32_t ResolveConfiguredControlPanelHotkey() noexcept
	{
		auto configuredHotkey = g_controlPanelHotkey.load();
		if (configuredHotkey == 0u) {
			// Fallback: allow opening the panel even if the user hasn't configured a keybind yet.
			configuredHotkey = kFallbackPanelHotkey;
		}
		return configuredHotkey;
	}

	[[nodiscard]] bool ShouldToggleControlPanelForButton(
		const RE::ButtonEvent* a_event,
		std::uint32_t a_configuredHotkey) noexcept
	{
		if (!a_event || !a_event->IsDown()) {
			return false;
		}

		const auto pressedKey = NormalizeButtonKeyCode(a_event);
		if (pressedKey == 0u || pressedKey != a_configuredHotkey) {
			return false;
		}

		// Typing is not a hotkey press: the panel's own search field, the
		// console, or any game text entry (naming, MCM text boxes). Only a key
		// that types a character can be typing; F-keys, navigation keys and
		// mouse buttons always toggle.
		if (HotkeyNames::IsCharacterTypingKey(pressedKey)) {
			if (g_panelTextInputFocused.load(std::memory_order_relaxed)) {
				return false;
			}
			if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::Console::MENU_NAME)) {
				return false;
			}
			// While the panel is open Prisma's own focus can hold a text entry
			// count, so the panel's reported field focus is the only signal;
			// the game's count would keep the panel from closing.
			if (!g_controlPanelOpen.load()) {
				if (auto* controlMap = RE::ControlMap::GetSingleton(); controlMap && controlMap->textEntryCount > 0) {
					return false;
				}
			}
		}

		return IsGameplayReady();
	}

	void QueueToggleControlPanelTask()
	{
		QueueTask([]() {
			SetControlPanelOpenImpl(!g_controlPanelOpen.load());
		});
	}

	[[nodiscard]] bool IsRelevantMenuEvent(const RE::MenuOpenCloseEvent& a_event) noexcept
	{
		const char* raw = a_event.menuName.c_str();
		const std::string_view menuName = raw ? std::string_view(raw) : std::string_view{};
		return IsRelevantMenu(menuName);
	}

	void HandleRelevantMenuOpened()
	{
		const int openCount = CountRelevantMenusOpenFromUi();
		if (openCount > 0) {
			g_relevantMenusOpen.store(openCount);
		} else {
			// Opening events can race before UI::IsMenuOpen reflects the new state.
			// Fall back to event-based increment so polling doesn't stall at zero.
			g_relevantMenusOpen.fetch_add(1);
		}
	}

	[[nodiscard]] int ResolveRelevantMenuCountAfterClose() noexcept
	{
		int openCount = CountRelevantMenusOpenFromUi();
		if (openCount < 0) {
			const int prev = g_relevantMenusOpen.fetch_sub(1);
			openCount = std::max(0, prev - 1);
		}
		g_relevantMenusOpen.store(std::max(0, openCount));
		return openCount;
	}

	void SyncViewStateAfterRelevantMenusClosed(int a_openCount)
	{
		if (a_openCount > 0) {
			return;
		}

		g_relevantMenusOpen.store(0);

		if (!g_controlPanelOpen.load() && g_api && g_view && g_api->IsValid(g_view)) {
			// Keep cursor/focus state in sync with menu lifetime.
			// If focus remains after menu close, the cursor can linger until reopening a menu.
			if (g_api->HasFocus(g_view)) {
				g_api->Unfocus(g_view);
			}

			if (IsViewReady()) {
				ClearTooltipViewState(false);
			}

			SetVisible(false);
		}
	}

	// Phase 5: Shift+1-6 uses an orb on the inventory row under the cursor
	// (1 Transmutation, 2 Regal, 3 Exalted, 4 Chaos, 5 Scouring, 6 Identify).
	std::atomic<bool> g_leftShiftDown{ false };
	std::atomic<bool> g_rightShiftDown{ false };

	inline constexpr std::uint32_t kKeyLeftShift = 0x2Au;
	inline constexpr std::uint32_t kKeyRightShift = 0x36u;
	inline constexpr std::uint32_t kKeyOne = 0x02u;

	void QueueApplyOrbToHoveredItem(CalamityAffixes::CurrencyOrb a_orb)
	{
		QueueTask([a_orb]() {
			auto* ui = RE::UI::GetSingleton();
			auto* bridge = CalamityAffixes::EventBridge::GetSingleton();
			if (!ui || !bridge || !ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) {
				return;
			}
			auto menu = ui->GetMenu<RE::InventoryMenu>();
			auto* itemList = menu ? menu->GetRuntimeData().itemList : nullptr;
			auto* item = itemList ? itemList->GetSelectedItem() : nullptr;
			auto* entry = item ? item->data.objDesc : nullptr;
			if (!entry || !entry->object) {
				return;
			}
			RE::FormID uidOwner = 0u;
			std::uint16_t uniqueID = 0u;
			bool hasPlainList = false;
			if (entry->extraLists) {
				for (auto* xList : *entry->extraLists) {
					if (!xList) {
						continue;
					}
					if (const auto* uid = xList->GetByType<RE::ExtraUniqueID>()) {
						uidOwner = uid->baseID;
						uniqueID = uid->uniqueID;
					} else {
						hasPlainList = true;
					}
					break;
				}
			}
			const auto outcome = bridge->ApplyCurrencyOrbToInventoryItem(
				a_orb, entry->object->GetFormID(), uidOwner, uniqueID, hasPlainList);
			if (!outcome.message.empty()) {
				RE::DebugNotification(outcome.message.c_str());
			}
			if (!outcome.success) {
				return;
			}
			// The item list is rebuilt by a task the orb queued; redraw the
			// tooltip, the orb strip and the panel after it.
			QueueTask([]() {
				PushSelectedTooltipSnapshot(true);
				SyncInventoryCurrencyBar(true, std::chrono::steady_clock::now(), true);
				RequestRunewordPanelRefresh(false);
			});
		});
	}

	// True when the event was an orb hotkey (and so is not the panel toggle).
	bool HandleOrbHotkey(const RE::ButtonEvent* a_event)
	{
		if (!a_event || a_event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
			return false;
		}
		const auto key = a_event->GetIDCode();
		if (key == kKeyLeftShift || key == kKeyRightShift) {
			auto& flag = key == kKeyLeftShift ? g_leftShiftDown : g_rightShiftDown;
			flag.store(a_event->IsPressed(), std::memory_order_relaxed);
			return false;
		}
		if (!a_event->IsDown() || key < kKeyOne || key >= kKeyOne + CalamityAffixes::kCurrencyOrbCount) {
			return false;
		}
		if (!g_leftShiftDown.load(std::memory_order_relaxed) && !g_rightShiftDown.load(std::memory_order_relaxed)) {
			return false;
		}
		auto* ui = RE::UI::GetSingleton();
		if (!ui || !ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || g_panelTextInputFocused.load(std::memory_order_relaxed)) {
			return false;
		}
		QueueApplyOrbToHoveredItem(static_cast<CalamityAffixes::CurrencyOrb>(key - kKeyOne));
		return true;
	}

	class PanelHotkeyEventSink final : public RE::BSInputDeviceManager::Sink
	{
	public:
		using Event = RE::InputEvent*;

		RE::BSEventNotifyControl ProcessEvent(
			const Event* a_event,
			RE::BSTEventSource<Event>*) override
		{
			const auto configuredHotkey = ResolveConfiguredControlPanelHotkey();

			const auto* inputEvent = a_event ? *a_event : nullptr;
			for (auto* current = inputEvent; current; current = current->next) {
				const auto* buttonEvent = current->AsButtonEvent();
				if (HandleOrbHotkey(buttonEvent)) {
					continue;
				}
				if (configuredHotkey == 0u || !ShouldToggleControlPanelForButton(buttonEvent, configuredHotkey)) {
					continue;
				}

				QueueToggleControlPanelTask();
				return RE::BSEventNotifyControl::kContinue;
			}

			return RE::BSEventNotifyControl::kContinue;
		}
	};

	class MenuEventSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(
			const RE::MenuOpenCloseEvent* a_event,
			RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
		{
			if (!a_event) {
				return RE::BSEventNotifyControl::kContinue;
			}

			// MCM edits happen inside the Journal Menu, but the worker that re-reads
			// the MCM settings files sleeps until a relevant menu or the panel has
			// been open at least once. On a fresh install that left a rebound panel
			// hotkey (and the UI language) cached at their startup values until the
			// panel was first opened manually, so re-read both when the Journal
			// closes. Both refreshers are thread-safe and cheap (mtime-sourced file
			// read at menu-close frequency).
			if (!a_event->opening) {
				const char* rawName = a_event->menuName.c_str();
				const std::string_view menuName = rawName ? std::string_view(rawName) : std::string_view{};
				if (menuName == RE::JournalMenu::MENU_NAME) {
					RefreshControlPanelHotkeyFromMcm(true);
					RefreshUiLanguageFromMcm(true);
				}
			}

			if (!IsRelevantMenuEvent(*a_event)) {
				return RE::BSEventNotifyControl::kContinue;
			}

			if (a_event->opening) {
				HandleRelevantMenuOpened();
				return RE::BSEventNotifyControl::kContinue;
			}

			SyncViewStateAfterRelevantMenusClosed(ResolveRelevantMenuCountAfterClose());

			return RE::BSEventNotifyControl::kContinue;
		}
	};

	MenuEventSink g_menuSink;
	PanelHotkeyEventSink g_hotkeySink;
