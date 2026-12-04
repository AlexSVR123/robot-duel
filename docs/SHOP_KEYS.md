# Numbered armory

At a legal armory location, a living War pilot can open a category directly:

| Key | Category |
| --- | --- |
| 1 | Guns, including close-range guns |
| 2 | Rockets and explosives |
| 3 | Energy weapons |
| 4 | Modules |
| 5 | Fusion |
| 6 | Service |
| 7 | MK levels |
| 8 | Starter recommendations |
| 9 | All weapons |

The configured **Open / close shop** key (default **B**) and the automatic
preparation opening show the category menu. Change that pilot binding in
**Settings → Auto aim → Configure...** (the **Auto aim and controls** page). Shop/hangar close buttons,
preparation prompts and service-yard hints display the configured key.
Inside a
category, 1–8 refer to the numbered cards visible on that page. A new gun in
an empty mount or a new module is bought immediately using its ordinary quote.
An occupied weapon mount requires Enter to confirm the displayed replacement.
Starter numbers navigate to details; Fusion/MK views retain their normal rules.
No price, damage or starting-budget changes are made by this feature.

0 or Backspace returns to categories; Escape backs out and closes at the root.
The configured shop key or Tab closes the shop. Brackets change pages while shopping. Mouse controls
remain usable. Number-pad keys work too. An opening key is consumed separately
from an item key; held keys and OS repeats cannot buy repeatedly.

Closed-shop perk choices retain priority over the numeric armory shortcuts.
Spectator cameras, settings and the console keep their own controls. While the
armory is open, a hidden War perk card cannot also consume its item numbers.
The numeric category/item keys, Enter, Escape, Backspace and page brackets are
fixed shop controls; they are not pilot-binding choices.

## Online purchase precondition

The numbered card carries the equipment snapshot and displayed price. The host
checks those preconditions again before calling the normal authoritative
purchase. If a previous request changed a hand/module before the client saw
the new snapshot, another stale request is rejected rather than interpreted
as a replacement. Credits are excluded from the equipment stamp because income
continues to change; current affordability is checked by the host's quote.

The checked shop RPC was introduced in protocol 3; the movement update now uses protocol 4. Both host and client
need the updated build.

## Validation

Source/localization checks run on ALEX. Exact-commit Editor, Shipping and native
tests run on ASUS. The disposable-profile shop-key review exercises actual
engine key events, purchase/confirmation/repeat handling and the authority-side
stale-request guard. Scripted engine events do not establish physical-key feel
or separate-client transport behavior. Record those checks separately, along
with rendered UI evidence, before claiming them verified.
