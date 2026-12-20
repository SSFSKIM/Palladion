# Equal-time shutters through the packed overlay

Private CPU study, `99d1167c7` time-resolve.h, after transfer.h from
`7545a66ca`. Keep the original Japanese Classroom and AgX notices.
One resolver per site, exposure, and sampling policy. The caller
submits actual selected SDK records in chronological order. With
11,760,000 Flicks/frame, one 128-step interval is exactly 91,875
Flicks. The old 30 Hz Classroom clock does not set these times.

For n equal-weight steps, close each maximal consecutive run of
identical decoded stock (encoded premultiplied RGB, area alpha,
four point alphas). A changed point alone can split a run. An
owner-only change does not. A pose or transmission change can
alter the incoming light without altering the run. Never merge
a later return to the same state across an intervening state.

For run length m, accumulate pre-exposed scene RGB S and scene
weight W in input order. Sky contributes zero to both. Backdrop
= sky × (1−W/m) + AgX(S/W) × (W/m), omitting the view when W=0.
Use the original encoded over and decode; opaque runs bypass the
backdrop. Accumulate **display-linear** contributions with weight
m/n and encode only after the shutter closes. The same order
applies to the second colour. No fixed-size block means.

Every n=8 exposure is independently run through the old Runs;
paired linear and continuous RGB must match bitwise. The optional
audit slot takes space even for other rates, but only n=8 pays
for a second resolve. The short, point-only, A/B/A, unequal run
duration and full-span controls cover the extension separately.
The fixed RunBill belongs to the audit; TimeBill counts actual
run closures and views, not geometry or shades.

The 64-mid ticks are odd indices of 128-left, but the displayed
128-left result is not generally the average of two resolved
64-step subsequences. An omitted intervening state can turn
A/B/A into a single pooled A; AgX is nonlinear. Compare selected
clocks as complete estimators. Run and singleton counts help
distinguish changes in the pooling partition. No finite arm is an
independent continuous reference.
