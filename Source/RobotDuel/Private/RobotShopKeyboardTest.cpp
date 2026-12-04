#include "RobotShopKeyboard.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotShopSnapshotTest,"RobotDuel.Shop.KeyboardSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotShopSnapshotTest::RunTest(const FString&)
{
	FWarSide Server;
	Server.Lo.Chassis=TEXT("brawler");Server.Lo.Legs=TEXT("walker");Server.Lo.Reactor=TEXT("standard");Server.Lo.Armor=TEXT("light");
	Server.Lo.Weapons.Add(TEXT("armL"),TEXT("basicMg"));Server.Lo.Weapons.Add(TEXT("shoulderL"),TEXT("laser"));
	Server.Lo.Modules={TEXT("coolant"),TEXT("smokeLauncher")};Server.Mk.Add(TEXT("coolant"),2);Server.Mk.Add(TEXT("smokeLauncher"),1);
	Server.Wl.Add(TEXT("mg"),1);Server.Wl.Add(TEXT("laser"),2);Server.Pmk.Add(TEXT("arm:brawler"),1);Server.Credits=1000.f;
	FWarSide Client=Server;Client.Lo.Weapons.Reset();Client.Lo.Weapons.Add(TEXT("shoulderL"),TEXT("laser"));Client.Lo.Weapons.Add(TEXT("armL"),TEXT("basicMg"));
	Client.Mk.Reset();Client.Mk.Add(TEXT("smokeLauncher"),1);Client.Mk.Add(TEXT("coolant"),2);
	Client.Wl.Reset();Client.Wl.Add(TEXT("laser"),2);Client.Wl.Add(TEXT("mg"),1);
	const uint32 Snapshot=FRobotShopKeyboardState::LoadoutStamp(Server);
	TestEqual(TEXT("server and replicated-client maps have the same stamp despite insertion order"),FRobotShopKeyboardState::LoadoutStamp(Client),Snapshot);
	Client.Credits+=24.5f;Client.Earned+=60.f;Client.Rate=9.f;
	TestEqual(TEXT("ordinary income between drawing a card and sending a request does not invalidate equipment identity"),FRobotShopKeyboardState::LoadoutStamp(Client),Snapshot);
	Client.Lo.Weapons.Add(TEXT("armR"),TEXT("mg"));
	TestTrue(TEXT("filling a previously empty hand invalidates a second request from the stale page"),FRobotShopKeyboardState::LoadoutStamp(Client)!=Snapshot);
	Client=Server;Client.Mk[TEXT("coolant")]=3;
	TestTrue(TEXT("one paid module upgrade invalidates a repeated stale upgrade request"),FRobotShopKeyboardState::LoadoutStamp(Client)!=Snapshot);
	Client=Server;Client.Wl[TEXT("laser")]=3;
	TestTrue(TEXT("salvage that changes weapon level invalidates the old assembly state"),FRobotShopKeyboardState::LoadoutStamp(Client)!=Snapshot);
	Client=Server;Client.Lo.Modules.Swap(0,1);
	TestTrue(TEXT("the replicated module slot order is part of the loadout identity"),FRobotShopKeyboardState::LoadoutStamp(Client)!=Snapshot);
	Client=Server;Client.Lo.Armor=TEXT("heavy");
	TestTrue(TEXT("armor and payload changes cannot reuse an older equipment quote"),FRobotShopKeyboardState::LoadoutStamp(Client)!=Snapshot);
	FWarSide DelimitedA,DelimitedB;DelimitedA.Lo.Chassis=TEXT("a|b");DelimitedA.Lo.Legs=TEXT("c");DelimitedB.Lo.Chassis=TEXT("a");DelimitedB.Lo.Legs=TEXT("b|c");
	TestTrue(TEXT("length-prefixed fields distinguish ids containing separator characters"),FRobotShopKeyboardState::LoadoutStamp(DelimitedA)!=FRobotShopKeyboardState::LoadoutStamp(DelimitedB));
	return true;
}
#endif
