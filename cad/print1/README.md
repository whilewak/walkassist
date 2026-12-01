# Print 1 — first full clamp box (printed 11/25)

![Print 1 on the cane with the Nano on the mini breadboard and the 9 V battery](print1_photo.jpg)

`clamp_box_print1.scad` is the exact model used for this print (from commit `27240fe`).
Open it in OpenSCAD to re-export the same STLs. The current model is `../clamp_box.scad`.

## Outside

| | Size |
|---|---|
| Length (along the cane) | **85.8 mm** |
| Width (across the cane) | **59.6 mm** |
| Depth (cradle face → front of lid) | **37.5 mm** (sticks out ~27.5 mm from the shaft surface) |
| Lid | 54.2 × 83.2 × 2.2 mm (+ 0.5 mm click bump) |

## Inside

| | Size |
|---|---|
| Width | 52 mm |
| Length | 81 mm |
| Depth (floor → underside of lid) | 20 mm |
| Battery bay (bottom) | 27 mm along the cane; 9 V lies flat, 2.5 mm under the lid |
| Divider | 2 mm thick, **10.5 mm** tall |
| Electronics bay (top) | 52 mm (50 × 50 mm board + 1 mm each end) |
| Tallest part allowed on the board | 15.4 mm |

## Openings

| Where | Opening |
|---|---|
| Top end | LED hole 5.3 mm (left), **USB opening 13 × 9 mm (middle)**, grip-wire hole 6 mm (right) |
| Bottom end | Tip IMU cable hole 6 mm |
| Lid | Buzzer grille |
| Underneath | 3 pairs of zip-tie slots (2.4 × 5.8 mm) + floor grooves |

## Key settings

| Setting | Value |
|---|---|
| `shaft_d` / `liner_t` / `fit` | 22 / 1.0 / 0.4 mm (bore 24.4 mm) |
| `tie_w` × `tie_t`, `tie_count` | 4.8 × 1.4 mm, 3 ties |
| `pcb_w` × `pcb_l` | 50 × 50 mm |
| `board_gap` / `parts_h` | 3 / 10 mm |
| Battery (`batt_l` × `batt_w` × `batt_t`) | 48.5 × 26.5 × 17.5 mm, fat side down |
| `wall` | 2.4 mm (side walls 3.8 mm with the lid grooves) |
| Lid: `lid_t` / `dovetail_angle` / `slide_clear` / `detent_h` | 2.4 mm / 30° / 0.3 mm / 0.5 mm |
| `min_inner_d` | 20 mm |
| Divider height | 60 % of `batt_t` (10.5 mm) |

## What changed for print 2

| | Print 1 | Print 2 |
|---|---|---|
| Length | 85.8 mm | 95.8 mm (+10 mm room above the board, `extra_top`) |
| Depth | 37.5 mm (20 mm inside) | 40.5 mm (23 mm inside, `min_inner_d`) |
| Divider height | 10.5 mm | 7 mm (`divider_h`) |
| USB opening | 13 × 9 mm, too low for the Nano's plug | 12 × 7 mm, raised toward the lid (centre 14 mm above the floor, 10.5–17.5 mm) |

The cradle, zip-tie slots and lid grooves are the same, so the fit and slide tests
from print 1 still apply.
