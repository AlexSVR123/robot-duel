#pragma once
#include "CoreMinimal.h"
#include "GameFramework/InputSettings.h"

namespace RobotControlHints
{
 inline FString Zoom()
 {
  TArray<FInputActionKeyMapping> Bindings;GetDefault<UInputSettings>()->GetActionMappingByName(TEXT("RobotZoom"),Bindings);
  TArray<FString> Labels;
  for(const auto& B:Bindings)
  {
   FString Key;
   if(B.bCtrl)Key+=TEXT("Ctrl+");if(B.bAlt)Key+=TEXT("Alt+");if(B.bShift)Key+=TEXT("Shift+");if(B.bCmd)Key+=TEXT("Cmd+");
   Key+=(B.Key==EKeys::LeftShift || B.Key==EKeys::RightShift)?TEXT("Shift"):B.Key.GetDisplayName().ToString();
   Labels.AddUnique(Key);
  }
  return Labels.IsEmpty()?TEXT("Zoom unbound"):FString::Join(Labels,TEXT("/"))+TEXT(" zoom");
 }
 /** CockpitOnly: the host locked the cockpit view, so V does nothing and is left out. */
 inline FString Pilot(bool Arcade,bool War,bool Online,bool CockpitOnly=false)
 {
  return FString(Arcade?TEXT("WASD move"):TEXT("W/S drive   A/D turn   Q/E sidestep"))+TEXT("   Mouse aim   ")+Zoom()
   +TEXT("   LMB/RMB arms   Space shoulders   F power")+(CockpitOnly?TEXT(""):TEXT("   V cockpit"))+TEXT("   C look around")+(War?TEXT("   B shop   1/2/3 perk"):TEXT(""))
   +(Online?TEXT("   Esc settings"):TEXT("   Tab menu"));
 }
}
