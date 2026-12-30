#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Bit layout shared with Tools/geo_pipeline/make_routes.mjs. Units are cm and seconds.
namespace MRCity
{
struct FRoad
{
	std::uint32_t Flags;
	unsigned Kind() const { return (Flags>>8)&255; }
	bool Roundabout() const { return (Flags&2)!=0; }
	bool Bridge() const { return (Flags&4)!=0; }
	bool Sunk() const { return (Flags>>31)!=0; }      // underpass or tunnel
	bool Motorway() const { return Kind()==8; }
	// Order at a merge: roundabouts, motorway carriageways, slip roads and main roads, then the rest.
	int Rank() const { return Roundabout()?0:Motorway()?(Lanes()>1?1:2):2+int(Kind()); }
	unsigned Lanes() const { return (Flags>>3)&31; }
	float Width() const
	{
		const unsigned dm=(Flags>>16)&255;
		return dm?10.f*dm:Motorway()?1100.f:Kind()==0?800.f:Kind()==1?650.f:550.f;
	}
	float Offset(bool pedestrian) const
	{
		if (pedestrian) return Kind()>=6?45.f:Width()*.5f+90.f;
		if (Flags&1) return Lanes()>1?std::min(280.f,Width()*.5f*(1.f-1.f/Lanes())):0.f;
		return std::clamp(Width()*.25f,100.f,220.f);
	}
	// Lane 0 is the slow lane, on the left. The map line is the middle of the carriageway, with the
	// hard shoulder and the strip along the barrier left over at its sides.
	float MotorwayLane(int lane) const
	{
		const int lanes=std::clamp(int(Lanes()),1,4);
		return std::min(365.f,Width()/lanes)*((lanes-1)*.5f-std::min(lane,lanes-1));
	}
	float Cruise(bool bus) const
	{
		const auto mph=(Flags>>24)&127;
		if (Motorway()) return std::min(mph?mph*44.704f:3129.f,Lanes()>1?(bus?2350.f:2700.f):1500.f);
		const float limit=mph?mph*44.704f:1350.f;
		const float desired=Roundabout()?510.f:Kind()==0?1110.f:Kind()==1?880.f:650.f;
		return std::min({desired,limit,bus?720.f:1200.f});
	}
	// Positive offset is left of motion. OSM side is relative to way order.
	bool TrafficLane(int side,bool forward,bool bus,float& offset) const
	{
		offset=Offset(false);
		if (!side) return true;
		const bool oneWay=(Flags&1)!=0;
		const bool left=forward ? side<0 : side>0;
		const float width=Width(), reserved=std::min(300.f,width*.5f-30.f);
		if (bus && left) { offset=(width-reserved)*.5f; return true; }
		if (oneWay)
		{
			offset=left ? -reserved*.5f : reserved*.5f;
			return true;
		}
		// Leave enough room for both general directions outside the red strip.
		if (width-reserved<520.f)
		{
			if (!left) offset=reserved*.5f;
			return !left;
		}
		offset=(width-reserved)*.25f+(left?-.5f:.5f)*reserved;
		return true;
	}
};

// One winner for each merge. Vehicles on the circle keep priority, then road type,
// arrival time and a stable pool index break ties. Never make a vehicle stop mid-turn.
struct FApproach
{
	int Node=-1;
	int Rank=0;
	float Distance=0;
	int Slot=0;
	bool YieldsTo(const FApproach& other) const
	{
		if (Node<0 || other.Node!=Node || other.Slot==Slot || Distance<220 || other.Distance>1450) return false;
		if (other.Distance<220) return true;
		if (Rank!=other.Rank) return Rank>other.Rank;
		return Distance!=other.Distance?Distance>other.Distance:Slot>other.Slot;
	}
};
// How far (cm) a walker steps out of a rider's way. Ahead and side are the walker's position
// relative to the rider's direction of travel, speed is cm/s. Zero when there is no danger.
inline float StepAside(float ahead,float side,float speed)
{
	const float reach=std::min(speed*1.4f,2200.f);
	if (speed<280.f || ahead<0.f || ahead>reach || std::abs(side)>=190.f) return 0;
	return std::clamp(190.f-std::abs(side),45.f,130.f);
}
// A car may enter a junction only if it can clear it: room for its own length past the exit.
inline bool ExitBlocked(float tailOfNextCar,float nextSpeed,float ownLength)
{
	return nextSpeed<150.f && tailOfNextCar<ownLength+150.f;
}
inline float ApproachSpeed(float gap,float cruise)
{
	return std::min(cruise,std::sqrt(2.f*650.f*std::max(0.f,gap)));
}
}
