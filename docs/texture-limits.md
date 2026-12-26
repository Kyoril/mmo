# Texture sizes in releases

`data/client` keeps textures in the size they were made in. The release gets smaller ones: the `cook` job of the nightly
drops the largest mip levels of every texture above its limit and puts the result into `client-overlay.zip`, which the
deployer lays over the data checkout before it compiles the patch. Nothing is compressed again, the levels which stay
are copied byte for byte. A client which runs from the repository still shows the full textures.

The limits are in [deploy/patch/texture_limits.txt](../deploy/patch/texture_limits.txt), one `<limit> <path>` per line:

- The limit for `Models/`, `Particles/` and `Textures/` is 1024 pixels.
- A line for a single texture is an exception. The longest matching path counts.
- `Interface/` has no limit; its paintings fill the screen. Icons are at most 128 × 128 in the repository itself.

## When a texture looks blurred in the release

Add a line with 2048 for it. This helps textures which many props share, which show cut-out leaves, or which the camera
gets close to. Take its normal and roughness textures along.

To see a texture in its release size, cook a copy of the data and point the client's `dataPath` at it. This also cooks the
shaders of the current platform:

```powershell
mmo_cook all --data data/client --out <dir> --texture-limits deploy/patch/texture_limits.txt
```

A texture without mip levels can't be reduced. The cook warns about it and ships it in full size;
`tools/tests/test_texture_limits.py` finds such textures and misspelled paths before a release does.

## How the limit was chosen

Measured on 2026-12-26 with 171 used textures above 1024 pixels: 143 of them hold hardly any detail in the levels above
(RMS difference below 3 of 255 after scaling down and up again). In pictures of the same places at 2560 × 1440, nothing was
visible at normal distance or on the head in character creation. Right in front of a wall, the abbey's columns and the
mage tower's bricks were softer. These and the textures with a larger difference are the exceptions.
