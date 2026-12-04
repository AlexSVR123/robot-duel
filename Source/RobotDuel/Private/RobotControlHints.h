#pragma once
#include "CoreMinimal.h"
#include "GameFramework/InputSettings.h"
#include "RobotVideoSettings.h"
#include "RobotLocale.h"

namespace RobotControlHints
{
 inline FString Key(ERobotAimBinding Binding){return FRobotVideo::BindingKey(Binding).GetDisplayName().ToString();}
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
 template<int32 N> inline FString Action(const TCHAR (&Pattern)[N],ERobotAimBinding Binding,bool Localized)
 {
  const FString Label=Key(Binding);return Localized?FRobotLocale::Format(Pattern,*Label).Text:FRobotLocale::Source(Pattern,*Label);
 }
 inline FString BuildPilot(bool Arcade,bool War,bool Online,bool CockpitOnly,bool Localized)
 {
  auto Fixed=[&](const TCHAR* Text){return Localized?FRobotLocale::Tr(Text):FString(Text);};
  return Fixed(Arcade?TEXT("WASD move"):TEXT("W/S drive   A/D turn   Z/X sidestep"))+Fixed(TEXT("   Mouse aim   "))+(Localized?FRobotLocale::Tr(Zoom()):Zoom())
   +Fixed(TEXT("   LMB/RMB arms   Space shoulders   "))+Action(TEXT("%s power"),ERobotAimBinding::Power,Localized)
   +(CockpitOnly?FString():TEXT("   ")+Action(TEXT("%s cockpit"),ERobotAimBinding::CockpitView,Localized))
   +TEXT("   ")+Action(TEXT("%s/MMB look around"),ERobotAimBinding::FreeLook,Localized)
   +(War?TEXT("   ")+Action(TEXT("%s shop"),ERobotAimBinding::Shop,Localized)+Fixed(TEXT("   1/2/3 perk")):FString())
   +Fixed(Online?TEXT("   Esc settings"):TEXT("   Tab menu"));
 }
 /** English source for diagnostics. CockpitOnly omits the disabled view-switch action. */
 inline FString Pilot(bool Arcade,bool War,bool Online,bool CockpitOnly=false){return BuildPilot(Arcade,War,Online,CockpitOnly,false);}
 /** Translate the fragments separately so a custom key label stays literal. */
 inline FRobotDisplay PilotDisplay(bool Arcade,bool War,bool Online,bool CockpitOnly=false){return FRobotDisplay::Ready(BuildPilot(Arcade,War,Online,CockpitOnly,true));}
}
