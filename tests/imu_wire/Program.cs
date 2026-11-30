using System;
using V = MatchedReportEncoder.V;
using Q = MatchedReportEncoder.Q;

class Program
{
    static void Check(bool ok,string message) { if(!ok) throw new Exception(message); }
    static (double H,double V) Camera(int mode,V w,V gravity)
    {
        var u=gravity*(1/gravity.Norm);
        double yaw=u.Y*w.Y+u.Z*w.Z;
        if(mode==0)return (w.Y,w.X);
        if(mode==1)return (w.Z,w.X);
        if(mode==3)return (Math.CopySign(Math.Min(Math.Abs(yaw)*1.41,Math.Sqrt(w.Y*w.Y+w.Z*w.Z)),yaw),w.X);
        double dot=yaw+u.X*w.X;
        double side=Math.Clamp((Math.Max(Math.Abs(u.Y),Math.Abs(u.Z))-.125)/.125,0,1);
        return (dot,side*(w.X-u.X*dot)/Math.Sqrt(Math.Max(1e-18,1-u.X*u.X)));
    }

    static void Replay(string file,bool nintendo)
    {
        double scale=nintendo ? 13371.0/936 : 16;
        int accelCounts=nintendo ? 4096 : 8192;
        using var csv=System.IO.File.OpenText(file);
        var names=csv.ReadLine()!.Split(',');
        int col(string name)=>Array.IndexOf(names,name);
        int valid=col("virtual_imu_valid"),dtCol=col("dt_s"),g=col("virtual_gx_rad_s"),a=col("virtual_ax_m_s2");
        int th=col("gravity_ray_dx_rad"),tv=col("gravity_ray_dy_rad");
        var encoder=new MatchedReportEncoder();
        double rad=Math.PI/180,h=0,v=0,oh=0,ov=0,dh=0,dv=0;
        double[] windows={.005,.020,.100,1.0},peak=new double[4];
        var history=Array.ConvertAll(windows,_=>new System.Collections.Generic.Queue<(double,double,double)>());
        double elapsed=0,oldSquare=0,newSquare=0,oldDifference=0,newDifference=0;
        double priorOldH=0,priorOldV=0,priorNewH=0,priorNewV=0;
        while(csv.ReadLine() is string line) {
            var z=line.Split(',');
            if(z[valid]!="1")continue;
            double at(int c)=>double.Parse(z[c],System.Globalization.CultureInfo.InvariantCulture);
            var w=new V(at(g),at(g+1),at(g+2));var force=new V(at(a),at(a+1),at(a+2));
            double dt=at(dtCol);
            var wire=encoder.Encode(Q.Exp(w*dt),force,dt,scale);
            double gyro(double x)=>Math.Round(x/rad*scale)*rad/scale;
            double accel(double x)=>Math.Round(x*accelCounts/9.80665)*9.80665/accelCounts;
            var raw=new V(gyro(w.X),gyro(w.Y),gyro(w.Z));
            var quantized=new V(gyro(wire.Rate.X),gyro(wire.Rate.Y),gyro(wire.Rate.Z));
            var old=Camera(2,raw,force);
            var camera=Camera(2,quantized,new V(accel(wire.Force.X),accel(wire.Force.Y),accel(wire.Force.Z)));
            double eoH=old.H-at(th)/dt,eoV=old.V-at(tv)/dt;
            double enH=camera.H-at(th)/dt,enV=camera.V-at(tv)/dt;
            if(elapsed!=0) {
                oldDifference+=dt*(Math.Pow(eoH-priorOldH,2)+Math.Pow(eoV-priorOldV,2));
                newDifference+=dt*(Math.Pow(enH-priorNewH,2)+Math.Pow(enV-priorNewV,2));
            }
            priorOldH=eoH;priorOldV=eoV;priorNewH=enH;priorNewV=enV;
            oldSquare+=dt*(Math.Pow(old.H-at(th)/dt,2)+Math.Pow(old.V-at(tv)/dt,2));
            newSquare+=dt*(Math.Pow(camera.H-at(th)/dt,2)+Math.Pow(camera.V-at(tv)/dt,2));
            h+=at(th)/rad;v+=at(tv)/rad;oh+=old.H*dt/rad;ov+=old.V*dt/rad;
            dh+=camera.H*dt/rad;dv+=camera.V*dt/rad;elapsed+=dt;
            for(int k=0;k<windows.Length;k++) {
                var q=history[k];
                q.Enqueue((elapsed,dh-h,dv-v));
                while(q.Count>1 && elapsed-q.Peek().Item1>windows[k])q.Dequeue();
                var start=q.Peek();
                peak[k]=Math.Max(peak[k],Math.Max(Math.Abs(dh-h-start.Item2),Math.Abs(dv-v-start.Item3)));
            }
        }
        Console.WriteLine($"successive rate-error difference RMS old={Math.Sqrt(oldDifference/elapsed)/rad:G6} new={Math.Sqrt(newDifference/elapsed)/rad:G6} deg/s");
        Console.WriteLine($"2D rate vector RMS old={Math.Sqrt(oldSquare/elapsed)/rad:G6} new={Math.Sqrt(newSquare/elapsed)/rad:G6} deg/s");
        Console.WriteLine($"archive {elapsed:F4}s target={h:F7},{v:F7} old={oh:F7},{ov:F7} new={dh:F7},{dv:F7} peak_deg_5_20_100_1000ms={string.Join(",",peak)}");
    }

    static void Main(string[] args)
    {
        if(args.Length>0)Replay(args[0],args.Length==2 && args[1]=="switch");
        const double rad=Math.PI/180;
        int runs=0;
        foreach(double scale in new[]{16.0,13371.0/936}) {
            foreach(double ms in new[]{.125,.5,1,2,4,8,0}) {
                foreach(double dps in new[]{0,.001,.005,.01,.02,.03,.0625,.1,.2,1,10}) {
                    foreach(int sign in new[]{-1,1}) {
                        var encoder=new MatchedReportEncoder();
                        double error=0,peak=0,square=0,first=0,time=0,previous=0;
                        for(int i=0;i<4096;i++) {
                            double dt=(ms!=0 ? ms : new[]{.125,2.0,.5,8,1,4}[i%6])*.001;
                            double target=i<2048 ? sign*dps : -sign*dps;
                            var wire=encoder.Encode(Q.Exp(new V(0,target*rad*dt,0)),new V(0,9.80665,0),dt,scale);
                            double code=Math.Round(wire.Rate.Y/rad*scale);
                            double actual=code/scale;
                            Check(actual*target>=0,"opposite code at reversal");
                            error+=(target-actual)*dt;
                            peak=Math.Max(peak,Math.Abs(error));time+=dt;
                            square+=Math.Pow(actual-target,2);
                            if(first==0 && code!=0) first=time;
                            if(i==2047) previous=error;
                        }
                        var stop=encoder.Encode(Q.Identity,new V(0,9.80665,0),.001,scale);
                        Check(stop.Rate==default,"stop tail");
                        double bound=(ms!=0 ? ms : 8)*.001/scale;
                        Check(peak<=bound+.000000001,"angle budget");
                        if(sign==1 && ms==1 && scale==16)
                            Console.WriteLine($"dps={dps} first_ms={first*1000:F2} error_at_reversal_deg={previous:G4} peak_deg={peak:G4} rms_dps={Math.Sqrt(square/4096):G4}");
                        runs++;
                    }
                }
            }
            var pulses=new MatchedReportEncoder();
            double pulseError=0;
            for(int i=0;i<8000;i++) {
                double speed=i%2==0 ? .001 : 0;
                var outRate=pulses.Encode(Q.Exp(new V(0,speed*rad*.001,0)),new V(0,1,0),.001,scale).Rate;
                Check(speed>0 || outRate==default,"stationary pulse repayment");
                pulseError+=(outRate.Y/rad-speed)*.001;
            }
            Check(Math.Abs(pulseError)<=.0005/scale+1e-12,"intermittent sub-LSB drift");
            // Reintegrate only the encoded integer rates; compare gravity from
            // that independent running pose with the separately quantized force.
            Q ideal=Q.Identity,decoded=Q.Identity;
            var compound=new MatchedReportEncoder();
            double worst=0;
            var viewError=new double[4,2];
            var oldError=new double[4,2];
            for(int i=0;i<120000;i++) {
                double dt=(1+i%7)*.00025,t=i*.001;
                var omega=new V(.9*Math.Sin(4*t),1.2*Math.Cos(3*t),.45*Math.Sin(2*t));
                var step=Q.Exp(omega*dt);
                ideal=(ideal*step).Unit();
                var output=compound.Encode(step,ideal.Inverse.Rotate(new V(0,1,0)),dt,scale);
                double decode(double v)=> Math.Round(v/rad*scale)/scale*rad;
                var rate=new V(decode(output.Rate.X),decode(output.Rate.Y),decode(output.Rate.Z));
                decoded=(decoded*Q.Exp(rate*dt)).Unit();
                double counts=scale==16 ? 8192 : 4096;
                double accel(double v)=>Math.Round(v*counts)/counts;
                var force=new V(accel(output.Force.X),accel(output.Force.Y),accel(output.Force.Z));
                var oldRate=new V(decode(omega.X),decode(omega.Y),decode(omega.Z));
                var idealUp=ideal.Inverse.Rotate(new V(0,1,0));
                var oldForce=new V(accel(idealUp.X),accel(idealUp.Y),accel(idealUp.Z));
                for(int mode=0;mode<4;mode++) {
                    var before=Camera(mode,oldRate,oldForce);
                    var expected=Camera(mode,omega,ideal.Inverse.Rotate(new V(0,1,0)));
                    var actual=Camera(mode,rate,force);
                    oldError[mode,0]+=(before.H-expected.H)*dt/rad;
                    oldError[mode,1]+=(before.V-expected.V)*dt/rad;
                    viewError[mode,0]+=(actual.H-expected.H)*dt/rad;
                    viewError[mode,1]+=(actual.V-expected.V)*dt/rad;
                }
                worst=Math.Max(worst,(force+decoded.Inverse.Rotate(new V(0,-1,0))).Norm);
            }
            for(int mode=0;mode<4;mode++) {
                Console.WriteLine($"native mode={mode} old={oldError[mode,0]:G5},{oldError[mode,1]:G5} integrated error deg={viewError[mode,0]:G5},{viewError[mode,1]:G5}");
                if(mode<2) {
                    double maxInterval=.00175;
                    Check(Math.Abs(viewError[mode,0])<=maxInterval/scale &&
                          Math.Abs(viewError[mode,1])<=maxInterval/scale,"local angular remainder");
                }
            }
            Check(worst<=Math.Sqrt(3)*.5/(scale==16?8192:4096)+1e-9,"gravity inconsistent");
            Console.WriteLine($"scale={scale:G6} worst gravity error={worst:G6} g");
        }
        Console.WriteLine($"{runs} waveform cases passed");
    }
}
