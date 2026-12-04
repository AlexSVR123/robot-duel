# Online play and public lobbies

One player's game is the host: a listen server that runs every robot, the AI and the rules. Everyone else is a guest. This file covers what the host can open to strangers. The match netcode itself is described in `DEVELOPMENT_NOTES.md` ("Online play with friends"). Code: `RobotOnline.h/.cpp` (hosting, joining), `RobotOnlineLobby.cpp` (public lobbies), `RobotLobby.h/.cpp` (the rules that need no engine), `RobotOnlineMatch.cpp` (seats), `RobotMenuHUD.cpp` (the Play online page).

## Supported team sizes

| Mode | Seats | Online |
| --- | --- | --- |
| 1 vs 1 | 2 | yes |
| 3 vs 3 | 6 | yes |
| 5 vs 5 | 10 | no, offline only |

`URobotOnlineSubsystem::Host` refuses 5 vs 5 with a message, the lobby cannot select it, and a lobby that claims any other seat count is not listed (`FRobotLobbyInfo::Unpack`). Every seat without a person is flown by the AI, so a match starts with any number of people from one upward. At most six people connect (`MaxPlayers` in `DefaultGame.ini`); people without a seat watch.

## Public or friends-only

The host chooses on the Play online page, and can change it in the lobby tab while the lobby is open.

- **Friends only** (the default): a Steam friends-only lobby. Steam friends and invited people can join. It is in nobody's list.
- **Public**: a public Steam lobby that carries `RDPUBLIC` = 1 and `RDINFO`, one line of text with the format number, game version, map, mode, objective, seats, people, the host's rank and whether a match is running, and whether the lobby is cockpit view only.

Hosting by IP is never listed: the list needs Steam.

The engine decides the Steam lobby type from the session flags (`BuildLobbyType` in `OnlineSessionAsyncLobbySteam.cpp`): advertised with `bAllowJoinViaPresenceFriendsOnly` is friends-only, advertised without it is public. `URobotOnlineSubsystem::WriteLobby` sets exactly those. The host's game rewrites the listing when something in it changes, at most once every two seconds (`Advertise`).

## The lobby list

Play online shows every public lobby: host name and rank, map, mode and objective, open seats, and whether it is in the lobby or in a match. It searches when the page opens, every 20 seconds while it is open, and on Refresh.

![The Play online page with sample lobbies from rd.LobbyPreview](images/online-list.jpg)

- The search asks Steam for lobbies with `RDPUBLIC` = 1. The project still uses Valve's shared test App ID 480, so without that filter the list would be other developers' games.
- The engine drops lobbies from a different build before the game sees them (`BuildUniqueId`), so only lobbies on the same game version are listed. The page says so. A release or preview package counts as its own build: see [Builds](#builds).
- Steam's default distance filter applies: nearby regions are searched first. The engine hardcodes it for lobby searches.
- Everything in a row was written by a stranger's game. `FRobotLobbyInfo::Unpack` accepts only a complete line with every value in range and drops the lobby otherwise. Names lose control characters and are cut to 32 characters.
- Joining a running match works as it does for friends: see [Joining a match in progress](#joining-a-match-in-progress).

## Rank, and what it is not

Each person's game reports its pilot rank to the host once after joining and again when it changes (`ServerSetPilotRank`). The host bounds it to 0..99, shows it beside the name, and uses it to split teams. The host's own rank is in the listing.

- Rank is experience, not skill. Nobody checks it: a modified game can report any number in the range.
- There is no skill rating and no ranked queue, and there will not be one on this design. The host's PC is the authority for the match, so its result is not trustworthy enough to rate anyone. The lobby list, the host's lobby and the guest's lobby all say this where a rank is shown.
- Rank never reaches a robot. It is not read by damage, prices, starting credits, loadouts or the AI. Combat power still starts from basic gear and `startCredits` in every match.

## Teams by rank

"Seats by rank" is on by default in a public lobby and off in a friends-only one. The host can switch it in the lobby tab.

While it is on, the host's game deals the seats (`ARobotDuelGameMode::BalanceSeats`, rule in `FRobotLobbyBalance::Split`):

- The two sides differ by at most one person.
- Within that, the rank totals are as close as possible. Each person counts rank + 1.
- The AI flies every other seat, so both sides always field the full team.
- The same lobby always splits the same way. People are taken in the order they joined and ties keep the first person on blue, so nothing reshuffles unless someone joins, leaves, watches or changes rank.
- Nobody picks a side. A person who is watching can still step in, and the seats are dealt again.

Seats are dealt in the lobby, and once more when the host presses Start or Rematch. Nobody is moved during a fight or on the results screen, because a seat is also how each game finds its own robot and its own results: a change asked for then is dealt when the lobby opens or the next match starts. A person who joins a running match takes a seat on the side with fewer people.

With the switch off, the lobby works as before: a newcomer sits beside the host in 3 vs 3 and opposite in a duel, and anyone can take an AI seat.

## Cockpit view only

The host's lobby has a switch, **Cockpit view only**, off by default. With it on, every pilot in that lobby's matches flies from the cabin: the camera behind the robot is not offered and V does nothing. Nobody gets the wider look from behind the robot, so the whole lobby plays with the same view. With it off, the cockpit stays each person's own choice (Settings > Pilot view, or V in a fight).

- The host switches it in the lobby only. During a fight and on the results screen the button is greyed out and `SetCockpitOnly` refuses, so a match keeps the rule it started with.
- The rule travels to every game in `ARobotNetGameState::bCockpitOnly`, and to the lobby list in `RDINFO` (format 2). The list shows "Cockpit only" under the mode, and the guest's lobby page says it is on.
- It only changes the view of a robot being flown (`FRobotCockpit::Forced`). Watching a match, and the overview while waiting to respawn, stay free.
- The person's saved Pilot view setting is not touched: after leaving the lobby they fly with their own choice again.
- Offline matches are unchanged: there is only one person, so the setting already decides.

Limit: the picture is drawn by each person's own PC, so the host can tell every game to use the cockpit but cannot see what it draws. A modified game could ignore the rule. This is the same trust as the rest of a listen-server match.

## Removing a player

The host's lobby shows Remove beside every other person, including people watching. It asks twice ("Sure?") within four seconds. It is available in the lobby and on the results screen.

- The removed person's game is told why and returns to its menu with the message "The host removed you from the lobby." If it does not leave by itself, the host closes the connection a second later.
- Their seat goes back to the AI. In a fight their robot stays and the AI flies it, as for anyone who drops.
- They stay out until the host stops hosting: a new connection from the same account or the same address is refused in `PreLogin` with the same message. Play by IP without Steam has no real account, so there the address is what holds, and two people behind one address are both kept out.
- Only the host's own menu can remove someone. There is no RPC for it, so a guest cannot ask the host to remove anyone.

Limit: Steam has no way to remove a member from a Steam lobby. A removed person's own game leaves it. A modified game could stay in the Steam lobby and hold one of its eight member places, but it cannot connect to the match.

## When the host leaves

There is no host migration. When the host stops hosting or closes the game, the match ends for everyone.

- Stop hosting and Leave tell every guest first, then close 0.3 seconds later. Quit in the menu tells them just before the game exits. Each guest that hears it returns to its menu with "The host left, so the match is over. Online matches run on the host's PC and cannot go on without it."
- If the host's game is closed from its window, crashes, or loses its connection, nobody is told. Guests see "Lost the connection to the host. If the host closed the game, the match is over: online matches run on the host's PC." once the connection times out.
- A guest that cannot get in sees the host's reason when there is one (removed earlier, lobby full) or "This lobby runs another version of the game."
- The message stays over the menu until the person closes it. A guest also leaves the host's Steam lobby at that point.
- Experience for a match that ended this way is not paid: a match pays when it reaches its results screen.

## Joining a match in progress

The host's game deals a newcomer a seat (`BuildSlots`), and the person flies that seat's robot from the AI (`NetSeatGuest`):

- During the fight, at once, when the seat's robot is alive.
- During the countdown, when the fight starts.
- On a large map while the seat's robot is out, when it respawns (the AI respawns it, then hands it over).
- In an arena match while the seat's robot is out, from the next match: arena robots do not come back.

Whenever a robot changes hands (a person takes it, leaves it, or the AI takes over), the host forgets the last pilot's held buttons, lock target and move numbering (`ARobotPawn::NetResetPilot`). A person who rejoins numbers their moves from 1 again, and the host takes them at once.

A guest whose moves stop arriving for half a second (a frozen game, a dropped link) lets go of the controls on the host until they come back (`NetDropStaleInput`). Without that, the robot fired on until the connection timed out, 30 seconds later. Then the AI takes it over, as when a guest leaves.

## Builds

Guests must run the same build as the host. The engine's network version and Steam's `BuildUniqueId` come from `ProjectVersion` in `Config/DefaultGame.ini`. The release build (`Tools/CI/Build-Release.ps1`, also used for previews) stamps its commit onto it for the package, for example `0.1.2026.12.01.2-9d912bd`. It puts the file back afterwards. So packages from different commits never list or join each other's lobbies. A guest who tries anyway sees "This lobby runs another version of the game." The demo and the full game must be packaged from the same commit to play together.

Editor and local builds keep the plain `ProjectVersion`, so they still connect across commits. Run two-process checks on one commit.

## Known risks with strangers

The multiplayer audit is in issue 3. Its join, rejoin and build findings are fixed as described above. What the lobby work does and does not cover:

- Covered: guests cannot remove players or switch the lobby settings (no RPC exists), the rank a guest sends is bounded and rate limited to one change every five seconds, list data is validated before it is shown, and seat changes are refused during a fight.
- Not covered: the host can still set different gear steps for the two sides in an arena duel (the guest's lobby shows them), and the host's game remains the only judge of hits, credits and the result. A public lobby does not change either.

## Review commands

- `rd.MenuPage 2`: the Play online page.
- `rd.LobbyPreview [rows]`: fill the list with sample lobbies, no Steam needed. `0` clears.
- `rd.LobbyNotice 0|1|2`: show the host-left message, the removed message, or clear it.
- `rd.LobbyBalance 0|1`: host only, the Seats by rank switch.
- `rd.LobbyCockpit 0|1`: host only, in the lobby, the Cockpit view only switch.
- Test: `UnrealEditor-Cmd.exe RobotDuel.uproject -ExecCmds="Automation RunTests RobotDuel.Online; Quit" -unattended -nullrhi -nosteam`.
- `rd.OnlineCheck server|client` (`RobotOnlineCheck.cpp`): two real processes. Besides the shop, refit, damage and respawn checks, the client rejoins twice: into its living arena robot (it must move at once), and while its war robot is out (it must get the respawn).
- `rd.LobbyCheck server|client kick|leave` (`RobotLobbyCheck.cpp`): two real processes over a by-IP connection. `kick` checks seats by rank, removing the guest, the message the guest gets and the refusal when it comes back; `leave` checks what the guest is told when the host stops hosting. The launch lines are at the top of the file.
- A lobby without Steam: start with `/Game/Maps/Arena?listen -game -nosteam`, then `rd.MenuPage 1 2`.

## Not tested

No second Steam account and no second PC with Steam were available. Not tested with real accounts:

- Finding a public lobby from another account, and joining it.
- That a friends-only lobby is absent from another account's list, and that invites and joining from the friends list still work with the friends-only Steam lobby type. Before this change every Steam lobby was created as a public Steam lobby that nothing searched for.
- Switching public and friends-only while the lobby is open.
- Removing a player over Steam, and the refusal when they come back.
- The host-left message over Steam relay.
- More than two people, and rank dealing with real profiles.
- The list with other builds or other Spacewar games present.
