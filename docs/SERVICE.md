# Service and recovery

Add a stop in World/MRServiceStops.h using a road node in world cm. The map,
nearest-stop action and offline route test share the table. These are fictional
service areas with map pins, without dedicated buildings. Nearest uses straight-line
distance. The service action checks the current bike, offline eligibility, radius
and speed again before saving.

Core/MRSaveGame stores RegionHours in FRideImpact order (torso, left arm, right
arm, legs, back). These estimates recover in parallel. The cumulative overall timer
can outlast individual regions after repeated impacts and retains older saves.
HEALME and clinic care reset the timers. Cleaning independently clears ClothingDirt.
UpdateRiderPose blends jacket colour locally in one-percent steps, scaled by
damage effect intensity. This is a tint, without fabric tear geometry.

## Motorcycle panels

FPartWear stores front, rear, body, drive, left and right channels. The first four
retain their previous weighting in overall condition. Pre-existing part saves
without sides initialise both sides from body wear. Repairs clear the complete
vehicle entry. To add a part, add an EPanel role and weight it in FPartWear::Panel.
Wrap only the corresponding shape calls in an FPanelScope in MRVehicleMeshBuilder.
Use the same local frame as the procedural mesh. The scope records the contiguous
range added in each material, so scopes on the same mesh must not overlap.

UpdatePanelDamage takes a clean copy of the affected section at first use and
derives positions and normals from that copy on wear or intensity changes. The
ground-contact model still uses the simulation parameters. Bent panels do not
create new collision bodies. Missing fittings on a given model have no range.
MRDamageEffects draws nine soft smoke puffs and three drips in a single section
at up to 24 updates per second. The effects are illustrative. They do not model
fuel consumption or leave persistent puddles. Regenerate the material with
Tools/damage_material.py through the Unreal Python commandlet.

## Phone

MRHandsetView.cpp owns case geometry and camera transitions. MRPhoneLayout.h
defines logical screen coordinates shared with MRHUD and menu hit testing. The
right hand target follows the solved eye through MRRiderBuilder. Keep the screen
and controller hit regions aligned when adjusting scale. The apps still use
the canvas. WebView2 is a Windows companion, separate from the game renderer.
