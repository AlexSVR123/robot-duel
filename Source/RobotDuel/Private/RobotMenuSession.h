#pragma once
#include "CoreMinimal.h"
class ARobotDuelGameMode;
class UWorld;
// Training fixtures borrow the menu's world without changing the user's setup.
namespace RobotMenuSession {
void Begin(ARobotDuelGameMode* G);
void Arm(ARobotDuelGameMode* G);
bool Restore(ARobotDuelGameMode* G);
bool Active(const ARobotDuelGameMode* G);
}
namespace RobotCoreDemo {
void Open(UWorld* W, const TArray<FString>& Args);
void Close(UWorld* W);
}
