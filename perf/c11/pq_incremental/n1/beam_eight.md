# Eight colour samples and an opening selection

[The two private packets](beam_eight.h) keep display and picking on
separate clocks. A role tag, layout and exact absolute ticks are checked
before playback. The outer runner binds the role, SDK package, draw and
entity identity, settings and panel. No fine-grid file is an input to
encoding, playback or the work estimate.

For each frame with start T, both arms have exactly eight display
records per site, spaced by 1,470,000 Flicks. LEFT begins at T; MID
begins at T + 735,000. A MID lookup for a display record at T must
fail. The first display owner remains the one actually observed at
the midpoint. Changing that field to carry the opening label silently
destroys the ability to audit the display sample independently.

Selection always reads the label at T. LEFT can alias display pose
zero. MID carries **only** the opening Screen labels, not a ninth set
of colour, point alpha or signed transmission records. A zero label
is a value, not an omitted entry. The receiver must select underlying
3D or sky at the opening camera, not at the first display pose.
The opening record never enters maximal colour runs or their weights.

## Accounting

The 20-byte header and 128 bytes of display ticks are common.
`eightEncode display_B` covers all 23,040 display records using
independent eight-step blocks. The sender borrows a slab at a time,
stages one frame and checks the inverse of each emitted block.
`opening_B` is **additional**: zero for LEFT, or two 10-byte tick and
length headers plus owner runs for MID. Each frame falls back to
5,760 literal bytes if runs do not shrink it. `opening_runs` counts
runs considered, including any discarded by the literal fallback.

In `eightDecode`, opening bytes instead count the decoded label vectors
(11,520 bytes total at exact capacity for MID), already included in
`decoded_B`. Sender scratch, opening scene evaluation, point visibility
and possible 3D queries have separate costs. Do not use the difference
in total packet sizes to estimate opening overhead: changing the colour
times also changes the stock and geometry payloads.
