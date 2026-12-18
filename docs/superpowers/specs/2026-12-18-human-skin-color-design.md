# Skin color for humans

Requested 2026-12-18: male and female humans choose their skin color; armor which is painted onto the
body (trousers, gloves, bracers) keeps showing the chosen skin through its holes.

## Approaches

1. **A material per tone (picked).** The five painted skin textures for body and head already exist.
   Each tone is a material instance of the existing body or head material which replaces one texture.
2. A tint parameter in the skin materials: free color choice, but it also tints lips, nails and shading,
   and the body material needs a new shader.

## Design

- `HumanMale.char` and `HumanFemale.char` have a "Skin Color" material group (ids 5 and 8) with the
  values Warm, Golden, Brown, Dark and Fair. Warm is the look from before: characters and NPCs without
  a stored value keep it.
- The group covers every sub mesh which shows skin, also the skin parts of armor (`Boots_*_02`,
  `Bracers_Sentinel_01`, `Chest_Haven_Skin`, female `Chest_Peasant_01`). **A new armor piece with a skin
  part of its own must be added to this group**, otherwise it stays Warm.
- Painted armor needs no change. `ApplyMaterialLayer` makes a layer instance whose parent is the material
  the sub mesh has at that moment. Customization is applied before items everywhere, so the parent is the
  chosen skin. This holds only for `material_layers`: an item must never put a `material_overrides` entry
  on a skin sub mesh, it would replace the skin. No item display does so today.
- The protocol and the database are unchanged.

**Not included:** undead humans, orcs, and changing the skin color of an existing character.
