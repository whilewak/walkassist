# Print 2 — longer, deeper box

`clamp_box_print2.scad` is the exact model used for this print (from commit `addf43f`).
Open it in OpenSCAD to re-export the same STLs. The current model is `../clamp_box.scad`.

## Outside

| | Size |
|---|---|
| Length (along the cane) | **95.8 mm** |
| Width (across the cane) | **59.6 mm** |
| Depth (cradle face → front of lid) | **40.5 mm** |

## Inside

| | Size |
|---|---|
| Width | 52 mm |
| Length | 91 mm |
| Depth (floor → underside of lid) | 23 mm |
| Battery bay (bottom) | 27 mm along the cane |
| Divider | 2 mm thick, **7 mm** tall, full width |
| Electronics bay (top) | 62 mm (50 mm board + 1 mm each end + 10 mm spare for wires) |

## Openings (top end, heights above the inside floor)

| Opening | Size | Centre height |
|---|---|---|
| LED hole (left) | 5.3 mm | 12.65 mm |
| USB opening (middle) | 12 × 7 mm (10.5–17.5 mm) | 14 mm |
| Grip-wire hole (right) | 6 mm | 12.65 mm |

Bottom end: tip IMU cable hole 6 mm. Lid: buzzer grille. Cradle, zip-tie slots and
lid grooves are the same as print 1.

## What changed for print 3

| | Print 2 | Print 3 |
|---|---|---|
| Length | 95.8 mm | **86 mm** (`extra_top` 10 → 0.2; no spare room above the board) |
| Depth | 40.5 mm (23 mm inside) | **41 mm** (23.5 mm inside, `min_inner_d`) |
| Divider | 7 mm tall, full width | **10.5 mm** tall in the middle, **3 mm** tall for the last 6 mm at each side (`divider_edge_h`, `divider_edge_w`) |
| USB opening centre | 14 mm | **16 mm** (12.5–19.5 mm), same 12 × 7 mm size |
| LED and grip-wire holes | 12.65 mm | **16 mm**, level with the USB centre |
| Tip IMU cable hole (bottom end) | 6 mm, 12.9 mm above the floor (blocked by the battery) | 6 mm, moved to the left edge (1 mm from the side wall) and up: top edge 3 mm below the top of the box, 16.9–22.9 mm above the floor, so the cable passes over the battery (`cable_x`, `cable_from_top`) |
| Width | 59.6 mm | 59.6 mm |
