#pragma once
#include <algorithm>

namespace MRSim
{
// Rider stamina for pedalling and moving on foot. Engine-free, tested in Tests/SimTests.
// Effort: 0 resting, about 0.35 walking, 1 pedalling flat out, 1.3 sprinting.
struct FStamina
{
	static constexpr float Sustainable=.55f; // effort that can be held for ever
	float Level=1;
	bool Winded=false; // set when empty, cleared once partly recovered, so sprint does not flicker

	void Tick(float Effort,float Dt)
	{
		const float Over=std::max(0.f,Effort)-Sustainable;
		Level=std::clamp(Level-Over*(Over>0?.085f:.15f)*std::max(0.f,Dt),0.f,1.f);
		if(Level<=0) Winded=true;
		else if(Level>=.3f) Winded=false;
	}
	/** Share of normal leg power left. Full until a quarter remains, never below 55%. */
	float Power() const { return .55f+.45f*std::min(1.f,Level*4.f); }
	bool CanSprint() const { return !Winded && Level>0; }
};
}
