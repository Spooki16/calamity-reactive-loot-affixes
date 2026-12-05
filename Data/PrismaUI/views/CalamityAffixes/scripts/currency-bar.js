// Itemization phase 5: a strip above the inventory's stats bar with the orbs
// the player owns and the Shift+1-6 keys that use them on the hovered item.
// The runtime calls setInventoryCurrency with {"visible":bool,"orbs":[6 counts]}
// in CurrencyOrb order (Transmutation, Regal, Exalted, Chaos, Scouring,
// Identification); -1 means the record is missing.

const inventoryCurrencyBar = document.getElementById("inventoryCurrencyBar");

const inventoryCurrencyNames = [
  ["Transmutation", "변환"],
  ["Regal", "제왕"],
  ["Exalted", "고귀"],
  ["Chaos", "혼돈"],
  ["Scouring", "정제"],
  ["Identify", "확인"],
];

let inventoryCurrencyState = { visible: false, orbs: [] };

function renderInventoryCurrencyBar() {
  if (!inventoryCurrencyBar) {
    return;
  }
  const { visible, orbs } = inventoryCurrencyState;
  inventoryCurrencyBar.hidden = !visible;
  if (!visible) {
    return;
  }
  inventoryCurrencyBar.textContent = "";
  inventoryCurrencyNames.forEach(([en, ko], index) => {
    const count = Number.isSafeInteger(orbs[index]) ? orbs[index] : -1;
    if (count < 0) {
      return;
    }
    const chip = document.createElement("span");
    chip.className = count > 0 ? "icbChip" : "icbChip icbEmpty";
    const key = document.createElement("span");
    key.className = "icbKey";
    key.textContent = `${index + 1}`;
    const name = document.createElement("span");
    name.className = "icbName";
    name.textContent = tCompact(en, ko);
    const value = document.createElement("span");
    value.className = "icbCount";
    value.textContent = `${count}`;
    chip.append(key, name, value);
    inventoryCurrencyBar.append(chip);
  });
  const hint = document.createElement("span");
  hint.className = "icbHint";
  hint.textContent = tCompact("Shift + number: use on the hovered item", "Shift + 숫자: 가리킨 장비에 사용");
  inventoryCurrencyBar.append(hint);
}

function setInventoryCurrency(raw) {
  let data = null;
  try {
    data = typeof raw === "string" && raw.length > 0 ? JSON.parse(raw) : null;
  } catch (_error) {
    data = null;
  }
  inventoryCurrencyState = {
    visible: Boolean(data && data.visible === true),
    orbs: data && Array.isArray(data.orbs) ? data.orbs.slice(0, 6) : [],
  };
  renderInventoryCurrencyBar();
}
