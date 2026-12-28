#pragma once

#include <algorithm>
#include <cstdint>

/**
 * Rules of Heroes & Villains: who is in it, what their powers do and how a match is won. The cast,
 * their names, looks and powers were invented for this game. Engine-free, tested by SimTests.
 * Distances are metres.
 */
namespace MRHero
{
	enum class EKind : uint8_t
	{
		Beam,  // hits the first thing in line
		Swing, // everyone close in front
		Slam,  // everyone around the user
		Bomb,  // everyone around the point aimed at
		Dash,  // rushes forward, hitting whoever is in the way
		Pull,  // drags the target in
		Guard, // a few seconds of taking a quarter of the damage
	};
	struct FPower { const char* Name; EKind Kind; float Damage, Force, Range, Cone, Cost, Wait; };

	enum EExtra : uint32_t { Cape = 1, Pauldrons = 2, Ring = 4, Tanks = 8, Horns = 16, Scarf = 32, Goggles = 64, Spines = 128, Wire = 256, Cowl = 512 };
	struct FColour { float R, G, B; };
	struct FHero
	{
		const char* Name;
		const char* Title;
		const char* About;
		bool Villain;
		float Health, Speed, Jump, Fly; // m/s, metres, m/s (0: stays on the ground)
		FPower Powers[3];
		FColour Suit, Trim, Glow;
		uint32_t Extras;
		int Height, Body, Skin, Hair, HairColour;
	};

	constexpr int Count = 10, PerSide = 5, TeamSize = 3, WinScore = 12;
	inline const FHero& Hero(int I)
	{
		static const FHero Cast[Count] = {
			{ "Meridian", "The city's strongest", "Flies, shrugs off hits and carries noon in both fists.", false, 360, 7.0f, 4.f, 26.f,
				{ { "Noon beam", EKind::Beam, 8, 5, 70, 2.4f, 9, .34f }, { "Haymaker", EKind::Swing, 29, 22, 4.5f, 55, 20, 1.1f }, { "Skyfall", EKind::Slam, 57, 18, 11, 180, 60, 9 } },
				{ .55f, .16f, .03f }, { .05f, .07f, .12f }, { 1.f, .72f, .15f }, Ring | Pauldrons, 192, 2, 6, 1, 0 },
			{ "Quickstep", "Fastest courier alive", "Delivers before you order. Hits before you blink.", false, 240, 15.f, 3.f, 0,
				{ { "Flurry", EKind::Swing, 8, 4, 3.6f, 50, 5, .17f }, { "Run through", EKind::Dash, 23, 14, 16, 30, 18, 1.4f }, { "Second wind", EKind::Guard, 0, 0, 0, 0, 40, 8 } },
				{ .01f, .30f, .30f }, { .85f, .82f, .2f }, { .55f, 1.f, .12f }, Goggles | Scarf, 170, 0, 3, 7, 9 },
			{ "Switchyard", "Overhead line engineer", "Keeps the trams running. Borrows their power after hours.", false, 290, 6.2f, 3.f, 0,
				{ { "Arc lance", EKind::Beam, 15, 6, 45, 3.f, 11, .42f }, { "Magnet line", EKind::Pull, 24, 16, 38, 5, 18, 2.2f }, { "Live rail", EKind::Bomb, 54, 13, 34, 8, 55, 9 } },
				{ .78f, .60f, .02f }, { .08f, .08f, .09f }, { .10f, .55f, 1.f }, Tanks | Goggles | Wire, 176, 1, 8, 5, 0 },
			{ "Mosscoat", "The moor itself", "Slow to anger, slower to fall. Peat, stone and patience.", false, 380, 5.0f, 2.4f, 0,
				{ { "Stone fist", EKind::Swing, 12, 15, 4.2f, 60, 12, .98f }, { "Boulder", EKind::Bomb, 19, 14, 40, 4.5f, 24, 2.8f }, { "Peat skin", EKind::Guard, 0, 0, 0, 0, 45, 11 } },
				{ .06f, .15f, .04f }, { .23f, .20f, .16f }, { .55f, 1.f, .12f }, Spines | Pauldrons, 200, 2, 4, 6, 10 },
			{ "Undertow", "Voice of the Irwell", "Moves water, and anything standing in it.", false, 300, 6.4f, 3.4f, 14.f,
				{ { "Jet", EKind::Beam, 11, 12, 40, 4.f, 8, .30f }, { "Riptide", EKind::Pull, 23, 18, 30, 9, 20, 2.4f }, { "Flood", EKind::Slam, 61, 24, 13, 180, 55, 9 } },
				{ .02f, .08f, .24f }, { .55f, .72f, .78f }, { .10f, .55f, 1.f }, Cape | Cowl, 168, 1, 2, 3, 8 },
			{ "Gildedge", "Owns the street you are standing on", "Plated in other people's money. Buys the block, then sends the bill.", true, 350, 7.6f, 3.4f, 0,
				{ { "Coin shot", EKind::Beam, 10, 5, 65, 2.2f, 10, .36f }, { "Backhand", EKind::Swing, 33, 21, 4.4f, 55, 21, 1.15f }, { "Foreclosure", EKind::Bomb, 30, 16, 45, 9, 62, 9.5f } },
				{ .02f, .09f, .06f }, { .80f, .52f, .10f }, { 1.f, .72f, .15f }, Pauldrons | Tanks | Wire | Goggles, 186, 2, 4, 0, 0 },
			{ "Blackdamp", "What the pits left behind", "Dead air from the old mines, wearing a miner's coat.", true, 290, 6.4f, 3.f, 11.f,
				{ { "Choke", EKind::Beam, 10, 3, 28, 7.f, 7, .28f }, { "Drag under", EKind::Pull, 23, 18, 32, 7, 20, 2.3f }, { "Firedamp", EKind::Slam, 67, 20, 10, 180, 60, 9 } },
				{ .03f, .03f, .035f }, { .12f, .10f, .08f }, { .70f, .20f, 1.f }, Cape | Cowl | Tanks, 182, 1, 0, 0, 0 },
			{ "Clinker", "Furnace with a grudge", "Two metres of slag. The fire is still lit.", true, 380, 5.2f, 2.4f, 0,
				{ { "Hammer", EKind::Swing, 14, 16, 4.2f, 60, 9, .74f }, { "Slag shot", EKind::Bomb, 17, 11, 38, 4.5f, 21, 1.9f }, { "Blowout", EKind::Slam, 30, 22, 12, 180, 58, 9 } },
				{ .10f, .05f, .035f }, { .28f, .10f, .03f }, { 1.f, .12f, .10f }, Horns | Spines | Pauldrons, 200, 2, 9, 0, 0 },
			{ "Dead Air", "Pirate broadcaster", "Every speaker in the city is a mouth.", true, 270, 6.6f, 3.2f, 0,
				{ { "Feedback", EKind::Swing, 11, 8, 14, 22, 8, .32f }, { "Drop", EKind::Bomb, 35, 18, 42, 5, 24, 2.1f }, { "White noise", EKind::Slam, 37, 26, 14, 180, 58, 9 } },
				{ .16f, .02f, .22f }, { .82f, .20f, .42f }, { .70f, .20f, 1.f }, Goggles | Wire | Spines, 174, 0, 5, 7, 9 },
			{ "Needlework", "Finest tailor on Deansgate", "Everyone gets measured twice.", true, 240, 11.f, 5.f, 0,
				{ { "Stitch", EKind::Beam, 14, 3, 42, 1.6f, 9, .36f }, { "Cut and run", EKind::Dash, 28, 9, 14, 28, 19, 1.5f }, { "Pin cushion", EKind::Bomb, 41, 6, 36, 7, 54, 8.5f } },
				{ .34f, .02f, .05f }, { .75f, .75f, .78f }, { .85f, .95f, 1.f }, Scarf | Cowl | Wire, 178, 0, 2, 4, 7 },
		};
		return Cast[I < 0 || I >= Count ? 0 : I];
	}

	/** One fighter's strength, energy and waiting times. */
	struct FState
	{
		float Health = 100, Energy = 100, Wait[3] = {}, Guarding = 0, SinceHit = 100;

		void Reset(const FHero& H) { *this = FState(); Health = H.Health; Wait[2] = H.Powers[2].Wait * .5f; } // nobody opens with their biggest move
		bool Alive() const { return Health > 0; }
		bool Ready(const FHero& H, int I) const { return I >= 0 && I < 3 && Alive() && Wait[I] <= 0 && Energy >= H.Powers[I].Cost; }
		bool Use(const FHero& H, int I)
		{
			if (!Ready(H, I)) return false;
			Energy -= H.Powers[I].Cost;
			Wait[I] = H.Powers[I].Wait;
			if (H.Powers[I].Kind == EKind::Guard) { Guarding = 3.5f; Health = std::min(H.Health, Health + H.Health * .22f); }
			return true;
		}
		void Tick(const FHero& H, float Dt)
		{
			for (float& W : Wait) W = std::max(0.f, W - Dt);
			Guarding = std::max(0.f, Guarding - Dt);
			SinceHit += Dt;
			Energy = std::min(100.f, Energy + Dt * 20.f);
			if (Alive() && SinceHit > 6.f) Health = std::min(H.Health, Health + Dt * H.Health * .06f);
		}
		/** Returns true if this hit put them down. */
		bool Hurt(float Damage)
		{
			if (!Alive() || Damage <= 0) return false;
			SinceHit = 0;
			Health = std::max(0.f, Health - Damage * (Guarding > 0 ? .25f : 1.f));
			return !Alive();
		}
	};

	/** What a computer-run fighter does at this distance: a power, or -1 to keep moving. */
	inline int Choose(const FHero& H, const FState& S, float Metres, int Close)
	{
		auto Reaches = [&](int I)
		{
			const FPower& P = H.Powers[I];
			if (P.Kind == EKind::Guard) return S.Health < H.Health * .45f;
			if (P.Kind == EKind::Slam) return Metres < P.Range * .75f && (Close > 1 || S.Health < H.Health * .6f);
			return Metres < P.Range * .92f;
		};
		for (const int I : { 2, 1, 0 }) if (S.Ready(H, I) && Reaches(I)) return I;
		return -1;
	}
	/** The distance a computer-run fighter tries to keep. */
	inline float KeepAway(const FHero& H)
	{
		const FPower& P = H.Powers[0];
		return P.Kind == EKind::Swing ? P.Range * .6f : std::min(P.Range * .5f, 20.f);
	}

	struct FMatch
	{
		int Score[2] = {}; // heroes, villains
		float Clock = 0;
		bool Over() const { return Score[0] >= WinScore || Score[1] >= WinScore; }
		void Down(bool VillainFell) { if (!Over()) ++Score[VillainFell ? 0 : 1]; }
		bool HeroesWon() const { return Score[0] > Score[1]; }
	};
}
