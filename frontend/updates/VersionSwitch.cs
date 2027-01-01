using System.IO;

namespace FreeInput.Updates;

// Keep the exact original pointer (including Previous). Do not overwrite a
// version chosen by another installer or a manual repair.
internal sealed class VersionSwitch(PackageLayout layout,Update release)
{
    readonly byte[]? original=File.Exists(layout.Pointer)?File.ReadAllBytes(layout.Pointer):null;
    public bool Restore()
    {
        try{
            var current=layout.ActiveFolder();
            if(string.Equals(current,layout.Running,StringComparison.OrdinalIgnoreCase))return true;
            using(var file=File.OpenRead(PackageLayout.Manifest(current)))
                if(PackageLayout.Digest(file)!=release.ReleaseHash)return false;
            if(original==null)File.Delete(layout.Pointer);
            else PackageLayout.AtomicWrite(layout.Pointer,original);
            layout.CheckActive();
            return true;
        }catch{return false;}
    }
}
