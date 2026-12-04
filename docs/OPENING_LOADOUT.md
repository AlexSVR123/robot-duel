# Opening loadout and armory

Implementation for #117. Initial balance is a playtest hypothesis, not a claim
that one budget or loadout has proven more fun.

Original Salvage War / Sector Control participants receive 1000 credits once
per new match, regardless of team or human/AI control. Fixed-loadout arena
duels and the isolated Factory Assault prototype keep their own rules.
The free `basicMg` remains fitted. Keeping it and saving the entire wallet is
an explicit choice; its resale value is zero and it is not the purchased `mg`
ingredient used in fusion recipes. Respawning retains the existing wallet
and purchased build. Hired robots retain their offer's equipment and receive
the separate 150-credit hire wallet.

The existing countdown provides a 20-second preparation phase. Movement,
firing, income and objectives wait until combat starts. The player's armory
opens once and can be closed without spending. It closes at combat start with
held-input cleanup. AI uses its existing purchase
plan and the same quotes within that phase, once per initial participant.
No preparation-time refund or special discount is introduced. Shops still
use their ordinary rules after preparation ends.

The first armory page explains the saving option and offers a few ordinary
items by role. Cards open normal item details; purchases remain individual,
server-authoritative transactions with normal mass/socket checks. Full weapon,
module, Fusion, service and MK pages remain available. An affordable-only
catalog filter helps narrow choices; disabling it reveals saving goals.

## Initial prices

- Purchased MG: 350 (was 250); free Salvage MG unchanged.
- Fusion I fee coefficient: 0.5 (was 0.4).
- Weapon/module combat statistics and other base prices unchanged.

For a completely fresh paid ingredient path, Storm MG costs 1050,
Incendiary MG 1150 and Napalm 1200. These exceed the opening grant without a
hard tier lock. Later recipe totals and resale values also inherit ingredient
prices, even though the Tier II/III fee coefficients are unchanged.

Keeping the free MG, a player can buy e.g. HMG + coolant for 800,
autocannon + coolant for 900, scatter + smoke for 900, or laser + coolant for
1000, subject to the selected frame's mass and sockets. These are examples,
not universal presets or one-click bundles.

## Evaluation

Compare the opening budget against 150 with the same prices, maps, controllers
and skill settings. Record first purchases, unspent credits, time to first
Fusion and the resource gap after early deaths. Human sessions must establish
whether people understand free versus purchased MG, hand selection, and the
reason to save; whether the first fight feels fair; and whether they choose a
rematch. Do not treat bot win rates as proof of human enjoyment.

## Verification

Run repository/localization checks on ALEX. Native Editor/Shipping checks,
rendered armory inspection and the disposable-profile economy review run only
on ASUS. Record the exact commit and actual results in the PR. Physical mouse,
translated layout and separate host/client preparation/purchases require
explicit evidence before being called verified.
