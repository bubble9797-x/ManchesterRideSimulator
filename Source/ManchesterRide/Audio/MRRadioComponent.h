#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "Sim/RadioSynth.h"
#include <atomic>
#include "MRRadioComponent.generated.h"

/**
 * Plays the fictional stations from Sim/RadioSynth.h for the local rider, separately from the
 * vehicle sounds, so the radio can be a flat helmet speaker or a positioned speaker on the bike.
 * Created on first use. Never replicated.
 */
UCLASS()
class MANCHESTERRIDE_API UMRRadioComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UMRRadioComponent(const FObjectInitializer& ObjectInitializer);

	/** Station 0 fades out and stops. Volume 0 pauses the current track in place. */
	void Play(int32 Station,int32 Track,float Volume,bool bFromBike,bool bHelmetSpeaker);
	void Chime() { ChimeRequest.store(true); }
	/** Counts tracks that ended by themselves. */
	int32 Advances() const { return AdvanceCount.load(); }

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	std::atomic<int32> TargetStation{0}, TargetTrack{0}, AdvanceCount{0};
	std::atomic<float> TargetGain{0};
	std::atomic<bool> HelmetSpeaker{false}, ChimeRequest{false};
	double SilentSince=0;
	// Audio thread
	MRRadio::FSynth Synth;
	MRRadio::FHelmetSpeaker Speaker;
	float Rate=48000, SpeakerMix=0;
};
