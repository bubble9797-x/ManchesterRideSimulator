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
