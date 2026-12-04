# Robot identity and pilot orientation

Refs #89, #90, #91, #92, #93, #94, #95, #96, #97, #98, #99, #100, #101, #102, #103.

The pilot should recognize a chassis from its cockpit structure as well as from its silhouette. Zoom must retain a recognizable part of the equipped weapon without moving the real muzzle, changing convergence or covering the target. All presentation work preserves gameplay hit zones, team identification and selected cosmetics.

## Frame directions

| Frame | Cabin and external identity | Issue |
| --- | --- | --- |
| Scout | Light recon bubble, roll hoop, sparse navigation instruments, protected optics and paired search lamps | #91 |
| Panther | Low feline visor, swept cheeks, dark disruptive predatory bands | #92 |
| Brawler | Squared assault cage, heavy corner gussets and jaw armour, olive/ochre finish | #93 |
| Juggernaut | Deep bunker slit, external stand-off blast screen and siege cooling banks | #94 |
| Raider | Raked tactical hood, offset instruments, desert bands and asymmetric search lamp | #95 |
| Titan | Split command windshield, off-centre mullion, broad instruments and heavy radiators | #96 |
| Specter | Faceted stealth framing, angled consoles, flush optical apertures | #97 |
| Hornet | Compact EW cupola, asymmetric radio equipment, ochre/charcoal identification | #98 |
| Warden | Armour-rimmed support window, repair equipment and paired service lights | #99 |
| Corvid | Split forward prow, swept ribs, dark avian accents and dorsal cooling | #100 |
| Anvil | Recessed head under massive brow, structural arches and reactor service housing | #101 |
| Heron | Tall marksman bay, narrow optical hood and rangefinding instruments | #102 |
| Aegis | Layered external sensor brow, cheek shields and rear heat exchangers | #103 |

## Construction and operation

Details should explain how the machine works: recessed sensors with protective bezels, gasketed access panels, fasteners placed along joins, supported cable routes, and grilles with actual recessed rotating blades. A few coherent assemblies are preferable to unrelated surface clutter. Fine metal, painted armour, rubber seals and optical glass must remain visually distinct. Details attach to the corresponding damaged part and respect cockpit owner visibility and camouflage. Prominent external guards use the existing torso hit zone and HP; bolts, cables and fan blades have no collision. No new armour tiles or hit points are introduced.

Recessed cabin light strips have distinct per-frame placements. Separate guide, thermal and service-warning groups illuminate the controls and structure without drawing a glowing band across the aim aperture. At most two short-range, shadowless cabin fill lights affect a private lighting channel; the windscreen and outside world must remain clear. Working exterior headlights are limited to selected reconnaissance/service frames and culled, bounded and disabled on cloaked or disabled robots.

Cooling is a cosmetic response to measured core heat and the map's ambient conditions. It grants no cooling bonus. Fans use hysteresis and gradual spin-up/down; sound follows their speed and remains spatial, culled and cleaned up at refit/destruction. Geometry is batched and cached per frame; rivets do not get individual ticking components. No decorative parts enter the stepping-leg envelope.

## Acceptance evidence

Keep each frame issue open until its evidence exists. Static checks or an Editor compile alone do not demonstrate visual acceptance.

- Exact source revision: Editor Development, game Shipping and RobotDuel automation on ASUS.
- Every frame: exterior and cockpit captures, at rest, walking/twisting, firing and damaged; both teams and selected cosmetic paint.
- Zoom: both arms, all supported magnifications, cockpit and chase view, focus loss, refit, death and camera transitions. Verify the optical center and real muzzle transforms remain unchanged.
- Native geometry: clear central aim aperture, visible weapon references, finite geometry, bounded component counts and no leg/weapon interference.
- Thermal presentation: cold/hot ambient state, heat threshold hysteresis, gradual spin, silence after shutdown, client and host presentation.
- Rendered inspection at 1920x1080 and 1280x720, with map, quality and GPU recorded; before/after comparisons use identical inputs.

Current implementation and validation state belongs in the PR and individual issues; this document is the design and acceptance contract.
