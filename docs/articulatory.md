# Articulatory layer (issue #118, first slice)

This is the first step of the articulatory direction in #117–#121: a
deterministic model that derives resonances from the shape of the vocal
tract rather than from table data alone.

## What ships now

`tubeResonances(areas, sectionLength, maxHz, count)` in `include/formant/area.h`
takes cross-sectional areas from the glottis to the lips and returns the first
resonances of the lossless tube. The lips are open (pressure release) and the
glottis is closed. Each section is a transmission line with characteristic
impedance proportional to 1/area. The input impedance is propagated from the
lips to the glottis, and resonances are peaks of its magnitude, refined with a
parabolic fit.

Only area ratios matter, so scaling every area leaves the result unchanged.
The tests check the uniform 17.5 cm tube against its quarter-wave resonances
(500, 1500, 2500 and 3500 Hz) within 2%.

## Contours and sagittal areas (#117)

`bsplineCurve` evaluates a clamped cubic B-spline through control points, so
a tongue, lip or jaw contour is a few control points rather than a list of
samples. `sagittalAreas` takes a centreline from the glottis to the lips and a
set of wall polylines (palate, pharynx, tongue surface, lips). Each section's
area is its sagittal half-width, the distance to the nearest wall at the
section midpoint, times a width constant, with a floor so closures stay
positive. Only ratios reach the solver, so the width constant does not change
resonances. The tests check the spline endpoints, uniform areas for straight
walls, and that a 0.5 cm tongue segment narrows only its own section and
shifts the resonances.

## Qualitative vowel gestures (#119, first slice)

`vowelAreas` and `vowelResonances` turn three gestures (tongue height,
backness and lip rounding, each in [0, 1]) into a 20-section tract with a
tongue constriction and a rounded lip end, then reuse the solver. The walls
are illustrative. The test asserts only that the front vowel /i/ has a higher
F2 than the back rounded /u/, which the model does reproduce.

Known gap: the model does not yet reproduce F1 openness. In a sample run
/a/ came out below /i/ in F1 (344 Hz against 482 Hz), the wrong direction.
That needs a better area template before any table value is trusted. Until
then the derived frequencies are not written into the phoneme table.

## Qualitative consonant constrictions (#119, second slice)

`consonantAreas(place, manner)` uses the same illustrative walls as the vowel
model. Place sets where the constriction sits: labial near the lips, alveolar
in the middle, velar near the palate. Manner sets how far it closes: a stop
closes the tract to the centreline, a fricative leaves a narrow channel, and
an approximant leaves a wide one. The tests check that the narrowest section
moves from labial to alveolar to velar, and that stop < fricative <
approximant at the constriction. These are ordering checks only.

## What does not ship yet

- Not used by the renderer. The synthesiser still reads four formant bands
  per phoneme from the phoneme table, as `AGENTS.md` and `docs/design.md`
  require.
- No IPA-to-gesture mapping from symbols, and no phoneme-table output yet (#119), no articulatory dynamics (#120), no nasal or
  subglottal coupling (#121), and no non-pulmonic mechanisms (#116).
- Lip radiation and losses are ignored, so the higher resonances drift a
  little from measured speech.
- The wall polylines are not fitted to any subject's anatomy. The next step
  is a documented template and its source.
- The model is a physics-based solver. The neural two-stage design proposed
  earlier is not part of this repository, because the engine must stay
  deterministic and dependency-free.

## Planned use

Later slices derive area functions for each phoneme offline and write the
resulting F1 to F4 into the phoneme table. Runtime rendering is unchanged.
