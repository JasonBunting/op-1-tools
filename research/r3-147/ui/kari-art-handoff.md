# Kári — art department handoff

**To:** Software development / Claude  
**From:** Art department, with Jason's design direction  
**Date:** 9 December 2026  
**Subject:** Implementing the selected “Kári’s breath” interface

## The assignment

Replace the rotary indicator artwork with the selected wind-personification design: a still, right-facing profile blowing two streams of air into independently animated curls. Keep the plugin's existing controls and audio behavior. The larger blue curl represents **HORN**; the smaller white curl represents **BASS**. A small green microphone indicates microphone distance.

The result should feel like an original OP-1 effect screen: economical line art, a little personality, clear parameter feedback, and plenty of black space. Kári is our wind character. This face is an original interpretation, not a claim about a historical depiction.

This is an artwork and interaction handoff, not a new DSP specification. The browser animation is a reference for appearance and movement; its simulated rotor timing must not replace the plugin's real rotor model.

## Start here

| File | How to use it |
| --- | --- |
| [kari-breath-preview.html](kari-breath-preview.html) | Open in a browser to inspect the current animation. Includes Slow, Fast, Brake, Pause, and quarter-speed inspection. |
| [kari-breath-animation.html](kari-breath-animation.html) | Editable reference source: exact SVG paths, positions, colors, and animation logic. This is an HTML fragment with embedded script, copied from the approved conversation preview. |
| [kari-breath.png](kari-breath.png) | Earlier concept image, useful for the character and overall tone only. Its relative curl sizes, label positions, and mic height have been superseded. |
| [../README.md](../README.md) | Earlier effect research and technical brief. Consult existing implementation for current parameter semantics and DSP behavior. |

**Precedence:** this handoff and the revised animated reference take priority over earlier images, generation prompts, and the mechanical horn prototype. Keep those older explorations as history; do not combine their corner controls, diagonal mic travel, or physical horn with this design.

The supplied preview is silent. Its controls below the black screen are review tools, not controls to add to the OP-1 screen.

## Approved art direction

- Keep the four left-hand parameter groups in their current order: **MOTION**, **MICS**, **DRIVE**, **MIX**. Their labels and values should have consistent visual weight; DRIVE must not become an oversized feature.
- Keep the profile still: simple brow, closed eye, angular nose, pursed lips, and a few beard strokes. No facial animation is needed.
- Keep both wind streams connected visually to the lips. Their outlines remain still while highlights travel through the curled ends.
- Make HORN the dominant curl, above and to the left of BASS. The revised reference makes its curl approximately twice the bass curl's linear size.
- Put each rotor's name and frequency immediately beneath its own curl, centered on that curl. Do not return to a shared distant baseline.
- Keep the microphone small, green, upright, and at the raised position in the revised reference. Its eventual movement is horizontal.
- Use thin, clean outlines on black. Keep the interiors unfilled. No texture, shading, glow, cabinet, ornamental runes, extra scenery, or proximity guide dashes.

There is no request to add a large Kári title or logo to the screen.

## Composition and drawing reference

The SVG uses an **800 × 400 design coordinate system**. These are artwork coordinates, not a statement about the firmware's framebuffer resolution. Use the actual target dimensions, preserve the 2:1 composition, and scale consistently. For example, a 320 × 160 drawing area would use a factor of 0.4 before pixel fitting.

The SVG paths are the source of truth for contours. Reuse or convert them; please do not reconstruct the face or curls by tracing the generated PNG.

| Element | Reference placement / treatment |
| --- | --- |
| Sidebar | Colored ticks at x = 27; text begins at x = 39. Parameter groups progress downward in steps of 84 design units. |
| Face | Located just right of the sidebar; lip endpoints are around x = 279–299, y = 197–213. Beard extends to approximately y = 278. |
| Horn wind | Begins at (299, 197), joins its large curl at (490, 190). Use the path marked `data-curl="horn"` for the animated portion. |
| Horn caption | Center x = 493. HORN baseline y = 219; frequency baseline y = 244. |
| Bass wind | Begins at (299, 203), sweeps below the horn caption, joins its small curl at (645, 266). Use `data-curl="bass"`. |
| Bass caption | Center x = 648. BASS baseline y = 295; frequency baseline y = 320. |
| Microphone | Current center x = 752.5. Capsule is x = 744–761 and, after the approved upward translation, y = 138–167. Stalk ends at y = 185. |

The mic's `translate(0 -24)` applies to **both** its outline/stalk and its grille dots. Retain that vertical offset when adding horizontal travel.

### Color and stroke reference

| Use | Reference color |
| --- | --- |
| Background | `#000000` |
| MOTION control | `#54aff4` |
| Horn wind and curl | `#719cfa` |
| MICS control and microphone | `#00d99b` |
| Face, bass wind, DRIVE, frequency values | `#efeff1` |
| Moving highlights | `#ffffff` |
| HORN / BASS labels | `#aaaaaa` |
| MIX control | `#ff9a3d` |

Reference stroke widths are 1.9 units for wind, 2.1 for the face, 2.2 for the microphone, and 4 for the moving highlights. The highlights should read as a short brighter/thicker section of the line, not a separate orbiting dot. Curves have rounded ends and joins.

Use the firmware's native font and available palette equivalents where appropriate. The preview uses browser font fallbacks; their exact glyph shapes are not an asset to port. Preserve the narrow, restrained lettering, consistent parameter sizing, and close caption placement. Pixel-fit strokes and simplify tiny mic grille details if necessary to keep them legible at native size.

## How it should move

### Two independent currents

Each curl gets one short traveling highlight. It travels along the **open spiral path**, from the outer entry toward the inner tip, once per corresponding rotor cycle. It fades near the ends to avoid a conspicuous jump when it returns to the outer entry.

This is a stylized representation of rotor phase. It is not the entire spiral rotating as a rigid object, and it is not a 3D horn rotating in perspective. The face, wind tails, spiral outlines, and captions stay fixed.

In the reference implementation:

- The highlight center follows normalized phase × curl path length.
- Its length is approximately 10.5% of that curl's path length, clipped at the ends.
- Opacity rises over the first 7% of the cycle and falls over the final 7%.
- The short highlighted segment is sampled into 12 line segments.

These numbers describe the delivered visual. Engineering may simplify the representation for the renderer while preserving the short flowing highlight, the independent rhythms, and the smooth wrap.

### Follow the real effect

Drive the horn highlight from horn phase and the bass highlight from bass phase. Use a consistent phase convention and retain continuity across motion changes. Read the actual instantaneous rotor frequencies for the captions; do not show target frequencies while the motors are still accelerating or slowing.

On Slow or Fast changes, the animation should follow the existing rotor acceleration. On Brake, let each highlight coast according to its rotor and settle where that rotor stops. Do not snap both highlights to a common starting position or keep them moving after the rotors stop.

The preview simulates slow speeds of 0.80 / 0.65 Hz and fast speeds of 6.70 / 5.50 Hz, with separate illustrative time constants. **Those are demonstration settings, not new requirements for the effect.** The same applies to its 0.004 Hz snap-to-target threshold and its browser refresh timing.

If the audio engine exposes only speed, arrange a coherent UI phase source using elapsed time. Prefer actual rotor phase when available. Never advance by a fixed angle per screen redraw: changes in display frame rate must not change the represented speed. Do not reset phase simply because the effect page is reopened.

### Microphone distance

The intended interaction is settled: **nearer moves the microphone left, toward the wind; farther moves it right.** Keep its height, size, orientation, stalk, and grille together. It must not bob with the rotor animation. There are no guide lines or green dashes.

The delivered animation still has a fixed microphone. Its MICS 25% is a placeholder, not a calibrated position. The exact travel range has not yet been visually approved.

For a first implementation, art proposes a capsule-center range of **x = 700 at nearest to x = 770 at farthest**, retaining the current y coordinates. If `d` is a normalized distance where 0 means near and 1 means far, use `x = 700 + 70d`. These endpoints are an initial proposal for review, not a claim about the existing parameter's meaning.

Inspect the actual MICS parameter before binding this movement. If increasing it means nearer, invert the visual mapping. If it controls something other than distance, flag that mismatch rather than changing the audio meaning to fit the picture. The existing fixed reference position x = 752.5 is not an additional endpoint constraint.

Check the entire mic shape at both extremes for margins and clearance. The first review should include near, middle, and far positions.

### Other controls

Use real parameter values and existing encoder behavior for all four sidebar groups. DRIVE and MIX do not need additional graphical animation. Preserve the plugin's supported motion labels and formatting; the preview's words and percentages are illustrative where they differ from the implementation.

## Engineering latitude

Choose a representation that fits the existing renderer: native paths, flattened curves, precomputed samples, or suitable pre-rendered pieces. The browser's SVG length queries and per-frame allocation are reference conveniences, not a firmware architecture recommendation.

Keep static geometry reusable and dynamic work limited where practical. Keep UI work off the audio processing path. Verify curve readability, highlight contrast, frame cost, and apparent motion at actual screen size and refresh rate. Fast motion can alias; inspect it on the target rather than assuming that a smooth desktop preview proves the firmware result.

If a renderer limitation requires a visible compromise, show it for review. Priorities, in order: correct horn/bass identity and independence; readable composition and captions; the recognizable face and flowing curls; fine grille and curve detail.

## Review checklist

- [ ] Horn is visibly larger than bass, with the approved upper-left / lower-right relationship.
- [ ] Each caption sits directly beneath the correct curl and stays clear of both wind streams.
- [ ] The face and wind outlines stay still; only the two highlights communicate rotor motion.
- [ ] Slow → Fast → Brake follows the real independent rotor state, including the final resting phase.
- [ ] Frequency captions agree with the motion they describe.
- [ ] Mic travel is horizontal at the raised height; nearer is left and farther is right.
- [ ] Near / middle / far mic positions are clear of other artwork and screen edges.
- [ ] All sidebar controls retain their existing meaning, order, and balanced type size.
- [ ] The design remains readable at native resolution, with no added proximity dashes or decorative detail.
- [ ] Screen drawing does not introduce audio disruption or unacceptable UI cost.

Please return a native-resolution still and a short Slow → Fast → Brake capture, plus the three mic positions. That gives art enough evidence to review fidelity without guessing from enlarged artwork.

## Delivery status

The revised browser animation has been checked for independent highlight movement, pause, acceleration, coast-down, and narrow-view layout. The final microphone edit moved its complete drawing upward by 24 design units; this was a static position change. No OP-1 rendering or hardware performance validation has been performed for this artwork. Mic travel and live parameter/DSP bindings remain implementation work.

The repository copy of the animation is the handoff snapshot as of this date. Later changes to a conversation preview should be copied back here and described before they supersede it.
