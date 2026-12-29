// Only terminal errors consume the retry budget. Waiting for the next HID
// report (including the first one) is never a reason to restart a reader.
internal sealed class SourceRecovery
{
    long? healthySince;
    long retryAt;
    public int Failures { get; private set; }
    public bool ConfirmationRequired { get; private set; }
    public bool Ready(long now) => !ConfirmationRequired && Failures<=3 && now>=retryAt;
    public void Lost(bool temporary)
    {
        healthySince=null;
        ConfirmationRequired=temporary;
    }
    public void Failed(long now,bool temporary)
    {
        Lost(temporary);
        retryAt=now+(1000L<<Math.Min(Failures++,2));
    }
    public void Observe(long now,bool received)
    {
        if(received)healthySince??=now;
        if(healthySince.HasValue&&now-healthySince.Value>=10000)Failures=0;
    }
}
