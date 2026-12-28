#include "Input/MRInputConfig.h"

#include "Core/MRSaveGame.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"

namespace
{
	UInputAction* MakeAction(UObject* Outer, const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* A = NewObject<UInputAction>(Outer, FName(Name));
		A->ValueType = Type;
		return A;
	}

	void AddNegate(UInputMappingContext* Ctx, FEnhancedActionKeyMapping& M, bool bX = true, bool bY = true)
	{
		UInputModifierNegate* Neg = NewObject<UInputModifierNegate>(Ctx);
		Neg->bX = bX;
		Neg->bY = bY;
		Neg->bZ = false;
		M.Modifiers.Add(Neg);
	}

	void AddDeadZone(UInputMappingContext* Ctx, FEnhancedActionKeyMapping& M, float Lower = 0.12f)
	{
		UInputModifierDeadZone* DZ = NewObject<UInputModifierDeadZone>(Ctx);
		DZ->LowerThreshold = Lower;
		DZ->UpperThreshold = 1.f;
		M.Modifiers.Add(DZ);
	}
}

UMRInputConfig* UMRInputConfig::Get()
{
	static UMRInputConfig* Instance = nullptr; // rooted below, lives for the process
	if (!Instance)
	{
		Instance = NewObject<UMRInputConfig>(GetTransientPackage(), TEXT("MRInputConfig"));
		Instance->AddToRoot();
		Instance->CreateActions();
		Instance->Rebuild({}, false);
	}
	return Instance;
}

void UMRInputConfig::CreateActions()
{
	Throttle     = MakeAction(this, TEXT("IA_Throttle"), EInputActionValueType::Axis1D);
	FrontBrake   = MakeAction(this, TEXT("IA_FrontBrake"), EInputActionValueType::Axis1D);
	RearBrake    = MakeAction(this, TEXT("IA_RearBrake"), EInputActionValueType::Axis1D);
	Steer        = MakeAction(this, TEXT("IA_Steer"), EInputActionValueType::Axis1D);
	Balance      = MakeAction(this, TEXT("IA_Balance"), EInputActionValueType::Axis1D);
	Wheelie      = MakeAction(this, TEXT("IA_Wheelie"), EInputActionValueType::Boolean);
	Stand = MakeAction(this, TEXT("IA_Stand"), EInputActionValueType::Boolean);
	Dismount = MakeAction(this, TEXT("IA_Dismount"), EInputActionValueType::Boolean);
	Hop          = MakeAction(this, TEXT("IA_Hop"), EInputActionValueType::Boolean);
	Clutch       = MakeAction(this, TEXT("IA_Clutch"), EInputActionValueType::Axis1D);
	GearUp       = MakeAction(this, TEXT("IA_GearUp"), EInputActionValueType::Boolean);
	GearDown     = MakeAction(this, TEXT("IA_GearDown"), EInputActionValueType::Boolean);
	AssistUp     = MakeAction(this, TEXT("IA_AssistUp"), EInputActionValueType::Boolean);
	AssistDown   = MakeAction(this, TEXT("IA_AssistDown"), EInputActionValueType::Boolean);
	Look         = MakeAction(this, TEXT("IA_Look"), EInputActionValueType::Axis2D);
	LookPad      = MakeAction(this, TEXT("IA_LookPad"), EInputActionValueType::Axis2D);
	CameraToggle = MakeAction(this, TEXT("IA_Camera"), EInputActionValueType::Boolean);
	Respawn      = MakeAction(this, TEXT("IA_Respawn"), EInputActionValueType::Boolean);
	SelfDestruct = MakeAction(this, TEXT("IA_SelfDestruct"), EInputActionValueType::Boolean);
	OpenMenu     = MakeAction(this, TEXT("IA_Menu"), EInputActionValueType::Boolean);
	PlayerList   = MakeAction(this, TEXT("IA_PlayerList"), EInputActionValueType::Boolean);
	Replay       = MakeAction(this, TEXT("IA_Replay"), EInputActionValueType::Boolean);
	OneHand      = MakeAction(this, TEXT("IA_OneHand"), EInputActionValueType::Boolean);
	NoHand       = MakeAction(this, TEXT("IA_NoHand"), EInputActionValueType::Boolean);
	KneeKnock    = MakeAction(this, TEXT("IA_KneeKnock"), EInputActionValueType::Boolean);
	OpenMap      = MakeAction(this, TEXT("IA_Map"), EInputActionValueType::Boolean);

	MenuUp       = MakeAction(this, TEXT("IA_MenuUp"), EInputActionValueType::Boolean);
	MenuDown     = MakeAction(this, TEXT("IA_MenuDown"), EInputActionValueType::Boolean);
	MenuLeft     = MakeAction(this, TEXT("IA_MenuLeft"), EInputActionValueType::Boolean);
	MenuRight    = MakeAction(this, TEXT("IA_MenuRight"), EInputActionValueType::Boolean);
	MenuConfirm  = MakeAction(this, TEXT("IA_MenuConfirm"), EInputActionValueType::Boolean);
	MenuBack     = MakeAction(this, TEXT("IA_MenuBack"), EInputActionValueType::Boolean);

	// Rebindable single-key actions (axes like steer/balance/look keep their pairs; see docs/CONTROLS.md)
	Handset = MakeAction(this,TEXT("IA_Handset"),EInputActionValueType::Boolean);
	Trainer = MakeAction(this,TEXT("IA_Trainer"),EInputActionValueType::Boolean);
	MediaNext = MakeAction(this,TEXT("IA_Next"),EInputActionValueType::Boolean);
	MediaPause = MakeAction(this,TEXT("IA_Pause"),EInputActionValueType::Boolean);
	StuntWheel = MakeAction(this,TEXT("IA_StuntWheel"),EInputActionValueType::Boolean);
	DriveAim = MakeAction(this,TEXT("IA_DriveAim"),EInputActionValueType::Boolean);
	DriveFire = MakeAction(this,TEXT("IA_DriveFire"),EInputActionValueType::Boolean);
	DriveWheel = MakeAction(this,TEXT("IA_DriveWheel"),EInputActionValueType::Boolean);
	DriveFocus = MakeAction(this,TEXT("IA_DriveFocus"),EInputActionValueType::Boolean);
	Quick = {OneHand,NoHand,KneeKnock};
	for(int I=4;I<=6;++I) Quick.Add(MakeAction(this,*FString::Printf(TEXT("IA_Quick%d"),I),EInputActionValueType::Boolean));
	Bindables = {
		{ TEXT("Throttle"),   NSLOCTEXT("MR", "BThrottle", "Throttle / pedal"),     Throttle,     EKeys::W,           EKeys::Gamepad_RightTriggerAxis },
		{ TEXT("FrontBrake"), NSLOCTEXT("MR", "BFront", "Front brake"),             FrontBrake,   EKeys::S,           EKeys::Gamepad_LeftTriggerAxis },
		{ TEXT("RearBrake"),  NSLOCTEXT("MR", "BRear", "Rear brake"),               RearBrake,    EKeys::X,           EKeys::Gamepad_LeftShoulder },
		{ TEXT("Wheelie"),    NSLOCTEXT("MR", "BWheelie", "Wheelie"),               Wheelie,      EKeys::LeftShift,   EKeys::Gamepad_RightShoulder },
		{ TEXT("Stand"), NSLOCTEXT("MR", "BStand", "Stand on pegs / sprint on foot"), Stand, EKeys::F, EKeys::Gamepad_LeftThumbstick },
		{ TEXT("Dismount"), NSLOCTEXT("MR", "BDismount", "Get off / on (hold on a pad)"), Dismount, EKeys::G, EKeys::Gamepad_DPad_Down },
		{ TEXT("Hop"),        NSLOCTEXT("MR", "BHop", "Bunny hop / jump"),          Hop,          EKeys::SpaceBar,    EKeys::Gamepad_FaceButton_Bottom },
		{ TEXT("Clutch"),     NSLOCTEXT("MR", "BClutch", "Clutch (hold)"),          Clutch,       EKeys::LeftControl, EKeys::Gamepad_FaceButton_Right },
		{ TEXT("GearUp"),     NSLOCTEXT("MR", "BGearUp", "Gear up"),                GearUp,       EKeys::E,           EKeys::Gamepad_FaceButton_Top },
		{ TEXT("GearDown"),   NSLOCTEXT("MR", "BGearDown", "Gear down"),            GearDown,     EKeys::Q,           EKeys::Gamepad_FaceButton_Left },
		{ TEXT("AssistUp"),   NSLOCTEXT("MR", "BAssistUp", "E-bike assist up"),     AssistUp,     EKeys::PageUp,      EKeys::Gamepad_DPad_Up },
		{ TEXT("AssistDown"), NSLOCTEXT("MR", "BAssistDown", "E-bike assist down"), AssistDown,   EKeys::PageDown,    EKeys::Gamepad_DPad_Down },
		{ TEXT("Camera"),     NSLOCTEXT("MR", "BCamera", "Camera (1st / 3rd)"),     CameraToggle, EKeys::C,           FKey() },
		{ TEXT("Respawn"),    NSLOCTEXT("MR", "BRespawn", "Respawn"),               Respawn,      EKeys::R,           EKeys::Gamepad_DPad_Left },
		{ TEXT("SelfDestruct"), NSLOCTEXT("MR", "BSelfDestruct", "Self-destruct (hold)"), SelfDestruct, EKeys::K, FKey() },
		{ TEXT("PlayerList"), NSLOCTEXT("MR", "BPlayers", "Player list"),           PlayerList,   EKeys::Tab,         EKeys::Gamepad_DPad_Right },
		{ TEXT("Map"),        NSLOCTEXT("MR", "BMap", "Map (full screen)"),           OpenMap,      EKeys::M,           EKeys::Gamepad_RightThumbstick },
		{ TEXT("Replay"),     NSLOCTEXT("MR", "BReplay", "Replay last 30 seconds"),   Replay,       EKeys::F9,          FKey() },
		{ TEXT("Phone"), FText::FromString(TEXT("Phone")), Handset, EKeys::P, FKey() },
		{ TEXT("MediaNext"), FText::FromString(TEXT("Next track")), MediaNext, EKeys::N, FKey() },
		{ TEXT("MediaPause"), FText::FromString(TEXT("Play / pause")), MediaPause, EKeys::L, FKey() },
#if SINGLE_PLAYER_OFFLINE
		{ TEXT("Trainer"), FText::FromString(TEXT("Offline trainer")), Trainer, EKeys::F5, FKey() },
#endif
		{ TEXT("StuntWheel"), FText::FromString(TEXT("Trick wheel")), StuntWheel, EKeys::B, EKeys::Gamepad_Special_Left },
	};
	Bindables.Add({TEXT("DriveAim"),FText::FromString(TEXT("Drive By: aim")),DriveAim,EKeys::RightMouseButton,EKeys::Gamepad_LeftShoulder,true});
	Bindables.Add({TEXT("DriveFire"),FText::FromString(TEXT("Drive By: use tool")),DriveFire,EKeys::LeftMouseButton,EKeys::Gamepad_RightShoulder,true});
	Bindables.Add({TEXT("DriveWheel"),FText::FromString(TEXT("Drive By: tool wheel")),DriveWheel,EKeys::MiddleMouseButton,EKeys::Gamepad_DPad_Right,true});
	Bindables.Add({TEXT("DriveFocus"),FText::FromString(TEXT("Drive By: slow motion")),DriveFocus,EKeys::V,EKeys::Gamepad_DPad_Down,true});
	const FKey Keys[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six};
	for(int I=0;I<6;++I) Bindables.Add(FBindable{FName(*FString::Printf(TEXT("Favourite%d"),I)),FText::FromString(FString::Printf(TEXT("Hold favourite %d"),I+1)),Quick[I],Keys[I],FKey()});
}

FKey UMRInputConfig::GetKeyboardKey(FName Action) const
{
	const FKey* K = ActiveKeyboard.Find(Action);
	return K ? *K : EKeys::Invalid;
}

FKey UMRInputConfig::GetGamepadKey(FName Action) const
{
	const FKey* K = ActiveGamepad.Find(Action);
	return K ? *K : EKeys::Invalid;
}

void UMRInputConfig::Rebuild(const TArray<FMRKeyBinding>& Overrides, bool bInvertLookY)
{
	RidingContext = NewObject<UInputMappingContext>(this); // unique names: Rebuild() can run many times
	MenuContext = NewObject<UInputMappingContext>(this);
	CombatContext = NewObject<UInputMappingContext>(this);
	UInputMappingContext* R = RidingContext;
	ActiveKeyboard.Reset();
	ActiveGamepad.Reset();

	for (const FBindable& B : Bindables)
	{
		FKey Kb = B.DefaultKeyboard, Pad = B.DefaultGamepad;
		for (const FMRKeyBinding& O : Overrides)
		{
			if (O.Action == B.Name)
			{
				if (O.Keyboard.IsValid()) Kb = O.Keyboard;
				if (O.Gamepad.IsValid()) Pad = O.Gamepad;
			}
		}
		ActiveKeyboard.Add(B.Name, Kb);
		ActiveGamepad.Add(B.Name, Pad);
		if (B.bCombat)
		{
			CombatContext->MapKey(B.Action, Kb);
			if (Pad.IsValid()) CombatContext->MapKey(B.Action, Pad);
			continue;
		}
		FEnhancedActionKeyMapping& KeyMap = R->MapKey(B.Action, Kb);
		const bool bFoot = B.Action == Dismount;
		if (bFoot) KeyMap.Triggers.Add(NewObject<UInputTriggerPressed>(R));
		if (B.Action == SelfDestruct) // held on purpose, never a slip
		{
			UInputTriggerHold* Hold = NewObject<UInputTriggerHold>(R);
			Hold->HoldTimeThreshold = 0.9f;
			Hold->bIsOneShot = true;
			KeyMap.Triggers.Add(Hold);
		}
		if (!Pad.IsValid()) continue;
		FEnhancedActionKeyMapping& PadMap = R->MapKey(B.Action, Pad);
		if (bFoot) // a tap on the same button still does its riding job
		{
			UInputTriggerHold* Hold = NewObject<UInputTriggerHold>(R);
			Hold->HoldTimeThreshold = 0.45f;
			Hold->bIsOneShot = true;
			PadMap.Triggers.Add(Hold);
		}
		if (Pad.IsAnalog()) AddDeadZone(R, PadMap, 0.05f);
	}

	// Paired / analog axes
	{
		FEnhancedActionKeyMapping& M = R->MapKey(Steer, EKeys::Gamepad_LeftX);
		AddDeadZone(R, M, 0.12f);
		R->MapKey(Steer, EKeys::D);
		FEnhancedActionKeyMapping& L = R->MapKey(Steer, EKeys::A);
		AddNegate(R, L);
	}
	{
		// Pulling back on the stick (stick Y negative) = lean back = nose up.
		FEnhancedActionKeyMapping& M = R->MapKey(Balance, EKeys::Gamepad_LeftY);
		AddDeadZone(R, M, 0.15f);
		AddNegate(R, M);
		R->MapKey(Balance, EKeys::Down);
		FEnhancedActionKeyMapping& F = R->MapKey(Balance, EKeys::Up);
		AddNegate(R, F);
	}
	{
		FEnhancedActionKeyMapping& Mouse = R->MapKey(Look, EKeys::Mouse2D);
		if (bInvertLookY) AddNegate(R, Mouse, false, true);
		FEnhancedActionKeyMapping& Pad = R->MapKey(LookPad, EKeys::Gamepad_Right2D);
		AddDeadZone(R, Pad, 0.15f);
		if (bInvertLookY) AddNegate(R, Pad, false, true);
	}
	R->MapKey(OpenMenu, EKeys::Escape);
	R->MapKey(OpenMenu, EKeys::Gamepad_Special_Right);

	// Menu context (keyboard arrows/enter/escape, d-pad, left stick, A/B)
	UInputMappingContext* Mn = MenuContext;
	Mn->MapKey(MenuUp, EKeys::Up);            Mn->MapKey(MenuUp, EKeys::Gamepad_DPad_Up);       Mn->MapKey(MenuUp, EKeys::W);
	Mn->MapKey(MenuDown, EKeys::Down);        Mn->MapKey(MenuDown, EKeys::Gamepad_DPad_Down);   Mn->MapKey(MenuDown, EKeys::S);
	Mn->MapKey(MenuLeft, EKeys::Left);        Mn->MapKey(MenuLeft, EKeys::Gamepad_DPad_Left);   Mn->MapKey(MenuLeft, EKeys::A);
	Mn->MapKey(MenuRight, EKeys::Right);      Mn->MapKey(MenuRight, EKeys::Gamepad_DPad_Right); Mn->MapKey(MenuRight, EKeys::D);
	Mn->MapKey(MenuConfirm, EKeys::Enter);    Mn->MapKey(MenuConfirm, EKeys::Gamepad_FaceButton_Bottom); Mn->MapKey(MenuConfirm, EKeys::SpaceBar);
	Mn->MapKey(MenuBack, EKeys::Escape);      Mn->MapKey(MenuBack, EKeys::Gamepad_FaceButton_Right);     Mn->MapKey(MenuBack, EKeys::BackSpace);
	Mn->MapKey(MenuBack, EKeys::Gamepad_Special_Right);
}
