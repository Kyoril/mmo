# Armour that looks like its icon

About 35 older armour items show something else on the character than on their icon. This work gives them
clothes of their own.

## Why

A player buys a "Frayed Robe" with a robe on the icon and gets a dyed bodice (women) or a dyed short
battlemage top (men). Compared on 2026-12-24, icon against the four player models:

- None of the eight robes is a robe.
- The belts of the sets are hoops 5 to 8 cm off the body, made to fit over any jerkin. The Frayed Belt
  carries a blue gem, sashes and cords are thick leather belts.
- Five mail tops and three mail trousers show no rings.
- Single pieces: the Rough Leather Cap is a hood, the Mystic Apprentice's Cowl is a circlet on women, the
  Reedwalker and Furrow-Walker Boots are ankle boots, the Harmony Leggings are purple.

## Goals

- What the icon shows is what the character wears: same kind of garment, same cut, same colours.
- The clothes follow the body. Robes lie on chest and waist and fall narrowly to the calf, sleeves end on the
  forearm, belts lie flat (about 1 cm over the cloth). The user has turned down voluminous belts, sleeves and
  robes several times.
- Soft normals, detailed painted textures, a grown-up stylized look (Darksiders, Blizzard), muted colours.
- Bracers, gloves, trousers and boots stay visible beside a robe.

Not wanted: plain recolours, wide shapeless robes, comic colours, noisy dark tiling, new images from paid services.

## Approaches

1. **Dye existing garments.** Cheap, and the cause of the problem.
2. **Bought or generated 3D models.** Did not match the style of the game when tried for weapons, and do not follow
   the body.
3. **Own garments cut from the body (chosen by the user).** Built from the body mesh itself, so they fit by
   construction; painted after the icon. Known from the habit of the Hollow Choir.

## Decisions

- The icon is the concept picture.
- A finished sample comes first: the Frayed set (robe, belt, bracers, trousers) and the Old Innkeeper's Belt on man and
  woman, shown in the client. The rest is built after the user has approved it: robes, belts, mail, single pieces.
- All four player bodies get every piece. The elves have meshes of their own on the human skeletons.
- Thick tops (jerkins, starter shirts) are drawn in at the waist, so that a flat belt lies on them instead of in them.
- People who wear the same displays change with them.
- The branch starts from `feature/more-npc-outfits`, which changes the same body meshes and brings `Slim_Belt`.

## Left to the builder

Names of sub meshes and materials, number of folds, layout of the pictures, triangle counts within the range of the
garments that exist (up to about 3500 per robe).

## Done when

- The user has approved the sample in the client, then the rest.
- `tools/tests/test_armor_looks.py` guards that robes show a robe, that belts stay close and that every piece exists on
  all four bodies.
- Client pictures standing, running, sitting and casting show no skin through the cloth.
- The fast gate is green.
