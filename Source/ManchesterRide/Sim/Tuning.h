#pragma once

#include "RideSimTypes.h"

#include <algorithm>

/**
 * Workshop parts: what a rider has fitted to one vehicle, and what that does to its real measurements.
 * Engine-free, tested by SimTests. Everything is free. The packed code is what gets saved and sent.
 */
namespace MRSim
{
	enum class EKit : uint8_t { None, RoadLegal, Commuter, Throttle, Extreme, Count };

	struct FTune
	{
		static constexpr int Most = 3;
		int Power = 0;      // motor, engine, or the rider's drivetrain on a pedal bike
		int Suspension = 0; // firmer springs, better damping, harder landings survived, higher hops
		int Tyres = 0;
		int Brakes = 0;
		int Weight = 0;     // lighter parts
		int Gearing = 0;    // 0 standard, 1 quicker off the line, 2 higher top speed
		int Kit = 0;        // EKit: pedal bicycles only

		void Clean()
		{
			for (int* V : { &Power, &Suspension, &Tyres, &Brakes, &Weight }) *V = std::min(Most, std::max(0, *V));
			Gearing = std::min(2, std::max(0, Gearing));
			Kit = std::min(int(EKit::Count) - 1, std::max(0, Kit));
		}
		uint32_t Code() const
		{
			FTune T = *this; T.Clean();
			return uint32_t(T.Power | T.Suspension << 2 | T.Tyres << 4 | T.Brakes << 6 | T.Weight << 8 | T.Gearing << 10 | T.Kit << 12);
		}
		static FTune FromCode(uint32_t C)
		{
			FTune T;
			T.Power = C & 3; T.Suspension = C >> 2 & 3; T.Tyres = C >> 4 & 3; T.Brakes = C >> 6 & 3; T.Weight = C >> 8 & 3;
			T.Gearing = C >> 10 & 3; T.Kit = C >> 12 & 7;
			T.Clean();
			return T;
		}
	};

	inline bool CanFitKit(const FVehicleParams& Stock) { return Stock.Powertrain.Type == EPowertrain::Pedal; }

	inline FVehicleParams ApplyTune(const FVehicleParams& Stock, FTune T)
	{
		T.Clean();
		FVehicleParams P = Stock;
		FPowertrainParams& E = P.Powertrain;
		constexpr float Rider = 78.f;

		if (T.Kit > 0 && CanFitKit(Stock))
		{
			struct FKitSpec { bool bThrottle; float Watts, Newtons, Cutoff, Wh, Kg; };
			static const FKitSpec Kits[] = {
				{ false, 0.f, 0.f, 0.f, 0.f, 0.f },
				{ false, 500.f, 90.f, 6.94f, 380.f, 5.f },      // 250 W rated, stops helping at 15.5 mph
				{ false, 1000.f, 150.f, 12.5f, 620.f, 7.f },    // 28 mph
				{ true, 1800.f, 240.f, 16.5f, 900.f, 10.f },    // 37 mph
				{ true, 5500.f, 390.f, 25.f, 1500.f, 17.f },    // 56 mph
			};
			const FKitSpec& K = Kits[T.Kit];
			E.Type = K.bThrottle ? EPowertrain::ElectricThrottle : EPowertrain::PedalAssist;
			E.MotorPeakPowerW = K.Watts;
			E.MotorPeakForceN = K.Newtons;
			E.MotorCutoffSpeed = K.Cutoff;
			E.BatteryWh = K.Wh;
			P.TopSpeed = std::max(P.TopSpeed, K.Cutoff + 1.f);
			const float Was = P.Mass;
			P.Mass += K.Kg;
			for (FSuspensionParams* S : { &P.Front, &P.Rear }) S->Stiffness *= P.Mass / Was; // keep the same sag
			P.MaxBrakeForceFront *= 1.f + 0.08f * T.Kit;
			P.MaxBrakeForceRear *= 1.f + 0.08f * T.Kit;
			P.ConversionKit = T.Kit;
		}

		const float More = float(T.Power);
		E.RiderSustainedPowerW *= 1.f + 0.10f * More;
		E.RiderPeakForceN *= 1.f + 0.05f * More;
		E.MotorPeakPowerW *= 1.f + 0.22f * More;
		E.MotorPeakForceN *= 1.f + 0.10f * More;
		E.PeakTorqueNm *= 1.f + 0.12f * More;
		E.RedlineRpm *= 1.f + 0.04f * More;
		E.PeakTorqueRpm *= 1.f + 0.04f * More;
		if (E.Type != EPowertrain::Pedal) E.MotorCutoffSpeed *= 1.f + 0.12f * More;
		P.TopSpeed *= 1.f + 0.08f * More;
		if (T.Gearing == 1)
		{
			E.FinalDrive *= 1.12f; E.MotorPeakForceN *= 1.10f; E.RiderPeakForceN *= 1.06f;
			E.MotorCutoffSpeed *= 0.94f; P.TopSpeed *= 0.94f;
		}
		else if (T.Gearing == 2)
		{
			E.FinalDrive *= 0.90f; E.MotorPeakForceN *= 0.92f; E.RiderPeakForceN *= 0.95f;
			E.MotorCutoffSpeed *= 1.10f; P.TopSpeed *= 1.10f;
		}

		const float Spring = 1.f + 0.10f * T.Suspension, Damping = 1.f + 0.12f * T.Suspension;
		for (FSuspensionParams* S : { &P.Front, &P.Rear })
		{
			S->Stiffness *= Spring; S->CompressionDamping *= Damping; S->ReboundDamping *= Damping;
		}
		P.LandingStrength *= 1.f + 0.25f * T.Suspension;
		P.Wheelie.BunnyHopSpeed *= 1.f + 0.08f * T.Suspension;

		P.TyreGrip *= 1.f + 0.07f * T.Tyres;
		P.RollingResistance *= 1.f - 0.06f * T.Tyres;
		P.MaxBrakeForceFront *= 1.f + 0.12f * T.Brakes;
		P.MaxBrakeForceRear *= 1.f + 0.12f * T.Brakes;
		P.Mass -= std::max(0.f, P.Mass - Rider) * 0.07f * T.Weight;
		return P;
	}
}
