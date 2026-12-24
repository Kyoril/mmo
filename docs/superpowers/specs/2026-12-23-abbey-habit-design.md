# The habit of the Hollow Choir

Clothes for the twelve ordinary undead of the abbey (units 58, 82, 83, 89-95, 223, 224).

## Why

The first version (675b5df9) dressed them in recoloured parts of existing sets. The user turned it
down: arbitrary, flat, belts thick and standing off the body, sets visibly mixed. A second try with
wide monk habits was turned down as well. The user then chose a painted concept (2026-12-23) as the
direction, saw one finished chorister in the client and asked for the other eleven in that style.

## Goals

- One costume language: whoever sees two of them knows that they belong to the same abbey.
- Every rank is told apart by layers and by the cloth of its tabard, not by loud colours.
- Garments of their own, cut to the body, with painted trim. Belts are slim and lie against the cloth.
- The undead look dead: grey skin, hollow eyes, no rosy faces.

Not wanted: parts of player sets or boss regalia, plain recolours, wide shapeless robes, new images
from paid services.

## Approaches

1. **Recolour stock garments.** Cheap; this is what was turned down.
2. **Repaint fitted stock garments (battlemage chest, sentinel tabard).** Better cut, but players wear
   the same shapes, so the choir would look like badly dressed players.
3. **Own garments (chosen).** Built from the body itself, so they fit by construction; one atlas per
   cloth. The meshes of the two bodies grow, but nothing of it is drawn unless an item display shows it.

## The costume

- Charcoal tunic to the knee, sleeves to the elbow, slim leather belt with a small brass buckle.
- Tabard before and behind with a chain border; the emblem is an open ring above a chevron.
- Pointed hood with a short shoulder yoke. Linen wraps on forearms and shins, dark trousers, plain shoes.
- Hems are torn (alpha mask of `Armor_base.hmat`), lower parts are dirty, trim is worn.

| Unit | Costume |
|---|---|
| 89 Risen Novice | tunic with a narrow violet strip, no tabard, bare head |
| 95 Restless Novice | the same, darker, more torn, hood |
| 83 Choirbound Acolyte | full habit, violet tabard |
| 90 Mourning Chorister | full habit, black tabard, veil |
| 91 Hollow Chorister | full habit, bone white tabard |
| 224 Ashen Chorister | full habit, burnt and grey with ash |
| 93 Mourning Cantor | layered shoulder collar, split violet skirt, face veil |
| 94 Candlebearer | wax-stained bone white tabard, candles on the shoulders |
| 92 Gravewarden | blackened iron with brass edges over the tunic, violet tabard, mace and shield |
| 223 Abbey Sentinel | the same iron, closed helmet, cape, halberd |
| 82 Wax-Sealed Husk | the habit under a crust of wax |
| 58 Risen Laborer | patched linen, leather apron, neckerchief; no brass and no sign of the abbey |

## How it is built

- Sub meshes `Abbey_*` are appended to `HumanMale.hmsh` and `HumanFemale_V2.hmsh`, hidden by default.
  All existing chunks keep their bytes. A mesh loads the materials of its hidden parts too, so these parts
  name the skin material that is loaded anyway; only the item display brings in the pictures of the abbey.
- `Abbey_Neck` is the neck of the naked body. It is hidden together with `Naked_Body`, and without it a
  hole shows between the head and the collar.
- Materials and textures live in `Models|Textures/Character/Items/Abbey/`: one 1024 atlas per cloth
  (colour with mask, BC5 normals, metal and gloss), one 512 atlas per body for wraps, trousers and shoes,
  and dead skin for head and body.
- One item display per outfit shows the garments and sets their materials, on top of a display with the
  dead (442) or waxen (441) skin. The model rows 107-119 of the first version keep their ids. Client and
  editor tables stay identical.
- What only some ranks have is a sub mesh of its own: standing collar, plate, helmet, visor, cape, veil,
  cantor's vestments, candles, wax crust, apron. Colour variants share one relief.
- Shield, mace and halberd of the watch are meshes of their own (`Abbey_Shield|Mace|Halberd.hmsh`) and
  hang on the bones of the stock rows 171, 331 and 254.
- The candles use `PropsMasterEmissive`, so their flames glow in the dark hall.

## Done when

- The user has approved the chorister in the client (done), then the other eleven.
- The data test pins outfits, materials, hidden body parts and identical client and editor tables.
- Client pictures show every creature; walking and fighting show no skin through the cloth.
- The fast gate is green.
