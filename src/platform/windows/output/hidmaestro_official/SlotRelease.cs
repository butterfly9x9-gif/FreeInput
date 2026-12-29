using System;

// The bridge owns one close sequence per registered slot, under its gate.
// Advancing only on success keeps the failed step and all remaining owners
// available for retry without accessing an already disposed controller.
internal sealed class SlotRelease
{
    enum Phase { Open, Neutralize, Controller, Context, Trace, Closed }
    Phase phase;
    internal bool Closing => phase != Phase.Open;
    internal void Close(Action neutralize, Action controller, Action context, Action trace)
    {
        if (phase == Phase.Open) phase = Phase.Neutralize;
        if (phase == Phase.Neutralize) { neutralize(); phase = Phase.Controller; }
        if (phase == Phase.Controller) { controller(); phase = Phase.Context; }
        if (phase == Phase.Context) { context(); phase = Phase.Trace; }
        if (phase == Phase.Trace) { trace(); phase = Phase.Closed; }
    }
}
