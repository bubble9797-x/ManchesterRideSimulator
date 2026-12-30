#pragma once

/**
 * The one table that says what each way of playing allows. AMRPlayerController::GetPlayMode()
 * works out the current mode; everything else asks for its rules. Engine-free, tested by SimTests.
 * To add a mode: add it here, return it from GetPlayMode(), and extend TestPlayModes.
 */
namespace MRSim
{
	enum class EPlayMode { FreeRoam, TimedRoute, DriveBy, Online, Heroes, DriveByOnline };

	struct FPlayRules
	{
		bool Combat;      // tools, combat input, combat HUD, drones and their assets
		bool Trainer;     // F5 menu and typed codes
		bool Travel;      // teleport
		bool FreeCamera;
		bool Phone;       // full phone and browser
		bool Dismount;
		bool Records;     // personal bests may be saved
		bool Condition;   // rider condition and vehicle wear are recorded
		bool Powers = false; // Heroes & Villains: on foot, with powers instead of a bike
		bool Crowd = false;  // the NPC gun
	};

	inline FPlayRules RulesFor(EPlayMode Mode)
	{
		switch (Mode)
		{
		case EPlayMode::FreeRoam:   return { false, true,  true,  true,  true,  true,  true,  true };
		case EPlayMode::DriveBy:    return { true,  true,  false, false, false, false, false, true, false, true };
		case EPlayMode::DriveByOnline: return { true, false, false, false, false, false, false, false }; // the same guns against other riders
		case EPlayMode::Heroes:     return { false, false, false, false, false, false, false, false, true, true };
		case EPlayMode::TimedRoute: return { false, false, false, false, true,  true,  true,  false };
		case EPlayMode::Online:     break;
		}
		return { false, false, true, false, true, true, true, false }; // the server has the last word on travel
	}
}
