using System;

// Per output slot. All rates below are radians/sec and all increments are radians.
// Value types allow the caller to commit encoder state only after SDK submission.
internal struct MatchedReportEncoder
{
    internal readonly record struct V(double X, double Y, double Z)
    {
        public static V operator +(V a,V b) => new(a.X+b.X,a.Y+b.Y,a.Z+b.Z);
        public static V operator *(V a,double s) => new(a.X*s,a.Y*s,a.Z*s);
        public double Norm => Math.Sqrt(X*X+Y*Y+Z*Z);
    }
    internal readonly record struct Q(double W,double X,double Y,double Z)
    {
        public static Q Identity => new(1,0,0,0);
        public Q Inverse => new(W,-X,-Y,-Z);
        public static Q operator *(Q a,Q b) => new(
            a.W*b.W-a.X*b.X-a.Y*b.Y-a.Z*b.Z,
            a.W*b.X+a.X*b.W+a.Y*b.Z-a.Z*b.Y,
            a.W*b.Y-a.X*b.Z+a.Y*b.W+a.Z*b.X,
            a.W*b.Z+a.X*b.Y-a.Y*b.X+a.Z*b.W);
        public Q Unit() {
            double n=Math.Sqrt(W*W+X*X+Y*Y+Z*Z);
            return new(W/n,X/n,Y/n,Z/n);
        }
        public static Q Exp(V angle) {
            double n=angle.Norm;
            double k=n==0 ? .5 : Math.Sin(n/2)/n;
            return new(Math.Cos(n/2),angle.X*k,angle.Y*k,angle.Z*k);
        }
        public V Log() {
            var v=new V(X,Y,Z);
            double n=v.Norm;
            return v*(n==0 ? 2 : 2*Math.Atan2(n,W)/n);
        }
        public V Rotate(V v) {
            var q=this*new Q(0,v.X,v.Y,v.Z)*Inverse;
            return new(q.X,q.Y,q.Z);
        }
    }

    private V residual;
    // emitted pose inverse * target pose, in emitted body coordinates.
    private Q alignment;
    internal (V Rate,V Force) Encode(Q targetStep,V targetForce,double seconds,double countsPerDps,bool stopped=false)
    {
        if (!(seconds>0) || !double.IsFinite(seconds)) throw new ArgumentOutOfRangeException(nameof(seconds));
        double step=Math.PI/(180*countsPerDps);
        var angle=stopped ? default : targetStep.Log();
        double axis(double increment, double debt,out double next) {
            // Never spend a fraction while stationary. Keep it available for
            // the next real movement until the stream is reset or expires.
            if(increment==0) {next=debt; return 0;}
            double ideal=increment/(seconds*step);
            // Use only the two codes bracketing this report's rate. A cadence
            // change cannot turn a long interval's remainder into a large kick.
            double code=Math.Clamp(Math.Round((increment+debt)/(seconds*step)),
                                   Math.Floor(ideal),Math.Ceiling(ideal));
            double wire=Math.Clamp(code,short.MinValue,short.MaxValue)*step;
            next=Math.Abs(ideal)>short.MaxValue ? 0 : increment+debt-wire*seconds;
            return wire;
        }
        var rate=new V(axis(angle.X,residual.X,out double x),axis(angle.Y,residual.Y,out double y),
                       axis(angle.Z,residual.Z,out double z));
        residual=new(x,y,z);
        if(alignment==default) alignment=Q.Identity;
        alignment=(Q.Exp(rate*(-seconds))*alignment*targetStep).Unit();
        return (rate,alignment.Rotate(targetForce));
    }
}
