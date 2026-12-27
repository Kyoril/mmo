# sfx_gen

Pipeline for generated sound effects in `data/client/Sound/`.

| File | Purpose |
|---|---|
| `postprocess.py` | trim silence, fade, peak-normalise, convert to 44.1 kHz mono 16-bit WAV |
| `fetch.py` | signed URL -> download -> postprocess; also builds audition reels |
| `layer.py` | mix separately generated layers into one sound (`MIXES` in a recipe), also seamless loops (`"loop": True`) |
| `recipes/mage_layers.py` | the mage's layers and mixes |
| `recipes/warrior.py` | the checked-in prompt table for the warrior ability set |

Requires `numpy` and `ffmpeg` on PATH.

## Why postprocessing is mandatory

Text-to-sound models return a fixed-length clip padded with near-silence and mixed well
below full scale. A verification take came back at **-24 dBFS peak with 1.06 s of dead tail
on a 1.2 s clip**. Dropped straight into the game that is inaudible, and it wastes memory
on silence. Nothing goes into `data/client` without `process()`.

## The loop

1. Generate with the ElevenLabs MCP connector (`eleven_text_to_sound_v2`), 4 variations per
   sound, using the prompt and duration from the recipe table.
2. `python tools/sfx_gen/fetch.py <out.wav> <target_dbfs> "<signed-url>"` for each take.
3. Pick the best take per sound.
4. `python tools/sfx_gen/fetch.py --audition audition.wav <wav> ...` and have a human listen
   to the whole set before anything is committed.

Signed URLs expire (2 hours), so fetch promptly.

## Long loops

Water beds, zone ambience and long cast loops are shipped as OGG Vorbis, an eighth of the size of the WAV:

```
ffmpeg -i loop.wav -map 0:a -map_metadata -1 -c:a libvorbis -q:a 6 -fflags +bitexact -flags:a +bitexact loop.ogg
```

- Do not trim, fade or resample: the file must keep its exact number of samples, or the loop gets a seam.
- At quality 6 the error of a 44.1 kHz recording stays about 8 dB below what the recording masks itself.
  `ForestNormalDay` is a 22 kHz recording and needs 8, at 6 the error around 2 kHz comes close to being heard.
- Encode from the original recording, never from an OGG. The WAV files of the loops converted on 2026-12-27
  are in the history of `data/client`, in the commit before "Long sound loops as OGG".

## Prompting notes

Ask for dry close-mic recordings with no reverb and no music: the game supplies its own 3D
space, and a baked-in tail smears the transient that makes an impact read as an impact.
State the decay explicitly -- "very fast decay" is the single most useful phrase for
combat impacts.

## Voices of the player characters

Many short lines are recorded as a few long takes, so that a voice keeps its timbre. The texts and
directions are in `recipes/player_voices.py`; `cut_takes.py <status.json>` downloads the takes and cuts
them into files for every language, `recipes/author_player_voices.py --apply` wires them.
The German NPCs work the same way from `recipes/npc_voices_de.py` (`cut_takes.py --recipe npc_voices_de`).
"[urgent, in combat]" raises a voice of `eleven_v4` by about 50 Hz: direct "[firm, low]" instead when it
sounds too high.
