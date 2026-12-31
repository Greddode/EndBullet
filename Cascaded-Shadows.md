# Cascaded shadow maps

A Directional light's `shadow_cascades` field (1 to 3, default 1) splits the realtime shadow into several maps.

- 1: one map covers `shadow_distance` (as before).
- 2 or 3: extra maps cover about 30% (and 12%) of the distance around the camera, so nearby shadows use far more texels per metre.
  The shader chooses the map by distance from the eye and reduces the normal offset per map.

Cost: one extra shadow pass per cascade (3 cascades about double the shadow time in the stress scene). Use 1 for short distances, 2 or 3 for long ones.
Baked shadow mode always uses 1. The Direct3D 11 shader is written the same way but has not been run.
