# Input reports, reconstructed samples and output timing

## Boundaries

FreeHid returns standard HID report descriptors and report bytes. It does not
choose FreeInput's sample rate, output clock, layout or health policy. FreeInput
decodes both translated reports and directly connected standard HID reports
through its standard descriptor parser and unit normalization.

The input consumer reconstructs measurement timelines before Core performs
mapping. Core integrates each represented interval once. Output schedules prepared
results; it does not reinterpret the controller's private protocol.

## Evidence before a sample rate

A descriptor's sample count describes slots, not proof that every slot is a new
measurement. `timing::BatchWindow` observes opaque complete values across reports.
It learns which slots change together and which values are retained from the
preceding observation, using bounded evidence. There is no controller-name rule,
catalogue of arrangements, triple-sample default, or fixed 200 Hz assumption.

Equal values during stillness do not establish slot equivalence. Contradictory
values remove an equivalence immediately. Until evidence establishes advancement,
the consumer uses one provisional current observation and does not present a
confirmed multiplied rate. The original descriptor and bytes remain unchanged.

Valid device measurement timestamps take precedence over inferred timing.
Without them, value association provides an estimate, not a proof of physical
sample identity: quantization and repeated motion can produce identical values.
The implementation must expose uncertainty rather than certify an unknowable clock.

The association primitive accepts arbitrary bounded batch sizes and opaque value
vectors. The current HID timeline adapter consumes the supported gyro and
acceleration collections. Adding other multi-sample quantities requires their
standard semantic normalization and hold/integration policies; this is not a
claim that arbitrary future HID quantities already have consumers.

## Timeline and delivery

Reports remain source-driven. Individual streams keep their measurement clocks.
A stream faster than report arrival is split into ordered sample steps and paced
through Output. Slower absolute state remains available between its updates;
holding it does not create a new physical measurement. Relative mouse motion is
integrated for each represented elapsed interval, not replayed as a held delta.

There is no global provisional 500 Hz output grid in the live source-driven path.
Existing Output tick utilities have isolated tests but are not the active input
cadence policy. A delayed or missing report cannot establish motion during the
missing interval. Clock segments rebase after a genuine interruption instead of
building unbounded output backlog.

Independent inferred samples divide the observed report period while preserving
the integer-nanosecond remainder. Reconstructed history streams estimate their
advance rate separately. Device times, receipt times and estimated times retain
different provenance.

Independent collections inside one logical device retain separate window evidence
and delivery identities, even when their report IDs, sample counts and values match.
Only fresh sensors selected by the mapping plan request paced mapping steps.
An unselected sensor still contributes monitoring evidence; its packet's ordinary
buttons and axes are consumed once without entering that sensor's output schedule.
This boundary is based on standard descriptor collection identity, not a paired
controller model or a known arrangement of sample slots.

## The two displayed rates

- **Input report rate**: actual source receipts, or provider-timestamped native
  updates. UI polling and liveness refreshes do not count.
- **Reconstructed timeline rate**: the fastest confirmed cadence participating in
  the merged timeline. It is not a sum or an unconditional sample-count multiplier.

Thus 1000 Hz reports and 200 Hz reconstructed motion display a 1000 Hz merged
timeline. Approximately 66.7 Hz reports with three independently advancing samples
can display approximately 200 Hz after evidence. A 125 Hz stream retaining history
may instead reconstruct to approximately 125 Hz. Pending evidence remains pending.

## Health checks are separate

Acceleration health belongs to the consumer, not the translator or rate detector.
Input monitoring and mapping share the same evidence implementation. No observed
fault is not equivalent to a successful check. Pending or rejected acceleration
blocks gravity-dependent mode selection and session start.

One exactly unchanged component for three continuous seconds, while both other
components repeatedly change, is reported as a suspected fixed axis. Checks use
measurement time, reset across gaps and clock segments, and do not count duplicate
timestamps as activity. Fully constant stationary input alone is not this fault.
Existing zero-acceleration and gyro/gravity-consistency checks remain in place.

## Verification

Tests cross descriptor/report bytes into the production decoder, normalization and
timeline; handwritten standard descriptors also exercise different units and sample
counts. Synthetic tests cover changing slot associations, arbitrary slot permutations
and batch sizes, slower-than-report streams, independently advancing batches, source
gaps and high-rate fractional timing. These are regression checks, not certification
of every controller or proof of physical sensor timing.
