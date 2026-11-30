using Mapper.Frontend;
using FreeInput.Shared;
static class OutputChecks {
 static void Check(bool value){if(!value)throw new Exception("Output environment contract failed");}
 public static void Run(){
  Check(OutputEnvironment.ParseVersion("DriverVer=11/02/2026,2.0.3.0")==new Version(2,0,3,0));
  Check(OutputEnvironment.ParseVersion("DriverVer=unknown")==null);
  Check(OutputEnvironment.Classify(null,null,false,"none").state=="missing");
  Check(OutputEnvironment.Classify(new(2,0,3,0),null,false,"none").state=="partial");
  Check(OutputEnvironment.Classify(new(1,9,0,0),new(2,0,3,0),false,"none").state=="older");
  Check(OutputEnvironment.Classify(new(2,0,3,0),new(2,0,3,0),false,"none").state=="registered");
  Check(OutputEnvironment.Classify(new(2,1,0,0),new(2,1,0,0),false,"none").state=="newer");
  Check(OutputEnvironment.Classify(null,null,true,"none").state=="restart");
  int created=0;
  foreach(var trial in new[]{("probe",false,true),("probe",true,false),("uninstall-all",true,true)}){
   try{OutputPreparation.Run(trial.Item1,trial.Item2,trial.Item3,()=>{created++;return new Fake();});throw new Exception("Missing authorization guard");}
   catch(Exception e) when(e is InvalidOperationException or UnauthorizedAccessException or ArgumentException){}
  }
  Check(created==0);
  var normal=new Fake();OutputPreparation.Run("probe",true,true,()=>normal);Check(normal.Released&&normal.Disposed&&!normal.Installed);
  var failure=new Fake{ThrowOnRelease=true};
  try{OutputPreparation.Run("probe",true,true,()=>failure);throw new Exception("Release failure swallowed");}catch(IOException){}
  Check(failure.Released&&failure.Disposed);
  var createFail=new Fake{ThrowOnCreate=true};
  try{OutputPreparation.Run("probe",true,true,()=>createFail);throw new Exception("Create failure swallowed");}catch(IOException){}
  Check(createFail.Disposed&&!createFail.Released);
  var install=new Fake();OutputPreparation.Run("prepare-base",true,true,()=>install);Check(install.Installed&&install.Disposed&&!install.Released);
  Console.WriteLine("OUTPUT_ENVIRONMENT_POLICY_PASS: consent, elevation, versions and cleanup failures");
 }
 sealed class Fake:IOutputPreparation {
  public bool Installed,Released,Disposed,ThrowOnRelease,ThrowOnCreate;
  public string InstallBase(){Installed=true;return "ok";}
  public void InstallUsb(){Installed=true;}
  public IDisposable CreateNeutralProbe(){if(ThrowOnCreate)throw new IOException("synthetic create failure");return new Release(this);}
  public void Dispose()=>Disposed=true;
  sealed class Release(Fake owner):IDisposable {public void Dispose(){owner.Released=true;if(owner.ThrowOnRelease)throw new IOException("synthetic release failure");}}
 }
}
