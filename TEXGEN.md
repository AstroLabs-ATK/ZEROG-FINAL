# ZERO-G TEXGEN (texture generator)

**Status: written and tested on the PC only (the new `TG*` checks). The Vita app has been syntax-checked against the Vita headers with a host compiler. It has not been built by the VitaSDK or run on a Vita, and nothing has been judged by ear.**

## What it is
Four tracks. Each track has two synth layers (Level, Pitch, Wave, Tone, Reso, Motion, Rate, Drift, Sub, Noise, Spread) and a texture rack (Wobble, Dropout, NoiseBed, Worn, Vinyl, Stutter),
28 dials in all (`cascade.h`). Dials are linked: turning one moves others, one pass and at most two hops, so it cannot loop. All link weights are first guesses.

- **Vault** (`vault.h`): three dials of 0 to 99. The combination plus a step number gives every random draw, so a result is recalled exactly from its code, for example `37-81-04`.
- **Learner** (`vibes.h`): keep or discard a candidate and each dial's range moves toward or away from it. A width floor (0.12 of the dial) stops it collapsing to one sound.
  It learns what you keep; it does not know what sounds good. The learned ranges are saved in `ux0:data/zerog_texgen/ranges.txt`.
- **Candidates and names** (`batch.h`, `names.h`): five at a time, each with a galactic name (576 combinations, no repeats until all are used).
- **Mixer** (`layer.h`): tracks sum with gain, pan and mute. The layer cost (2 % of a core at 444 MHz) is an ESTIMATE; the texture costs come from your B5 run.
  If the audio thread is slow three blocks in a row, the app drops a track and says so on screen.
- **Photo and planets** (`planets.h`): optional `ux0:data/zerog_texgen/seed.jpg` leans the first candidates toward the picture (strength 0.4), sets the vault from a tolerant hash of the picture,
  and draws the four heaviest planets of its world as the tracks. The tolerant hash usually survives a 1 % change but can flip near a step edge.
  Aiming at a planet by moving the Vita is not in this version; L/R pick the track.

## Controls
L/R track, up/down candidate, Cross audition, Square keep (also saved as a file in `ux0:data/zerog_texgen/kept/`), Start discard, Triangle new batch, Circle mute,
left/right turn the vault dial (Select + left/right picks the dial), Select + Cross restore the track's previous sound, Select + Start for 1 s quits.

## Safety
The master level is soft-clipped and held near -9 dBFS peak. Start with the headphone volume low. It is unsafe homebrew (it writes to `ux0:data/`).

## Not done
Per-layer looper and chop, granular engine, reverb, a real tape stage and the better resampler (the cubic one is weak at high frequencies; the generator does not use it yet),
motion-sensor aiming, live camera. The load for four full tracks has not been measured on a Vita: run an M1-style test before trusting it.
